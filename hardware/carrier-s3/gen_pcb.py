#!/usr/bin/env python3
# File: hardware/carrier-s3/gen_pcb.py
# Created: 2026-12-21
# Description: Builds the ESP32-S3 carrier PCB with KiCad's pcbnew Python API (run it inside the
#   kicad container, see build-hw.sh). Subcommands:
#     place  OUT.kicad_pcb [OUT.dsn]  place parts, assign nets (optionally export a .dsn)
#     route  IN.kicad_pcb OUT         grid router: two layers, vias, every net but GND
#     pour   IN.kicad_pcb OUT         pour GND on both layers (joins the GND pads)
#     nets   BOARD.kicad_pcb          print the pad-to-net connections as JSON
"""Carrier PCB generator (needs pcbnew)."""
import json
import sys

import pcbnew
from pcbnew import FromMM, VECTOR2I

import design

FPLIB = "/usr/share/kicad/footprints"
OX, OY = 20.0, 20.0          # board top-left on the KiCad page, mm
EDGE_MARGIN = 0.5            # GND pour keep-out from the board edge, mm
G = 0.635                    # router grid, mm (a quarter of the 2.54 mm pin pitch)


def snap(v):
    return round(v / G) * G


def mm(x, y):
    return VECTOR2I(FromMM(OX + x), FromMM(OY + y))


def load_fp(spec):
    lib, name = spec.split(":")
    fp = pcbnew.FootprintLoad("%s/%s.pretty" % (FPLIB, lib), name)
    if fp is None:
        raise SystemExit("footprint not found: " + spec)
    return fp


def add_text(board, text, x, y, layer=None, size=1.0, left=True):
    t = pcbnew.PCB_TEXT(board)
    t.SetText(text)
    t.SetPosition(mm(x, y))
    t.SetLayer(layer if layer is not None else pcbnew.F_SilkS)
    t.SetTextSize(VECTOR2I(FromMM(size), FromMM(size)))
    t.SetTextThickness(FromMM(0.15))
    t.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_LEFT if left else pcbnew.GR_TEXT_H_ALIGN_RIGHT)
    board.Add(t)


def add_rect(board, x0, y0, x1, y1, layer, width=0.15):
    for (ax, ay, bx, by) in ((x0, y0, x1, y0), (x1, y0, x1, y1), (x1, y1, x0, y1), (x0, y1, x0, y0)):
        s = pcbnew.PCB_SHAPE(board)
        s.SetShape(pcbnew.SHAPE_T_SEGMENT)
        s.SetStart(mm(ax, ay))
        s.SetEnd(mm(bx, by))
        s.SetLayer(layer)
        s.SetWidth(FromMM(width))
        board.Add(s)


