#!/usr/bin/env bash
# run-qemu.sh - boot the acceptance service image directly
# under qemu-system-x86_64 (image-level acceptance; the x86
# framework VMM is not part of this leg - see the CHECK).
set -u
OUT="${OUT:-$HOME/workspace/envs/linux-svc/out-r158}"
LOG="${1:-$OUT/qemu-boot.log}"
DISK="$OUT/data-disk.img"
# The data disk is acceptance scratch: a fresh filesystem
# every run, so image/layer state from an earlier run can
# never collide with this run's import.
dd if=/dev/zero of="$DISK" bs=1M count=2048 2>/dev/null
mkfs.ext4 -q -F "$DISK"
timeout "${QEMU_TIMEOUT:-1200}" qemu-system-x86_64 \
    -m "${QEMU_MEM:-1536}" -smp 2 \
    -cpu "${QEMU_CPU:-max}" \
    -kernel "$OUT/bzImage-x86_64" \
    -initrd "$OUT/initrd-x86_64.cpio.gz" \
    -append "console=ttyS0" \
    -drive file="$DISK",format=raw,if=none,id=nv0 \
    -device nvme,drive=nv0,serial=nvme0 \
    -nographic -no-reboot 2>&1 | tee "$LOG"
echo "qemu exited; log at $LOG"
for pat in "AESMD: socket present" "AESMD: process alive" \
           "DOCKERD: answers" "CONTAINER: PASS" \
           "CONTAINER-EXITCODE: PASS" \
           "GRAMINE-DIRECT-CONTAINER: PASS" \
           "GRAMINE-SGX-CONTAINER: HARDWARE-ABSENT" \
           "SGX-DRIVER: in-kernel" "ACCEPT: DONE"; do
    if grep -q "$pat" "$LOG"; then echo "ok: $pat";
    else echo "MISSING: $pat"; fi
done
