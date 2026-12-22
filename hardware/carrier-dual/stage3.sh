#!/usr/bin/env bash
# File: hardware/carrier-dual/stage3.sh
# Created: 2026-12-22
# Description: Stage 3 (KiCad container): import the Freerouting session, pour the ground
#   planes, run ERC and DRC, cross-check the nets, write Gerbers, drill files and PDFs.
set -euo pipefail
export PYTHONUNBUFFERED=1
O=/work/out-dual
python3 - <<PY
import pcbnew
b = pcbnew.LoadBoard("$O/carrier-dual-unrouted.kicad_pcb")
print("ses import", pcbnew.ImportSpecctraSES(b, "$O/carrier-dual.ses"))
pcbnew.SaveBoard("$O/carrier-dual-routed.kicad_pcb", b)
PY
python3 gen_pcb.py pour $O/carrier-dual-routed.kicad_pcb $O/carrier-dual.kicad_pcb
rm -f $O/carrier-dual-unrouted.kicad_pcb $O/carrier-dual-routed.kicad_pcb $O/carrier-dual-unrouted.kicad_prl $O/carrier-dual-unrouted.kicad_pro $O/carrier-dual-routed.kicad_pro
bash /work/carrier-dual/export.sh