def place(out_pcb, out_dsn=None):
    board = pcbnew.BOARD()
    board.SetCopperLayerCount(2)
    nets = {}
    for n in design.all_nets():
        item = pcbnew.NETINFO_ITEM(board, n)
        board.Add(item)
        nets[n] = item

    ds = board.GetDesignSettings()
    nc = ds.m_NetSettings.m_DefaultNetClass
    nc.SetTrackWidth(FromMM(0.3))
    nc.SetClearance(FromMM(0.2))
    nc.SetViaDiameter(FromMM(VIA_D))
    nc.SetViaDrill(FromMM(VIA_DRILL))

    for ref, part in design.PARTS.items():
        fp = load_fp(part["footprint"])
        fp.SetReference(ref)
        fp.SetValue(part["value"])
        fp.SetPosition(mm(snap(part["x"]), snap(part["y"])))
        if part.get("rot"):
            fp.SetOrientationDegrees(part["rot"])
            pads = {p_.GetNumber(): p_.GetPosition() for p_ in fp.Pads()}
            if pads["2"].x < pads["1"].x:           # pins must run to the right
                fp.SetOrientationDegrees(360 - part["rot"])
        fp.Value().SetVisible(False)
        fp.Reference().SetTextSize(VECTOR2I(FromMM(1.0), FromMM(1.0)))
        by_num = {num: net for num, _n, net in part["pins"]}
        for pad in fp.Pads():
            net = by_num.get(pad.GetNumber())
            if net:
                pad.SetNet(nets[net])
        board.Add(fp)
        dx, dy = part.get("ref_at", (0.0, -3.0))
        fp.Reference().SetPosition(mm(part["x"] + dx, part["y"] + dy))
        if ref in ("J1", "J2"):
            fp.Reference().SetVisible(False)
        # Pin labels beside each socket pin (devkit and modules): name, then net if different.
        if part["side"] in ("L", "R"):
            for k, (num, pname, net) in enumerate(part["pins"]):
                text = pname
                if part.get("netlabels") and net and not net.startswith(pname):
                    text = "%s %s" % (pname, net)
                if part["side"] == "L":
                    add_text(board, text, part["x"] - 2.6, part["y"] + 2.54 * k, size=0.9, left=False)
                else:
                    add_text(board, text, part["x"] + 2.6, part["y"] + 2.54 * k, size=0.9, left=True)
        if part["side"] == "B":
            for pad in fp.Pads():
                pname = [n for (num, n, _x) in part["pins"] if num == pad.GetNumber()][0]
                pos = pad.GetPosition()
                t = pcbnew.PCB_TEXT(board)
                t.SetText(pname)
                t.SetPosition(VECTOR2I(pos.x, pos.y + FromMM(2.0)))
                t.SetLayer(pcbnew.F_SilkS)
                t.SetTextSize(VECTOR2I(FromMM(0.9), FromMM(0.9)))
                t.SetTextThickness(FromMM(0.15))
                t.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_LEFT)
                t.SetTextAngle(pcbnew.EDA_ANGLE(270, pcbnew.DEGREES_T))
                board.Add(t)
        if part["side"] == "P":
            add_text(board, part["value"].replace("TP ", ""), part["x"] - 1.5, part["y"] + 2.6, size=0.9)
        if part.get("note"):
            ndx, ndy, nleft = part["note"]
            add_text(board, part["value"], part["x"] + ndx, part["y"] + ndy, size=0.9, left=not nleft)
        elif part["side"] == "T" and ref.startswith("J") or ref.startswith("JP"):
            add_text(board, part["value"], part["x"] - 1.0, part["y"] + 6.5, size=0.9)

    for i, (hx, hy) in enumerate(design.MOUNT_HOLES):
        fp = load_fp(design.HOLE)
        fp.SetReference("H%d" % (i + 1))
        fp.SetPosition(mm(hx, hy))
        fp.Reference().SetVisible(False)
        fp.Value().SetVisible(False)
        board.Add(fp)

    # Outline, devkit footprint hint, product groups, titles.
    add_rect(board, 0, 0, design.BOARD_W, design.BOARD_H, pcbnew.Edge_Cuts, width=0.1)
    j1x = design.PARTS["J1"]["x"]
    j2x = design.PARTS["J2"]["x"]
    top = design.PARTS["J1"]["y"] - design.DEVKIT_EDGE_TO_PIN1
    add_rect(board, j1x - 1.27, top, j2x + 1.27, top + design.DEVKIT_LEN, pcbnew.F_SilkS, width=0.25)
    add_text(board, "USB end: keep tall parts and the cable path clear", j1x - 9.0, top + design.DEVKIT_LEN + 2.5, size=0.9)
    add_text(board, "ESP32-S3-DevKitC-1 (antenna at top)", j1x - 1.0, top + 20.0, size=0.9)
    for (x0, y0, x1, y1) in design.KEEPOUTS:
        add_rect(board, x0, max(y0, 1.0), x1, y1, pcbnew.F_SilkS, width=0.15)
        add_text(board, "ANTENNA: no copper", x0 + 1.0, y0 + 8.0, size=0.9)
    for (title, x0, y0, x1, y1) in design.GROUPS:
        add_rect(board, x0, y0, x1, y1, pcbnew.F_SilkS, width=0.2)
        add_text(board, title, x0 + 1.0, y1 - 1.5, size=1.4)
    add_text(board, "esp32-s3 carrier rev A  2026-12-21  phone + IoT", 4.0, design.BOARD_H - 1.8, size=1.0)

    pcbnew.SaveBoard(out_pcb, board)
    msg = ""
    if out_dsn:
        msg = ", dsn export %s" % ("ok" if pcbnew.ExportSpecctraDSN(board, out_dsn) else "FAILED")
    print("place: saved %s%s, %d nets" % (out_pcb, msg, len(nets)))


