#!/usr/bin/env bash
# Build the bring-up initramfs for the Seewo XP11H (MT6771/MT8788).
#
# What it does on boot:
#   1. mounts proc/sys/devpts/debugfs/configfs and prints board markers;
#   2. brings up the USB RNDIS gadget (usb0 = 10.42.66.66/29) and telnetd
#      on ports 23 and 2323, so the board is reachable even if the display
#      or the rootfs fails (the T1100 flow; see docs/xp11h-port.md);
#   3. waits for the Linux rootfs on /dev/mmcblk0p37 (the 108 GiB userdata
#      partition) and switch_root()s into /sbin/init;
#   4. if no rootfs is found, stays alive in the initramfs shell.
#
# Needs an aarch64 static busybox, e.g. extracted from
#   https://ports.ubuntu.com/ubuntu-ports/pool/main/b/busybox/
#   busybox-static_1.37.0-7ubuntu1_arm64.deb
#
# Usage:
#   scripts/make_xp11h_initramfs.sh --busybox /tmp/bb/bin/busybox \
#       --out build/xp11h/initramfs.cpio.gz
set -euo pipefail

BUSYBOX=${BUSYBOX:-/tmp/xp11h-debs/bb/bin/busybox}
ROOTDEV=${ROOTDEV:-/dev/mmcblk0p37}
OUT=build/xp11h/initramfs.cpio.gz
NET=1

HERE=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
DHCPD=${DHCPD:-/home/steven/xp11h-tools/xp11h-udhcpd}

while [ $# -gt 0 ]; do
  case $1 in
    --busybox) BUSYBOX=$2; shift 2 ;;
    --rootdev) ROOTDEV=$2; shift 2 ;;
    --out) OUT=$2; shift 2 ;;
    --dhcpd) DHCPD=$2; shift 2 ;;
    --no-net) NET=0; shift ;;
    *) echo "unknown arg: $1" >&2; exit 2 ;;
  esac
done

[ -x "$BUSYBOX" ] || { echo "busybox not found/executable: $BUSYBOX" >&2; exit 1; }
file "$BUSYBOX" | grep -q 'ARM aarch64' || { echo "busybox is not aarch64" >&2; exit 1; }

T=$(mktemp -d /tmp/xp11h-initramfs.XXXXXX)
trap 'rm -rf "$T"' EXIT

mkdir -p "$T"/{bin,sbin,dev,proc,sys,tmp,etc,newroot,mnt}
cp "$BUSYBOX" "$T/bin/busybox"
chmod 755 "$T/bin/busybox"
# optional tiny DHCP server for the RNDIS interface (static aarch64)
if [ ! -x "$DHCPD" ] && [ -f "$HERE/xp11h-udhcpd.c" ] && command -v aarch64-linux-gnu-gcc >/dev/null; then
  aarch64-linux-gnu-gcc -O2 -static -o "$T/bin/xp11h-udhcpd" "$HERE/xp11h-udhcpd.c"
  DHCPD="$T/bin/xp11h-udhcpd"
fi
if [ -x "$DHCPD" ]; then
  cp "$DHCPD" "$T/bin/xp11h-udhcpd"
  chmod 755 "$T/bin/xp11h-udhcpd"
fi
# off-mode charging helper (boot_reason=1, see scripts/xp11h-charger.c)
if [ -f "$HERE/xp11h-charger.c" ] && command -v aarch64-linux-gnu-gcc >/dev/null; then
  aarch64-linux-gnu-gcc -O2 -static ${XP11H_CHARGER_CFLAGS:-} -o "$T/bin/xp11h-charger" "$HERE/xp11h-charger.c"
  chmod 755 "$T/bin/xp11h-charger"
fi
# stock XP11H charging UI sprites (PNG -> raw RGBA, blitted by xp11h-charger)
if [ -d "$HERE/charger-assets" ]; then
  mkdir -p "$T/usr/share/xp11h-charger"
  python3 "$HERE/make_charger_assets.py" "$HERE/charger-assets" "$T/usr/share/xp11h-charger"
fi
for a in sh ls cat echo mount umount sleep reboot poweroff dmesg free \
         grep head tail sed awk mkdir mknod date uname dd hexdump \
         ifconfig route telnetd ps kill ln chmod switch_root find \
         readlink basename dirname; do
  ln -sf busybox "$T/bin/$a"
