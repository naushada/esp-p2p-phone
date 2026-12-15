#!/usr/bin/env bash
# ---------------------------------------------------------------------------
# File:        scripts/flash-esp32.sh
# Created:     2026-12-14
# Description: Flashes a plain or a secure (flash-encrypted) firmware onto a board that is
#              in any state: blank/plain, or with flash encryption already active. It reads the
#              board's eFuses, picks the matching procedure, and refuses to burn a fuse unless
#              you pass --allow-efuse-burn. Runs esptool/espefuse on the host (no compiler): the
#              `esptool`/`espefuse` commands if installed (Homebrew), else `python3 -m`.
#              Use --dry-run first: it prints what it would run and changes nothing.
#
#   scripts/flash-esp32.sh <port> <plain|secure> [--allow-efuse-burn] [--disable-encryption]
#                          [--dry-run] [--assume plain|encrypted|release]
#
#   board          image    what happens
#   -------------  -------  -------------------------------------------------------------------
#   plain          plain    ordinary write
#   plain          secure   ordinary write; the first boot encrypts the flash and burns fuses
#                           (needs --allow-efuse-burn)
#   encrypted      secure   bootloader, partition table and app written with --encrypt
#   encrypted      plain    same encrypted write, nothing burned (the unit logs a mix-up warning);
#                           with --disable-encryption the encryption fuse is burned off first
#                           (development mode, limited times) and the plain image is written normally
#   release mode   either   refused: the ROM download mode can no longer encrypt for us
#
# --assume skips reading the board (for a dry run with no board attached).
# Not yet verified on hardware: see docs/SECURITY.md.
# ---------------------------------------------------------------------------
set -euo pipefail
cd "$(dirname "$0")/.."
usage() { sed -n '/^#   scripts/,/^# --assume/p' "$0" | sed 's/^# \{0,1\}//'; exit 1; }

[[ $# -ge 2 ]] || usage
PORT=$1; FLAVOR=$2; shift 2
[[ $FLAVOR == plain || $FLAVOR == secure ]] || usage
BURN=0; DISABLE=0; DRY=0; ASSUME=""
while [[ $# -gt 0 ]]; do
  case $1 in
    --allow-efuse-burn) BURN=1 ;;
    --disable-encryption) DISABLE=1 ;;
    --dry-run) DRY=1 ;;
    --assume) shift; ASSUME=${1:-}; [[ $ASSUME == plain || $ASSUME == encrypted || $ASSUME == release ]] || usage ;;
    *) usage ;;
  esac
  shift
done

DIR=${P2P_DIST:-dist}/esp32
SECURE_HINT=""
if [[ $FLAVOR == secure ]]; then DIR=${DIR}-secure; SECURE_HINT=" --secure"; fi
[[ -f $DIR/flash_args ]] || { echo "no $DIR/flash_args: run scripts/build-esp32.sh$SECURE_HINT and scripts/extract-esp32.sh$SECURE_HINT first"; exit 1; }

run() { echo "+ $*"; if (( DRY == 0 )); then "$@"; fi; }
# Use the esptool/espefuse commands when installed (Homebrew, pipx), else the pip modules.
if command -v esptool >/dev/null 2>&1; then ESPTOOL_CMD=(esptool); else ESPTOOL_CMD=(python3 -m esptool); fi
if command -v espefuse >/dev/null 2>&1; then ESPEFUSE_CMD=(espefuse); else ESPEFUSE_CMD=(python3 -m espefuse); fi
ESPTOOL=("${ESPTOOL_CMD[@]}" --chip esp32 -p "$PORT" -b 460800)

# --- what state is the board in? -------------------------------------------------------------
STATE=$ASSUME
if [[ -z $STATE ]]; then
  SUMMARY=$("${ESPEFUSE_CMD[@]}" --chip esp32 -p "$PORT" summary 2>&1) || { echo "could not read the eFuses:"; echo "$SUMMARY" | tail -5; exit 1; }
  CNT=$(sed -En 's/^(FLASH_CRYPT_CNT|SPI_BOOT_CRYPT_CNT)[^=]*= *([0-9]*).*/\2/p' <<<"$SUMMARY" | head -1)
  [[ -n $CNT ]] || { echo "could not find the flash encryption counter in the eFuse summary"; exit 1; }
  # a 7-bit field: flash encryption is active when an odd number of its bits is set
  ONES=$(python3 -c "print(bin($CNT).count('1'))")
  if (( ONES % 2 == 1 )); then
    DLENC=$(sed -n 's/^DISABLE_DL_ENCRYPT[^=]*= *\([A-Za-z0-9]*\).*/\1/p' <<<"$SUMMARY" | head -1)
    if [[ $DLENC == 1 || $DLENC == True ]]; then STATE=release; else STATE=encrypted; fi
  else
    STATE=plain
  fi
fi
echo "board: $STATE   image: $FLAVOR   files: $DIR"

# --- the files, from flash_args --------------------------------------------------------------
ENC=(); CLEAR=(); ALL=()
while read -r off file; do
  [[ $off == 0x* ]] || continue
  ALL+=("$off" "$file")
  case $file in
    bootloader/bootloader.bin|partition_table/partition-table.bin|esp_p2p_phone.bin) ENC+=("$off" "$file") ;;
    *) CLEAR+=("$off" "$file") ;;   # data partitions are not encrypted
  esac
done < "$DIR/flash_args"
read -r -a FLAGS <<<"$(grep -v '^0x' "$DIR/flash_args" | tr '\n' ' ')"

plain_write() { (cd "$DIR" && run "${ESPTOOL[@]}" write_flash "${FLAGS[@]}" "${ALL[@]}"); }
enc_write() {
  (cd "$DIR" && run "${ESPTOOL[@]}" write_flash --encrypt "${FLAGS[@]}" "${ENC[@]}" \
    && { (( ${#CLEAR[@]} == 0 )) || run "${ESPTOOL[@]}" write_flash "${FLAGS[@]}" "${CLEAR[@]}"; })
}
need_burn() {
  if (( BURN == 0 )); then
    echo "this burns an eFuse and cannot be undone; run again with --allow-efuse-burn if that is what you want"
    exit 2
  fi
}

case "$STATE/$FLAVOR" in
  plain/plain)
    plain_write ;;
  plain/secure)
    echo "note: the first boot of a secure image encrypts the flash and burns the encryption fuse (development mode)"
    need_burn
    plain_write ;;
  encrypted/secure)
    enc_write ;;
  encrypted/plain)
    if (( DISABLE )); then
      echo "burning the encryption counter to switch flash encryption off (development mode allows this only a few times)"
      need_burn
      run "${ESPEFUSE_CMD[@]}" --chip esp32 -p "$PORT" burn_efuse FLASH_CRYPT_CNT
      plain_write
    else
      echo "the chip has flash encryption active, so the plain image is written encrypted (no fuse burned);"
      echo "it will run and log 'plain build running on a chip with flash encryption active'."
      echo "use --disable-encryption to switch encryption off instead."
      enc_write
    fi ;;
  release/*)
    echo "this board is in release mode: UART download can no longer encrypt for us, so neither flavor can be written this way."
    echo "A release-mode unit takes only images encrypted with its own key, or an OTA update."
    exit 3 ;;
esac
echo "done. Watch the boot log: python3 -m serial.tools.miniterm $PORT 115200"