TRACK_W, CLEAR, VIA_D, VIA_DRILL = 0.3, 0.2, 1.1, 0.6
LAYERS = (pcbnew.F_Cu, pcbnew.B_Cu)


class Router:
    """Manhattan grid router on two layers. One cell = G mm; a track claims its cells,
    a via claims its cell and the 8 around it on both layers. Pads keep a round
    clearance zone sized from the real pad. Not an optimiser: it finds a legal path."""

    def __init__(self, board):
        self.board = board
        self.W = int(design.BOARD_W / G) + 1
        self.H = int(design.BOARD_H / G) + 1
        self.netid = {}
        self.pads = []          # (net id or -1, x, y, r) in mm (absolute)
        for fp in board.GetFootprints():
            for pad in fp.Pads():
                pos, sz = pad.GetPosition(), pad.GetSize()
                name = pad.GetNetname()
                if name and name not in self.netid:
                    self.netid[name] = len(self.netid) + 1
                self.pads.append((self.netid.get(name, -1) if name else -1, pcbnew.ToMM(pos.x), pcbnew.ToMM(pos.y),
                                  max(pcbnew.ToMM(sz.x), pcbnew.ToMM(sz.y)) / 2.0, name))
        self.base = self._base_owner()

    def cell(self, x, y):
        return int(round((x - OX) / G)), int(round((y - OY) / G))

    def xy(self, ix, iy):
        return OX + ix * G, OY + iy * G

    def _base_owner(self):
        own = [[[0] * self.H for _ in range(self.W)] for _ in range(2)]
        self.viablock = {}
        reach = TRACK_W / 2 + CLEAR
        for (nid, px, py, r, _n) in self.pads:
            R = r + reach
            cx, cy = self.cell(px, py)
            span = int((R + VIA_D) / G) + 2
            for ix in range(cx - span, cx + span + 1):
                for iy in range(cy - span, cy + span + 1):
                    if not (0 <= ix < self.W and 0 <= iy < self.H):
                        continue
                    x, y = self.xy(ix, iy)
                    d = ((x - px) ** 2 + (y - py) ** 2) ** 0.5
                    if d < r + VIA_D / 2 + CLEAR:
                        self.viablock.setdefault((ix, iy), set()).add(nid)
                    if d < R:
                        for l in (0, 1):
                            cur = own[l][ix][iy]
                            own[l][ix][iy] = nid if cur in (0, nid) else -1
        for (kx0, ky0, kx1, ky1) in design.KEEPOUTS:
            for ix in range(self.W):
                for iy in range(self.H):
                    x, y = self.xy(ix, iy)
                    if OX + kx0 - 0.5 <= x <= OX + kx1 + 0.5 and OY + ky0 - 0.5 <= y <= OY + ky1 + 0.5:
                        for l in (0, 1):
                            own[l][ix][iy] = -1
        edge = 0.8
        for ix in range(self.W):
            for iy in range(self.H):
                x, y = self.xy(ix, iy)
                if x < OX + edge or y < OY + edge or x > OX + design.BOARD_W - edge or y > OY + design.BOARD_H - edge:
                    for l in (0, 1):
                        own[l][ix][iy] = -1
        return own

    def _via_ok(self, own, n, ix, iy):
        if not self.viablock.get((ix, iy), {n}) <= {n}:
            return False
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                x, y = ix + dx, iy + dy
                if not (0 <= x < self.W and 0 <= y < self.H):
                    return False
                for l in (0, 1):
                    if own[l][x][y] not in (0, n):
                        return False
        return True

    def route_net(self, own, name, terms, tree):
        """Connect all pad terminals of one net; returns list of paths or None."""
        n = self.netid[name]
        paths = []
        left = list(terms[1:])
        tree.update((l, terms[0][0], terms[0][1]) for l in (0, 1))
        while left:
            # nearest unconnected terminal first
            left.sort(key=lambda t: min(abs(t[0] - c[1]) + abs(t[1] - c[2]) for c in tree))
            t = left.pop(0)
            path = self._search(own, n, t, tree)
            if path is None:
                return None
            for k, (l, ix, iy) in enumerate(path):
                own[l][ix][iy] = n
                tree.add((l, ix, iy))
                if k and path[k - 1][0] != l:
                    for dx in (-1, 0, 1):
                        for dy in (-1, 0, 1):
                            for ll in (0, 1):
                                own[ll][ix + dx][iy + dy] = n
            tree.update((l, t[0], t[1]) for l in (0, 1))
            paths.append(path)
        return paths

    def _search(self, own, n, start, goals):
        import heapq
        gx = [g[1] for g in goals]
        gy = [g[2] for g in goals]
        bx0, bx1, by0, by1 = min(gx), max(gx), min(gy), max(gy)

        def h(ix, iy):          # distance to the goal tree's bounding box: never too high
            return max(0, bx0 - ix, ix - bx1) + max(0, by0 - iy, iy - by1)

        pq, best, parent = [], {}, {}
        for l in (0, 1):
            s = (l, start[0], start[1], 4)
            best[s] = 0.0
            heapq.heappush(pq, (h(start[0], start[1]), s))
        found = None
        while pq:
            f_, st = heapq.heappop(pq)
            l, ix, iy, d = st
            c = best.get(st, 1e9)
            if f_ > c + h(ix, iy) + 1e-9:
                continue
            if (l, ix, iy) in goals and (ix, iy) != (start[0], start[1]):
                found = st
                break
            for nd, (dx, dy) in enumerate(((1, 0), (-1, 0), (0, 1), (0, -1))):
                x, y = ix + dx, iy + dy
                if 0 <= x < self.W and 0 <= y < self.H and own[l][x][y] in (0, n):
                    nc = c + 1.0 + (0.4 if d not in (4, nd) else 0.0)
                    ns = (l, x, y, nd)
                    if nc < best.get(ns, 1e9):
                        best[ns], parent[ns] = nc, st
                        heapq.heappush(pq, (nc + h(x, y), ns))
            if own[1 - l][ix][iy] in (0, n) and self._via_ok(own, n, ix, iy):
                ns = (1 - l, ix, iy, 4)
                nc = c + 8.0
                if nc < best.get(ns, 1e9):
                    best[ns], parent[ns] = nc, st
                    heapq.heappush(pq, (nc + h(ix, iy), ns))
        if not found:
            return None
        out, st = [], found
        while True:
            out.append(st[0:3])
            if st not in parent:
                break
            st = parent[st]
        out.reverse()
        return out


