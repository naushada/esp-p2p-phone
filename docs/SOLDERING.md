# Soldering guide for this project

Status: draft, written 2026-12-19 for a first-time solderer. The tool list and tips come
from general knowledge plus the two tutorials linked at the end. Models, prices and
stock were **not** checked: confirm each item before buying.

Everything in this project is **through-hole** work (header pins, module pins, wires), so
you do not need a hot-air station or any surface-mount tools.

## 1. The bench

![A starter bench, seen from above](images/soldering-bench-layout.svg)

Schematic layout, not a photograph. Put the iron on your dominant-hand side.

## 2. Shopping list

| Tool | What to get | Why |
|---|---|---|
| Soldering iron | A **temperature-controlled** one, not a fixed pencil. Either a USB-C iron (for example Pinecil or Miniware TS101; check the power adapter it needs) or a bench station (for example Hakko FX-888D). Adafruit's guide says a pencil iron should be at least 25 W. | Steady heat is the biggest help for a beginner. |
| Tip | Small conical, or a 1 to 2 mm chisel | Fits header pins without touching neighbours. |
| Solder | 0.6 to 0.8 mm, rosin-core. 60/40 or 63/37 leaded is easiest to learn on; lead-free works but needs more heat. | Thin solder gives control. |
| Flux | Flux pen, or a small syringe of paste | Helps solder flow; rescues bad joints. |
| Desoldering braid | 2 mm | Removes bridges and blobs. |
| Solder pump | Hand "solder sucker" | Clears a joint you want to redo. |
| Tip cleaner | Brass wool, plus tip tinner | Keeps the tip shiny. |
| Multimeter | Any basic one with a continuity beeper | Finds shorts before power-up (see section 5). |
| Magnifier and light | 10x loupe or cheap USB microscope, and a bright lamp | You can see strands and bridges. |
| Holding | Helping-hands stand or small vice, and Blu-Tack | The part stays still while you solder. |
| Hand tools | Fine-tip tweezers, flush cutters, wire strippers | Clip leads and lift stray strands. |
| Cleaning | Isopropyl alcohol (90% or higher) and a stiff brush | Removes flux residue, which can conduct. |
| Heat-proof silicone mat | About 30x20 cm or larger, rated to about 500 C (932 F) | A hot tip or a drop of solder will not mark the table. Parts and screws stay put. |
| Safety | Safety glasses, small fan or fume extractor, iron stand | Clipped leads fly, fumes are unpleasant, the tip is hot. |

Skip for now: a hot-air station and an expensive fume extractor.

## 3. One joint, step by step

![Soldering a through-hole joint: four steps, good and bad joints, and the check before power-up](images/soldering-joint-guide.svg)

1. Heat the pin and the pad **together**, about 1 to 2 seconds.
2. Feed solder to the joint, **not to the iron**.
3. Pull the solder away first. A small amount is enough.
4. Then lift the iron. About 3 seconds in all; keep the part still until it cools.

A good joint is shiny and shaped like a small cone. Dull and lumpy means a cold joint:
add flux and reheat.

## 4. Beginner tips

1. **Practise first.** Half an hour on scrap perfboard and a strip of header pins, before
   touching a real module.
2. **Temperature.** Adafruit's guide sets 370 C for 60/40 solder and 400 C for lead-free
   (on a temperature-controlled iron). If pads discolour or lift, turn it down. It
   describes pencil irons, so check the maker's advice for a USB iron.
3. **Keep the tip clean and tinned.** Wipe it on brass wool, then touch a little solder
   to it before each joint.
4. **Less solder is better.** Too much is how bridges form.
5. **Headers.** Solder one pin first, check the header is straight, reflow that pin
   while you press it level, then do the rest. Pushing the header into a breadboard
   holds it straight.
6. **Wires.** Twist and tin stranded ends first, and clip stray strands. A loose strand
   is the likely cause of this project's mic fault (SD shorted to VDD, see
   `VERIFICATION.md`).
7. **Fixing a bridge.** Flux on it, press the braid on it, heat the braid until the
   solder runs into it.
8. **Clean and inspect every time.** Brush with isopropyl alcohol, look at every joint
   under the magnifier, check that neighbouring pins do not touch.
9. **Safety.** Ventilate, wash your hands after handling leaded solder, never touch
   the tip, and put the iron in its stand whenever you look away.

## 5. Check before you power anything up

Do this with the power off and USB unplugged.