done
# static console/null nodes for the very early init before devtmpfs
mknod -m 600 "$T/dev/console" c 5 1
mknod -m 666 "$T/dev/null" c 1 3
mknod -m 666 "$T/dev/tty" c 5 0
: > "$T/etc/mtab"

cat > "$T/init" <<EOF
#!/bin/busybox sh
/bin/busybox --install -s /bin
export PATH=/bin
export HOME=/
mount -t proc none /proc
mount -t sysfs none /sys
mount -t devtmpfs none /dev 2>/dev/null
mkdir -p /dev/pts /dev/shm /sys/kernel/config /sys/kernel/debug
mount -t devpts devpts /dev/pts 2>/dev/null
mount -t tmpfs none /dev/shm 2>/dev/null
mount -t debugfs none /sys/kernel/debug 2>/dev/null
mount -t tmpfs -o size=3g tmpfs /tmp 2>/dev/null
# Keep console/fbcon quiet (especially in charger mode, where the screen is
# driven by xp11h-charger); all diagnostics still go to dmesg/expdb/telnet.
exec >/dev/null 2>&1

echo ""
echo "=== XP11H-INITRAMFS-START ==="
echo "kernel: \$(uname -a)"
echo "cmdline: \$(cat /proc/cmdline)"
echo "mem: \$(grep MemTotal /proc/meminfo)"
echo "block:"; cat /proc/partitions
echo "mipi/dsi panel nodes: \$(ls /sys/class/drm 2>/dev/null | tr '\\n' ' ')"
echo "=== XP11H-INITRAMFS-OK ==="

# Save the kernel/initramfs log into the expdb partition (mmcblk0p4).  The
# stock Android kernel's pstore view does not reliably show our ramoops
# record after a reset, but a plain dd to expdb survives and can be read as
# root from Android:
#   dd if=/dev/block/by-name/expdb bs=4096 count=64 2>/dev/null | strings
dump_log() {
  _tag="\$1"
  mkdir -p /tmp
  dmesg > /tmp/dmesg.txt 2>/dev/null
  echo "" >> /tmp/dmesg.txt
  echo "=== XP11H-INITRAMFS LOG SNAPSHOT: \$_tag ===" >> /tmp/dmesg.txt
  echo "=== UDC: \$(ls /sys/class/udc 2>/dev/null | tr '\\n' ' ') ===" >> /tmp/dmesg.txt
  echo "=== USB0: \$(ifconfig usb0 2>/dev/null | head -3 | tr '\\n' ' ') ===" >> /tmp/dmesg.txt
  echo "=== ROOTDEV: \$ROOTDEV ===" >> /tmp/dmesg.txt
  dd if=/tmp/dmesg.txt of=/dev/mmcblk0p4 bs=4096 2>/dev/null
  sync
}

# Off-mode charging: the MT6771 boot chain boots the kernel with
# boot_reason=1 when a charger/USB cable is attached while the tablet is
# powered off.  Stock Android stays in its charging UI; without this check the
# initramfs would switch_root() into Ubuntu 17 s after every shutdown with a
# charger attached (looks like the tablet turns itself on).  Only do this when
# a valid Ubuntu rootfs is already installed so the Android->Ubuntu
# provisioning path is never skipped.  Keep networking off in charger mode
# (no RNDIS DHCP/gateway on the PC side); scripts/xp11h-charger draws the
# charging screen, wakes on a short press, exits 0 on a ~1.5 s power-key
# hold (falling through to normal RNDIS + switch_root into Ubuntu, like
# stock charger's sys.boot_from_charger_mode), and powers off 5 s after the
# charger is removed.
ROOTDEV="$ROOTDEV"
i=0
while [ ! -b "\$ROOTDEV" ] && [ \$i -lt 60 ]; do sleep 1; i=\$((i + 1)); done
case " \$(cat /proc/cmdline) " in
  *" boot_reason=1 "*)
    mkdir -p /mnt/charger
    if mount -t ext4 -o ro "\$ROOTDEV" /mnt/charger 2>/dev/null; then
      if [ -x /mnt/charger/sbin/init ] || [ -L /mnt/charger/sbin/init ]; then
        umount /mnt/charger
        echo "=== XP11H-CHARGER-MODE: boot_reason=1 (off-mode charging) ==="
        dump_log "charger-mode"
        # Like stock Android charger: a long press does not reboot the SoC
        # (raw reboot() hung on this DRM/fbdev setup); xp11h-charger exits 0
        # and we fall through to the normal RNDIS + switch_root path so
        # Ubuntu starts directly from this kernel.
        if [ -x /bin/xp11h-charger ]; then
          /bin/xp11h-charger
          _rc=\$?
          echo "=== XP11H-CHARGER-MODE: helper exited rc=\$_rc ==="
          if [ "\$_rc" = 0 ]; then
            dump_log "charger-boot-ubuntu"
          else
            while true; do sleep 3600; done
          fi
        else
          while true; do sleep 3600; done
        fi
      fi
      umount /mnt/charger
    fi
    ;;
