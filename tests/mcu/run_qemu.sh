#!/usr/bin/env bash
# Run a device harness image in QEMU and pass on its result (quickstart §6, T109).
#   tests/mcu/run_qemu.sh <image.elf> [timeout seconds]
# The machine is chosen from the image name: rupx-mcu-stm32f405 / rupx-mcu-rp2040 -> netduinoplus2
# (Cortex-M4; v6-M code runs there too), rupx-mcu-virt -> riscv32 virt, rupx-mcu-esp32[s3] ->
# Espressif's qemu-system-xtensa. QEMU binaries come from PATH, or QEMU_DIR / ESP_QEMU_DIR.
# Exit status: 0 = ALL VECTORS PASS, 1 = a vector failed, 124 = timed out, 2 = usage.
set -uo pipefail
ELF="${1:?usage: run_qemu.sh <image.elf> [timeout]}"
LIMIT="${2:-300}"
q() { local d="$1" b="$2"; if [ -n "$d" ] && [ -x "$d/$b" ]; then echo "$d/$b"; else command -v "$b"; fi; }
case "$(basename "$ELF")" in
  rupx-mcu-stm32f405.elf)
    CMD=("$(q "${QEMU_DIR:-}" qemu-system-arm)" -M netduinoplus2 -semihosting-config enable=on,target=native -kernel "$ELF") ;;
  rupx-mcu-rp2040.elf)
    echo "rp2040 images run on the board (SWD + semihosting); in QEMU run the cortex-m0plus stm32f405 image"; exit 2 ;;
  rupx-mcu-virt.elf)
    CMD=("$(q "${QEMU_DIR:-}" qemu-system-riscv32)" -M virt -bios none -semihosting-config enable=on,target=native -kernel "$ELF") ;;
  rupx-mcu-esp32.elf|rupx-mcu-esp32s3.elf)
    chip="$(basename "$ELF" .elf)"; chip="${chip#rupx-mcu-}"
    # The sim machine ignores the ELF entry for these cores; the loader device sets it.
    CMD=("$(q "${ESP_QEMU_DIR:-}" qemu-system-xtensa)" -M sim -cpu "$chip" -semihosting -device "loader,file=$ELF,cpu-num=0") ;;
  *) echo "unknown image: $ELF"; exit 2 ;;
esac
"${CMD[@]}" -display none -monitor none -serial none &
PID=$!
# Poll rather than run a background timer: a stray `sleep` would hold the caller's pipe open.
for ((i = 0; i < LIMIT * 10; i++)); do kill -0 "$PID" 2>/dev/null || break; sleep 0.1; done
if kill -0 "$PID" 2>/dev/null; then kill "$PID"; wait "$PID" 2>/dev/null; echo "TIMEOUT after ${LIMIT}s"; exit 124; fi
wait "$PID"
