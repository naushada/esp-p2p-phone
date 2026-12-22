# Carrier board: order checklist

Use this before sending the Gerbers to any PCB maker. Tick each box. The board design is in
[`README.md`](README.md); the files to send are in `out/`.

## 1. Confirm the design against your real parts (do this first)

- [ ] **Devkit row spacing.** Print `out/carrier-fit.pdf` at 100 % (no "fit to page"), lay the ESP32 devkit on it: all 30 pins fall in the holes. The design assumes 25.4 mm between the rows (`DEVKIT_ROW_PITCH` in `carrier/design.py`).
- [ ] **Devkit pin labels** match the left row `EN VP VN D34 D35 D32 D33 D25 D26 D27 D14 D12 D13 GND VIN` and the right row `D23 D22 TX0 RX0 D21 D19 D18 D5 TX2 RX2 D4 D2 D15 GND 3V3`, antenna end first.
- [ ] **INMP441 pin order** read from your module's silkscreen. The design assumes `L/R WS SCK SD VDD GND` (`MIC_PINS`), which is a guess.
- [ ] **LCD pin order** matches the back of your module: `VCC GND CS RESET DC SDI SCK LED SDO T_CLK T_CS T_DIN T_DO T_IRQ`.
- [ ] **MAX98357A order** is `VIN GND SD GAIN DIN BCLK LRC`; match the silkscreen names.
- [ ] If anything above differs, edit `carrier/design.py`, run `hardware/build-hw.sh`, and check the new `out/erc.rpt` and `out/drc.rpt`.

## 2. Check the generated files

- [ ] `out/erc.rpt`: 0 violations (rebuilt after the breakout, test points and `JP1` were added).
- [ ] `out/drc.rpt`: no clearance, short, hole or unconnected-item entries (silkscreen-overlap warnings are cosmetic).
- [ ] The build printed `check_nets: 22 nets, OK (schematic = pcb = design)`.
- [ ] Open `out/carrier.kicad_pcb` in KiCad (or the maker's Gerber preview) and look at the board once.

## 2b. If you already sent an older zip

- [ ] The board grew from 100 x 80 to 100 x 90 mm and gained `J10`/`J11` (breakout), `TP1`-`TP4` and `JP1`. Send the new `out/carrier-gerbers.zip` and the revised size to every vendor you wrote to (follow-up text is in `emails/email/techno.md` and `emails/email/pcb-india.md`).

## 3. Board specification to quote

| Item | Value |
|---|---|
| Layers | 2, plated through-holes |
| Size | 100 x 90 mm |
| Thickness | 1.6 mm, FR-4 |
| Copper | 35 micron (1 oz) |
| Smallest track / gap | 0.3 mm / 0.2 mm (about 12 / 8 mil) |
| Smallest hole | 0.6 mm drill vias with 1.1 mm pad (one maker's minimum) |
| Surface finish | Leaded HASL (Sn-Pb); the vendor cannot do lead-free. Not RoHS compliant |
| Solder mask | both sides, any colour |
| Silkscreen | white, top side; smallest text 0.9 mm tall |
| Outline | plain rectangle on `Edge.Cuts` with four 3.2 mm mounting holes |
| Quantity | start with 2 to 5 |

## 4. Questions to ask the maker

- [ ] Do you accept this Gerber and Excellon drill set (`out/carrier-gerbers.zip`) as it is?
- [ ] Price and lead time for 2, 5 and 10 boards, with the price including tax and shipping.
- [ ] Do you print a white silkscreen legend, and is 0.9 mm text readable?
- [ ] Is every board electrically tested?
- [ ] What is the minimum order quantity?
- [ ] Can you send a photo of a finished board of the same kind?
- [ ] Does the quote name the surface finish (leaded HASL)?

## 5. Files to attach

- [ ] `out/carrier-gerbers.zip` (copper, mask, paste, silkscreen, outline and drill, 12 files).
- [ ] `out/carrier-schematic.pdf` (for reference).
- [ ] A short note with the table in section 3.

## 5b. Parts to buy for the new items

- [ ] 2 x 1x12 pin header, 2.54 mm (breakout `J10`, `J11`).
- [ ] 1 x 1x2 pin header and **1 jumper shunt** (`JP1`; the board gets no power from the devkit without the shunt).
- [ ] 4 x test-point pins or loops (`TP1` to `TP4`, 1.0 mm hole), or leave the pads bare and probe them directly.

## 6. When the boards arrive

- [ ] Hold a bare board against the devkit and each module before soldering anything.
- [ ] With a multimeter in continuity mode, check each 3V3 and GND pin pair on the sockets for a short (there must be none) before the first power-up.
- [ ] Fit the `JP1` jumper shunt (normal use) before first power-up.
- [ ] Solder the sockets and passives, plug the parts in, and run `docs/BUILD.md` section 6 from step 1 again.
- [ ] Record the result in `docs/VERIFICATION.md`.
