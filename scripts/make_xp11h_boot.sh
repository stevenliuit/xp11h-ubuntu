#!/usr/bin/env bash
# Assemble a flashable boot partition image for the Seewo XP11H (MT6771).
#
# XP11H partitions are single-slot (no A/B): `boot` = mmcblk0p29, 32 MiB.
# Stock layout is ANDROID! header v1 with gzip(Image) + raw FDT appended in
# the kernel blob; see scripts/repack_boot_xp11h.py.
#
# Nothing is flashed here. Usage:
#   scripts/make_xp11h_boot.sh \
#       --ref build/xp11h/stock-boot.img \
#       --image ~/seewo/out-t1100/arch/arm64/boot/Image \
#       --dtb ~/seewo/out-t1100/arch/arm64/boot/dts/mediatek/mt6771-seewo-xp11h.dtb \
#       --initramfs build/xp11h/initramfs.cpio.gz \
#       --out build/xp11h/boot_xp11h_test.img
set -euo pipefail

HERE=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd "$HERE/.." && pwd)

REF=${REF:-$ROOT/build/xp11h/stock-boot.img}
IMAGE=${IMAGE:-$HOME/seewo/out-t1100/arch/arm64/boot/Image}
DTB=${DTB:-$HOME/seewo/out-t1100/arch/arm64/boot/dts/mediatek/mt6771-seewo-xp11h.dtb}
INITRAMFS=${INITRAMFS:-$ROOT/build/xp11h/initramfs.cpio.gz}
OUT=${OUT:-$ROOT/build/xp11h/boot_xp11h_test.img}
# cmdline: bootopt= is kept for LK; root is the 108 GiB userdata partition
# (mmcblk0p37) where the Linux rootfs image is written. panic=10 + ramoops
# match the DTS/chosen so failures leave a persistent pstore log.  No
# console=tty0: kernel messages on fbcon made the panel visibly flicker;
# logs still go to the journal and the expdb dump service.
# maxcpus is placed last so it overrides any earlier value on the LK command
# line (Linux parses boot parameters left to right).  maxcpus=1 is required:
# with maxcpus=8 the board hangs in PSCI secondary CPU bring-up before the
# USB gadget/initramfs comes up.  Instead, CPU0 frequency is scaled through
# mtk-cpufreq (CPU OPP tables + vproc/vsram supplies in the XP11H DTS).
CMDLINE=${CMDLINE:-"bootopt=64S3,32N2,64N2 panic=10 loglevel=7 root=/dev/mmcblk0p37 rootwait rw pstore.backend=ramoops ramoops.mem_address=0x54410000 ramoops.mem_size=0xe0000 ramoops.record_size=0x10000 ramoops.console_size=0x40000 ramoops.pmsg_size=0x10000 maxcpus=1"}
# Mainline arm64 Image has text_offset=0 and must be loaded 2 MiB aligned;
# the stock MTK header loads at 0x40080000, which is not aligned.
KERNEL_ADDR=${KERNEL_ADDR:-0x40200000}
SIZE=${SIZE:-0x2000000}   # 32 MiB boot partition

while [ $# -gt 0 ]; do
  case $1 in
    --ref) REF=$2; shift 2 ;;
    --image) IMAGE=$2; shift 2 ;;
    --dtb) DTB=$2; shift 2 ;;
    --initramfs) INITRAMFS=$2; shift 2 ;;
    --out) OUT=$2; shift 2 ;;
    --cmdline) CMDLINE=$2; shift 2 ;;
    --kernel-addr) KERNEL_ADDR=$2; shift 2 ;;
    --size) SIZE=$2; shift 2 ;;
    *) echo "unknown arg: $1" >&2; exit 2 ;;
  esac
done

for f in "$REF" "$IMAGE" "$DTB" "$INITRAMFS"; do
  [ -f "$f" ] || { echo "missing: $f" >&2; exit 1; }
done
mkdir -p "$(dirname "$OUT")"

python3 "$HERE/repack_boot_xp11h.py" \
  --ref "$REF" --image "$IMAGE" --dtb "$DTB" --ramdisk "$INITRAMFS" \
  --cmdline "$CMDLINE" --kernel-addr "$KERNEL_ADDR" --size "$SIZE" --out "$OUT"

sha256sum "$OUT" | tee "$OUT.sha256"
echo "boot partition (mmcblk0p29) = 32 MiB; image = $(stat -c%s "$OUT") bytes"