def emit(board, router, name, paths, term_xy):
    item = board.FindNet(name)

    def track(a, b, layer):
        if a == b:
            return
        t = pcbnew.PCB_TRACK(board)
        t.SetStart(VECTOR2I(FromMM(a[0]), FromMM(a[1])))
        t.SetEnd(VECTOR2I(FromMM(b[0]), FromMM(b[1])))
        t.SetWidth(FromMM(TRACK_W))
        t.SetLayer(layer)
        t.SetNet(item)
        board.Add(t)

    for path in paths:
        i = 0
        while i < len(path) - 1:
            l, ix, iy = path[i]
            if path[i + 1][0] != l:                       # via
                v = pcbnew.PCB_VIA(board)
                x, y = router.xy(ix, iy)
                v.SetPosition(VECTOR2I(FromMM(x), FromMM(y)))
                v.SetWidth(FromMM(VIA_D))
                v.SetDrill(FromMM(VIA_DRILL))
                v.SetViaType(pcbnew.VIATYPE_THROUGH)
                v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu)
                v.SetNet(item)
                board.Add(v)
                i += 1
                continue
            j = i + 1                                      # longest straight run on this layer
            dx, dy = path[j][1] - ix, path[j][2] - iy
            while j + 1 < len(path) and path[j + 1][0] == l and (path[j + 1][1] - path[j][1], path[j + 1][2] - path[j][2]) == (dx, dy):
                j += 1
            track(router.xy(ix, iy), router.xy(path[j][1], path[j][2]), LAYERS[l])
            i = j
        # stubs from an off-grid pad centre to its terminal cell, on the path's layer
        for end in (path[0], path[-1]):
            pxy = term_xy.get((end[1], end[2]))
            if pxy:
                track(router.xy(end[1], end[2]), pxy, LAYERS[end[0]])