1. Brush the board with isopropyl alcohol and let it dry.
2. Look at every joint under the magnifier: shiny cones, no blobs, no strands.
3. Multimeter on the continuity (beep) setting.
4. **3V3 to GND must not beep.** Neighbouring signal pins must not beep either. For
   the mic, that includes SD against VDD. A beep means a short: find it first.

## 6. Applying it to this project

- **Mic (INMP441).** The bench mic has a thin metal strand between the VDD and SD
  joints. Lifting it with fine tweezers under the magnifier may be enough; if it is
  fused into a joint you need the iron, flux and braid. After that, run the beep test
  between SD and VDD, then resume verification.
- **Pin order.** The INMP441 pin order in `HARDWARE.md` was read from a blurry photo.
  Check it against your module before soldering wires.
- **Before the first power-up of any new build**, run the section 5 checks.

## 7. Practice materials (use these before the real module)

Spend an evening on these first. They cost very little.

| Item | What to get | Why |
|---|---|---|
| Perfboard | 7x9 cm, 2.54 mm hole pitch, single-sided, 3 or more pieces | Practise on the same hole spacing as the module pins. Make mistakes and desolder them. |
| Header strips | 40x1 male 2.54 mm pin strips, 2 or more | The same part you will solder to the mic and the amp. Practise straight, level headers. |
| Spare solder | One extra reel or tube of the 0.8 mm solder | Practice joints use a lot more than you expect. |
| Stranded hook-up wire | Any thin stranded wire, a few metres | Practise twist, tin, clip stray strands, then solder to a pad. This is the exact skill the mic fault needed. |
| Beginner kit (optional) | A 25 W starter kit that includes an iron, stand, solder and wick | A cheap way to start if you do not want to buy each tool. A fixed 25 W iron is not temperature-controlled, so see the temperature tip in section 4. |

A practice routine:
1. Solder a header strip onto the perfboard. Check it is straight.
2. Fix a bridge on purpose: solder two neighbouring pins together, then clear it with flux and braid.
3. Redo a bad joint: reheat it with flux until it is shiny.
4. Tin the end of a stranded wire, solder it to a pad, clip the stray strands, and pull gently to test.
5. Run the section 5 beep test on the result. Neighbouring pins should not beep.

## 8. Where to buy, India (online)

Prices below are from search listings on 2026-12-19 and were **not** checked on the
live pages: they change, and some items showed "out of stock". "+GST" means the shown
price excludes GST. I did not check delivery to Pune for any of these. Enter your
PIN code at checkout. Open each page and confirm before ordering.