esac

if [ "$NET" = 1 ]; then
  echo "=== XP11H-NET: RNDIS gadget ==="
  mount -t configfs none /sys/kernel/config 2>/dev/null
  mkdir -p /sys/kernel/config/usb_gadget/g1 2>/dev/null
  cd /sys/kernel/config/usb_gadget/g1 2>/dev/null && {
    G=\$(pwd)
    # Use Linux Foundation Multifunction Composite Gadget IDs (not MediaTek's
    # 0e8d:201c, which Windows binds to the Android ADB Interface driver), and
    # advertise Microsoft OS descriptors with RNDIS compat ID so Windows loads
    # the built-in RNDIS 6.0 driver (USB\MS_COMP_RNDIS&MS_SUBCOMP_5162001).
    echo 0x1d6b > idVendor
    echo 0x0105 > idProduct
    echo 0x0100 > bcdDevice
    echo 0x0200 > bcdUSB
    echo 0xEF > bDeviceClass
    echo 0x02 > bDeviceSubClass
    echo 0x01 > bDeviceProtocol
    mkdir -p strings/0x409
    echo Seewo > strings/0x409/manufacturer
    echo XP11H > strings/0x409/product
    echo XP11H-NET > strings/0x409/serialnumber
    mkdir -p configs/c.1/strings/0x409
    echo "RNDIS" > configs/c.1/strings/0x409/configuration
    echo 250 > configs/c.1/MaxPower
    mkdir -p functions/rndis.usb0
    mkdir -p functions/rndis.usb0/os_desc/interface.rndis
    echo RNDIS > functions/rndis.usb0/os_desc/interface.rndis/compatible_id
    echo 5162001 > functions/rndis.usb0/os_desc/interface.rndis/sub_compatible_id
    ln -s functions/rndis.usb0 configs/c.1/ 2>/dev/null
    mkdir -p os_desc 2>/dev/null
    echo 1 > os_desc/use
    echo 0xcd > os_desc/b_vendor_code
    echo MSFT100 > os_desc/qw_sign
    # Link the config into os_desc.  Use the absolute configfs path and the
    # explicit link name: BUSYBOX ln with a directory destination is not
    # guaranteed to create os_desc/c.1, and without this link Windows never
    # receives the RNDIS compatibility ID (it falls back to a driverless
    # "RNDIS" device with Problem 28).
    ln -s "\$G/configs/c.1" "\$G/os_desc/c.1" 2>/dev/null || \\
      ln -s configs/c.1 os_desc 2>/dev/null
    {
      echo "XP11H-GADGET: idVendor=\$(cat idVendor) idProduct=\$(cat idProduct)"
      echo "XP11H-GADGET: os_desc use=\$(cat os_desc/use 2>/dev/null) link=\$(ls os_desc 2>/dev/null | tr '\\n' ' ')"
      echo "XP11H-GADGET: compat=\$(cat functions/rndis.usb0/os_desc/interface.rndis/compatible_id 2>/dev/null) sub=\$(cat functions/rndis.usb0/os_desc/interface.rndis/sub_compatible_id 2>/dev/null)"
    } > /dev/kmsg 2>/dev/null
    # UDC name is the parent device name (e.g. 11201000.usb), not "mtu3";
    # wait for any UDC instead of a hard-coded one.
    i=0
    while [ -z "\$(ls /sys/class/udc 2>/dev/null)" ] && [ \$i -lt 30 ]; do sleep 1; i=\$((i + 1)); done
    UDC=\$(ls /sys/class/udc 2>/dev/null | head -1)
    echo "udc: \$UDC"
    [ -n "\$UDC" ] && echo \$UDC > UDC
  }
  ifconfig usb0 10.42.66.66 netmask 255.255.255.0 up 2>/dev/null || \\
    ifconfig usb0 10.42.66.66 up 2>/dev/null
  echo "usb0: \$(ifconfig usb0 2>/dev/null | head -3 | tr '\\n' ' ')"
  if [ -x /bin/xp11h-udhcpd ]; then
    /bin/xp11h-udhcpd usb0 >/dev/null 2>&1 &
    echo "xp11h-udhcpd: started on usb0 (10.42.66.100)"
  fi
  telnetd -l /bin/sh -p 23 2>/dev/null && echo "telnetd: port 23"
  telnetd -l /bin/sh -p 2323 2>/dev/null && echo "telnetd: port 2323"