def route(in_pcb, out_pcb):
    import random
    board = pcbnew.LoadBoard(in_pcb)
    router = Router(board)
    todo = {}
    term_xy = {}
    for (nid, px, py, r, name) in router.pads:
        if name and name != "GND":
            c = router.cell(px, py)
            todo.setdefault(name, []).append(c)
            term_xy[(name, c)] = (px, py)
    # The pour is cut in two by the signal bundles under the devkit unless something
    # joins the left and right halves: a GND track between the devkit's two bottom
    # GND pins, routed before anything else.
    link = []
    for (nid, px, py, r, name) in router.pads:
        if name == "GND" and any(abs(px - (OX + design.PARTS[ref]["x"])) < 0.2 and
                                 abs(py - (OY + design.PARTS[ref]["y"] + 2.54 * 21)) < 0.2
                                 for ref in ("J1", "J2")):
            c = router.cell(px, py)
            link.append(c)
            term_xy[("GND", c)] = (px, py)
    if len(link) == 2:
        todo["GND"] = link
    # Short signal nets first (they have the fewest ways round), the multi-pin supply
    # nets last: routed first, they would wall off the lanes the signals need.
    def span(k):
        t = todo[k]
        return (max(c[0] for c in t) - min(c[0] for c in t)) + (max(c[1] for c in t) - min(c[1] for c in t))
    signals = sorted((k for k in todo if len(todo[k]) <= 3 and k != "GND"), key=lambda k: (span(k), k))
    supplies = sorted((k for k in todo if len(todo[k]) > 3), key=lambda k: (len(todo[k]), k))
    first = ["GND"] if "GND" in todo else []
    names = first + signals + supplies
    best = None
    for attempt in range(60):
        order = list(names)
        if attempt:
            rnd = random.Random(attempt)
            head = signals[:]
            rnd.shuffle(head)
            if attempt % 2:          # odd attempts: longest signals first
                head.sort(key=lambda k: -span(k) + rnd.random() * 8)
            order = first + head + supplies
        own = [[col[:] for col in layer] for layer in router.base]
        result, failed = {}, None
        for name in order:
            terms = todo[name]
            paths = router.route_net(own, name, terms, set())
            if paths is None:
                failed = name
                break
            result[name] = paths
        if failed is None:
            best = result
            best_own = own
            print("route: all %d nets routed on attempt %d" % (len(result), attempt + 1))
            break
        print("route: attempt %d failed on %s" % (attempt + 1, failed))
    if best is None:
        raise SystemExit("route: no complete routing found")
    # Tie every GND pad into the GND network wherever a path exists, so that no pad is left
    # inside a pour fragment of its own. A pad with no path is enclosed by other nets.
    gnd_id = router.netid.get("GND")
    gnd_cells = [router.cell(px, py) for (nid, px, py, r, name) in router.pads if name == "GND"]
    for (nid, px, py, r, name) in router.pads:
        if name == "GND":
            term_xy[("GND", router.cell(px, py))] = (px, py)
    if gnd_id and gnd_cells:
        tree = set()
        gpaths = best.setdefault("GND", [])
        for p in gpaths:
            tree.update(p)
        if not tree:
            tree.update((l, gnd_cells[0][0], gnd_cells[0][1]) for l in (0, 1))
        pending = [c for c in gnd_cells if (0, c[0], c[1]) not in tree]
        joined = skipped = 0
        while pending:
            pending.sort(key=lambda t: min(abs(t[0] - c[1]) + abs(t[1] - c[2]) for c in tree))
            t = pending.pop(0)
            if (0, t[0], t[1]) in tree:
                continue
            path = router._search(best_own, gnd_id, t, tree)
            if path is None:
                skipped += 1
                continue
            for k, (l, ix, iy) in enumerate(path):
                best_own[l][ix][iy] = gnd_id
                tree.add((l, ix, iy))
                if k and path[k - 1][0] != l:
                    for dx in (-1, 0, 1):
                        for dy in (-1, 0, 1):
                            for ll in (0, 1):
                                best_own[ll][ix + dx][iy + dy] = gnd_id
            tree.update((l, t[0], t[1]) for l in (0, 1))
            gpaths.append(path)
            joined += 1
        print("route: GND pads tied by track: %d, left to the pour: %d" % (joined, skipped))
    for name, paths in best.items():
        emit(board, router, name, paths, {c: xy for (n2, c), xy in term_xy.items() if n2 == name})
    # GND stitching vias on a coarse grid, wherever the router left room: they tie the two
    # GND pours together so that neither layer has an island.
    gnd = router.netid.get("GND")
    item = board.FindNet("GND")
    stitched = 0
    if gnd:
        for ix in range(8, router.W - 8, 11):
            for iy in range(8, router.H - 8, 11):
                roomy = all(best_own[l][ix + dx][iy + dy] == 0 for l in (0, 1)
                            for dx in range(-2, 3) for dy in range(-2, 3))   # 1.27 mm clear all round
                if roomy and router._via_ok(best_own, gnd, ix, iy):
                    for dx in (-1, 0, 1):
                        for dy in (-1, 0, 1):
                            best_own[0][ix + dx][iy + dy] = gnd
                            best_own[1][ix + dx][iy + dy] = gnd
                    v = pcbnew.PCB_VIA(board)
                    x, y = router.xy(ix, iy)
                    v.SetPosition(VECTOR2I(FromMM(x), FromMM(y)))
                    v.SetWidth(FromMM(VIA_D))
                    v.SetDrill(FromMM(VIA_DRILL))
                    v.SetViaType(pcbnew.VIATYPE_THROUGH)
                    v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu)
                    v.SetNet(item)
                    board.Add(v)
                    stitched += 1
    pcbnew.SaveBoard(out_pcb, board)
    print("route: saved %s (%d GND stitching vias)" % (out_pcb, stitched))


