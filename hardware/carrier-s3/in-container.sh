#!/usr/bin/env bash
# File: hardware/carrier-s3/in-container.sh
# Created: 2026-12-21
# Description: The steps build-hw.sh runs inside the KiCad container (working dir
#   /work/carrier-s3, outputs to /work/out): generate, route, pour, ERC, DRC, net
#   cross-check, Gerbers and drill files, PDFs.
set -euo pipefail
export PYTHONUNBUFFERED=1
O=/work/out-s3
python3 gen_sch.py $O/carrier-s3.kicad_sch $O/carrier-s3.kicad_sym
printf '(sym_lib_table (version 7)\n  (lib (name "carrier-s3")(type "KiCad")(uri "${KIPRJMOD}/carrier-s3.kicad_sym")(options "")(descr "generated"))\n)\n' > $O/sym-lib-table
echo '{"meta":{"version":1}}' > $O/carrier-s3.kicad_pro
python3 gen_pcb.py place $O/carrier-s3-unrouted.kicad_pcb
python3 gen_pcb.py route $O/carrier-s3-unrouted.kicad_pcb $O/carrier-s3-routed.kicad_pcb
python3 gen_pcb.py pour $O/carrier-s3-routed.kicad_pcb $O/carrier-s3.kicad_pcb
rm -f $O/carrier-s3-unrouted.kicad_pcb $O/carrier-s3-routed.kicad_pcb $O/carrier-s3-unrouted.kicad_prl
kicad-cli sch erc --output $O/erc.rpt --severity-all $O/carrier-s3.kicad_sch | tail -2
kicad-cli pcb drc --output $O/drc.rpt --severity-all --format report $O/carrier-s3.kicad_pcb | tail -3
kicad-cli sch export netlist --format kicadxml --output $O/carrier-s3.xml $O/carrier-s3.kicad_sch > /dev/null
python3 gen_pcb.py nets $O/carrier-s3.kicad_pcb > $O/pcb-nets.json
python3 check_nets.py $O/carrier-s3.xml $O/pcb-nets.json
mkdir -p $O/gerbers
kicad-cli pcb export gerbers --output $O/gerbers/ --layers F.Cu,B.Cu,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts $O/carrier-s3.kicad_pcb > /dev/null
kicad-cli pcb export drill --output $O/gerbers/ --format excellon --excellon-units mm --generate-map --map-format pdf $O/carrier-s3.kicad_pcb > /dev/null
kicad-cli sch export pdf --output $O/carrier-s3-schematic.pdf $O/carrier-s3.kicad_sch > /dev/null
kicad-cli pcb export pdf --output $O/carrier-s3-fit.pdf --layers F.Silkscreen,Edge.Cuts --drill-shape-opt 2 --black-and-white $O/carrier-s3.kicad_pcb > /dev/null
rm -f $O/carrier-s3-routed.kicad_pro $O/carrier-s3-unrouted.kicad_pro $O/carrier-s3.dsn
