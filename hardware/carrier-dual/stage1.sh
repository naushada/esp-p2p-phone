#!/usr/bin/env bash
# File: hardware/carrier-dual/stage1.sh
# Created: 2026-12-22
# Description: Stage 1 (KiCad container): generate the schematic, place the parts, export
#   the Specctra .dsn for Freerouting.
set -euo pipefail
export PYTHONUNBUFFERED=1
O=/work/out-dual
python3 gen_sch.py $O/carrier-dual.kicad_sch $O/carrier-dual.kicad_sym
printf '(sym_lib_table (version 7)\n  (lib (name "carrier-dual")(type "KiCad")(uri "${KIPRJMOD}/carrier-dual.kicad_sym")(options "")(descr "generated"))\n)\n' > $O/sym-lib-table
echo '{"meta":{"version":1}}' > $O/carrier-dual.kicad_pro
python3 gen_pcb.py place $O/carrier-dual-unrouted.kicad_pcb $O/carrier-dual.dsn
python3 dsn_power.py $O/carrier-dual.dsn
