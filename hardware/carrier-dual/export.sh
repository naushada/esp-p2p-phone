#!/usr/bin/env bash
# File: hardware/carrier-dual/export.sh
# Created: 2026-12-22
# Description: Checks the finished board (ERC, DRC, net cross-check) and writes Gerbers, drill
#   files and PDFs. Run in the KiCad container from hardware/carrier-dual.
set -euo pipefail
export PYTHONUNBUFFERED=1
O=/work/out-dual
kicad-cli sch erc --output $O/erc.rpt --severity-all $O/carrier-dual.kicad_sch | tail -2
kicad-cli pcb drc --output $O/drc.rpt --severity-all --format report $O/carrier-dual.kicad_pcb | tail -3
kicad-cli sch export netlist --format kicadxml --output $O/carrier-dual.xml $O/carrier-dual.kicad_sch > /dev/null
python3 gen_pcb.py nets $O/carrier-dual.kicad_pcb > $O/pcb-nets.json
python3 check_nets.py $O/carrier-dual.xml $O/pcb-nets.json
mkdir -p $O/gerbers
kicad-cli pcb export gerbers --output $O/gerbers/ --layers F.Cu,B.Cu,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts $O/carrier-dual.kicad_pcb > /dev/null
kicad-cli pcb export drill --output $O/gerbers/ --format excellon --excellon-units mm --generate-map --map-format pdf $O/carrier-dual.kicad_pcb > /dev/null
kicad-cli sch export pdf --output $O/carrier-dual-schematic.pdf $O/carrier-dual.kicad_sch > /dev/null
kicad-cli pcb export pdf --output $O/carrier-dual-fit.pdf --layers F.Silkscreen,Edge.Cuts --drill-shape-opt 2 --black-and-white $O/carrier-dual.kicad_pcb > /dev/null
rm -f $O/carrier-dual*.dsn $O/carrier-dual*.ses