fi
dump_log "after-net"

# First-boot provisioning: the Android rootfs staged the Ubuntu image as
# /xp11h-rootfs.img.gz inside userdata (mmcblk0p37) before flashing boot.
# Mount the old userdata read-only, copy the gzip into the tmpfs /tmp (RAM),
# unmount it, then overwrite mmcblk0p37 with the decompressed 8 GiB image.
# Using /data keeps the file visible even if Android cleans /cache on boot.
ROOTDEV="$ROOTDEV"
i=0
while [ ! -b "\$ROOTDEV" ] && [ \$i -lt 60 ]; do sleep 1; i=\$((i + 1)); done
mkdir -p /mnt/oldroot
if mount -t ext4 -o ro "\$ROOTDEV" /mnt/oldroot 2>/dev/null; then
  if [ -f /mnt/oldroot/xp11h-rootfs.img.gz ]; then
    echo "=== XP11H-INITRAMFS: copying /xp11h-rootfs.img.gz to RAM ==="
    cp /mnt/oldroot/xp11h-rootfs.img.gz /tmp/xp11h-rootfs.img.gz
    umount /mnt/oldroot
    sync
    echo "=== XP11H-INITRAMFS: writing rootfs image -> \$ROOTDEV ==="
    gzip -dc /tmp/xp11h-rootfs.img.gz | dd of="\$ROOTDEV" bs=1M 2>/dev/null
    sync
    rm -f /tmp/xp11h-rootfs.img.gz
    echo "=== XP11H-INITRAMFS: rootfs image written ==="
    dump_log "after-rootfs-write"
  else
    umount /mnt/oldroot
  fi
fi

# Wait for the Linux rootfs partition (userdata, mmcblk0p37; devtmpfs node,
# not the Android /dev/block/by-name symlink which does not exist here).
if [ -b "\$ROOTDEV" ]; then
  mkdir -p /newroot
  if mount -t ext4 -o rw "\$ROOTDEV" /newroot 2>/dev/null; then
    if [ -x /newroot/sbin/init ] || [ -L /newroot/sbin/init ]; then
      echo "=== XP11H-INITRAMFS: switching root to \$ROOTDEV ==="
      dump_log "before-switch-root"
      mount --move /proc /newroot/proc 2>/dev/null
      mount --move /sys /newroot/sys 2>/dev/null
      mount --move /dev /newroot/dev 2>/dev/null
      exec switch_root /newroot /sbin/init
    fi
    echo "XP11H-INITRAMFS: \$ROOTDEV has no /sbin/init, staying here"
    umount /newroot
  else
    echo "XP11H-INITRAMFS: cannot mount \$ROOTDEV as ext4"
  fi
fi

echo "=== XP11H-INITRAMFS: NO ROOTFS on \$ROOTDEV - shell stays on telnet 10.42.66.66 (23/2323) ==="
dump_log "failed-no-rootfs"
sync
while true; do sleep 3600; done
EOF
chmod +x "$T/init"

mkdir -p "$(dirname "$OUT")"
( cd "$T" && find . -print0 | cpio --null -o -H newc --quiet ) | gzip -9 > "$OUT"
echo "wrote $OUT: $(stat -c%s "$OUT") bytes (rootdev=$ROOTDEV, net=$NET)"