def pour(in_pcb, out_pcb):
    board = pcbnew.LoadBoard(in_pcb)
    gnd = board.FindNet("GND")
    for layer in (pcbnew.F_Cu, pcbnew.B_Cu):
        z = pcbnew.ZONE(board)
        z.SetLayer(layer)
        z.SetNet(gnd)
        ol = z.Outline()
        ol.NewOutline()
        for (x, y) in ((EDGE_MARGIN, EDGE_MARGIN), (design.BOARD_W - EDGE_MARGIN, EDGE_MARGIN),
                       (design.BOARD_W - EDGE_MARGIN, design.BOARD_H - EDGE_MARGIN),
                       (EDGE_MARGIN, design.BOARD_H - EDGE_MARGIN)):
            ol.Append(FromMM(OX + x), FromMM(OY + y))
        z.SetMinThickness(FromMM(0.25))
        z.SetLocalClearance(FromMM(0.3))
        z.SetPadConnection(pcbnew.ZONE_CONNECTION_FULL)
        z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
        board.Add(z)
    for (kx0, ky0, kx1, ky1) in design.KEEPOUTS:
        k = pcbnew.ZONE(board)
        k.SetIsRuleArea(True)
        k.SetLayerSet(pcbnew.LSET.AllCuMask())
        k.SetDoNotAllowCopperPour(True)
        k.SetDoNotAllowTracks(True)
        k.SetDoNotAllowVias(True)
        k.SetDoNotAllowPads(False)
        k.SetDoNotAllowFootprints(False)
        ol = k.Outline()
        ol.NewOutline()
        for (x, y) in ((kx0, ky0), (kx1, ky0), (kx1, ky1), (kx0, ky1)):
            ol.Append(FromMM(OX + x), FromMM(OY + y))
        board.Add(k)
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    pcbnew.SaveBoard(out_pcb, board)
    print("pour: saved %s (GND pour on both layers)" % out_pcb)


def nets_json(pcb):
    board = pcbnew.LoadBoard(pcb)
    out = {}
    for fp in board.GetFootprints():
        for pad in fp.Pads():
            n = pad.GetNetname()
            if n:
                out.setdefault(n, []).append("%s.%s" % (fp.GetReference(), pad.GetNumber()))
    print(json.dumps({k: sorted(v) for k, v in out.items()}, indent=1, sort_keys=True))


if __name__ == "__main__":
    cmd = sys.argv[1]
    if cmd == "place":
        place(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
    elif cmd == "route":
        route(sys.argv[2], sys.argv[3])
    elif cmd == "pour":
        pour(sys.argv[2], sys.argv[3])
    elif cmd == "nets":
        nets_json(sys.argv[2])
    else:
        raise SystemExit("usage: gen_pcb.py place|route|pour|nets ...")