| Item | Listing | Price seen | Notes |
|---|---|---|---|
| Silicone mat, 30x20 cm (magnetic, ESD) | [Probots](https://probots.co.in/esd-anti-static-magnetic-silicone-heat-insulation-working-mat-blue-repair-workbench-300x200mm.html) | about 169 +GST | Rated to 500 C. Small but enough for one board. |
| Silicone mat, 45x35 cm | [Probots](https://probots.co.in/esd-anti-static-magnetic-silicone-heat-insulation-working-mat-blue-s-160-repair-workbench-450x350mm.html) | about 847 +GST | More room for tools. |
| Silicone mat, 17.7x11.8 in (about 45x30 cm), magnetic | [Quartz Components](https://quartzcomponents.com/products/17-7-x-11-8-inch-heat-insulation-silicone-magnetic-soldering-repair-mat) | 395 +GST | Rated to 500 C. |
| Silicone mat, 12.7x9 in | [Quartz Components](https://quartzcomponents.com/products/12-7-x-9-inch-heat-insulation-silicone-soldering-mat) | not seen | Smaller option. |
| Silicone mat, 30x20 cm | [Electronicscomp](https://electronicscomp.com/heat-insulation-silicone-working-mat-3020cm) | not seen | |
| Starter kit (iron, stand, solder, wick) | [Robocraze, Noel 7-in-1](https://robocraze.com/products/noel-7-in-1-beginner-soldering-kit) | 439 | Fixed-power iron. |
| Starter kit | [Robocraze, 8-in-1 25 W](https://robocraze.com/products/8-in-1-25w-soldering-iron-kit) | 399 | Fixed-power iron. |
| Temperature-controlled station (936 type) | [Robu, Hamming 936](https://aws.robu.in/product/hamming-soldering-station-936) | not seen | A generic 936-style station. Other sellers listed 936 clones at about 2,800 to 3,500. I found no Pinecil listing. |
| Solder wire 0.8 mm, 50 g | [Robu](https://aws.robu.in/product/solder-wire-0-8mm50g) | 229 | One page showed it out of stock. See also [Robu solder and flux](https://robu.in/product-category/solder-wires-and-flux/). |
| Flux paste | [Robocraze, Noel 10 g](https://robocraze.com/products/noel-solder-paste-flux-10gm-pack-white) | about 25 to 39 | Also see the [flux collection](https://robocraze.com/collections/flux-sponge). |
| Desoldering wick | [Robocraze, Noel wick](https://robocraze.com/pages/noel-india) | about 28 | Check width (2 mm is best) on the product page. [Indeonline](https://indeonline.in/inde/category/soldering-accessories/wicks-for-desoldering) lists 2 mm no-clean wick. |
| Perfboard 7x9 cm | [Zbotic](https://zbotic.in/product/7-x-9-cm-universal-pcb-prototype-board-single-sided-2-54mm-hole-pitch/) | about 36 | Its text has a typo ("54mm"). Confirm 2.54 mm pitch. |
| Perfboard 7x9 cm | [DNA Tech India](https://www.dnatechindia.com/7x9%20cm-universal-pcb-prototype-board-single-sided-2.54mm-hole-pitch-buy-in-india.html) | not seen | Also lists a cheaper paper-phenolic version. Prefer the FR4 one. |
| Perfboard, 5-piece pack | [Robodo](https://robodo.in/products/5-pieces-general-purpose-perforated-pcb-boards-7-x-9-cm-perfboard) | not seen | Stock unclear. |
| Header strips, 40x1 male | [Probots](https://probots.co.in/40-x-1-male-header-pins-long-1.html) | about 20 +GST | This one is a long-pin type. |
| Header strips, pack of 50 | [Robocraze](https://robocraze.com/products/40x1-pin-2-54mm-single-row-straight-male-pin-header-strip-pack-of-50) | 232 | More than you need. |
| Header strips, pack of 10 | [Zbotic](https://zbotic.in/product/2-54mm-single-row-male-1x40-pin-header-strip-red/) | about 38 | |
| Helping hands with magnifier and LED | [Quartz Components, MG16126](https://quartzcomponents.com/products/mg16126-helping-hand-for-pcb-with-multifunctional-magnifier-magnifying-glass-and-soldering-iron-stand-with-led-light) | 390 +GST | Same TE-801 style as the others. |
| Helping hands with magnifier and LED | [Robocraze](https://robocraze.com/products/helping-hand-magnifier-led-glass-with-soldering-stand) | 442 | |
| Multimeter with continuity buzzer (DT830) | [Quartz Components](https://quartzcomponents.com/collections/multimeters/products/digital-multimeter) | not seen | Check that the listing mentions the buzzer. |
| Multimeter with continuity buzzer (DT830) | [Kitsguru](https://kitsguru.com/products/dt830d-digital-multimeter-yellow) | about 209 | Also on [DNA Tech India](https://www.dnatechindia.com/Multimeter-DT830D.html). |
| Tweezers and cutter | [Robocraze, Soldron tweezer and cutter pouch](https://robocraze.com/products/soldron-tweezer-and-cutter-pouch-set) | not seen | The cutter in a set like this is basic. |
| ESD tweezers, set of 7 | [Quartz Components](https://quartzcomponents.com/collections/all/products/esd-anti-static-stainless-steel-tweezers-set-of-7) | not seen | For lifting the mic strand, a fine-tip pair is the one you need. |

**Not found in my searches** (buy from a local electronics shop or look on the
[Robocraze soldering accessories](https://robocraze.com/collections/soldering-accessories) and
[Quartz Components soldering accessories](https://quartzcomponents.com/collections/soldering-accessories)
pages): brass-wool tip cleaner, tip tinner, isopropyl alcohol (90% or higher), safety
glasses, a flush cutter, and a small fan.

## 9. Tutorials with real photographs

- [Adafruit Guide To Excellent Soldering](https://learn.adafruit.com/adafruit-guide-excellent-soldering):
  tools, preparation, technique, and a final page of common problems with fixes.
- [SparkFun: How to Solder, Through-Hole Soldering](https://learn.sparkfun.com/tutorials/how-to-solder-through-hole-soldering):
  the "Soldering Your First Component" and "Advanced Techniques and Troubleshooting"
  pages cover good and bad joints, flux residue and multimeter checks.

The drawings are generated by `images/src/gen_soldering.py`.
