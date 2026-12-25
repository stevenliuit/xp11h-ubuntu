#!/usr/bin/env bash
# Build the minimal Ubuntu 26.10 arm64 rootfs image for the Seewo XP11H.
#
# Produces an ext4 image (label xp11h-root) intended for the 108 GiB userdata
# partition (/dev/mmcblk0p37). On first boot xp11h-grow-root.service runs
# resize2fs to fill the partition.
#
# Included packages: systemd + udev + dbus, openssh-server (root password
# 12345, PermitRootLogin yes), systemd-networkd with usb0 = 10.42.66.66/29,
# iproute2, kmod, e2fsprogs, sudo, libdrm-tests (modetest), evtest,
# libinput-tools, and a few basic utilities.
#
# Requirements (Ubuntu 24.04 host, run as root):
#   apt-get install -y qemu-user-static binfmt-support e2fsprogs
#   (binfmt_misc must be registered for qemu-aarch64, or the chroot runs
#    arm64 binaries through the qemu interpreter; see docs/xp11h-port.md)
#
# Usage:
#   sudo scripts/build_xp11h_rootfs.sh [--out DIR]
set -euo pipefail

BASE=/home/steven/xp11h-rootfs-2610
OUT=$BASE/out
while [ $# -gt 0 ]; do
  case $1 in
    --out) OUT=$2; shift 2 ;;
    --base) BASE=$2; shift 2 ;;
    *) echo "unknown arg: $1" >&2; exit 2 ;;
  esac
done
[ "$(id -u)" = 0 ] || { echo "must run as root (chroot + mkfs)" >&2; exit 1; }
mkdir -p "$BASE" "$OUT"
cd "$BASE"

TARBALL=ubuntu-base-26.10-base-arm64.tar.gz
URL=https://cdimage.ubuntu.com/ubuntu-base/releases/26.10/release/$TARBALL
[ -f "$TARBALL" ] || curl -sS --max-time 300 -O "$URL"

R=$BASE/rootfs
rm -rf "$R" && mkdir -p "$R"
tar -xpf "$TARBALL" -C "$R"
cp /usr/bin/qemu-aarch64-static "$R/usr/bin/"
cp /etc/resolv.conf "$R/etc/resolv.conf"
cleanup() {
  for m in dev/pts proc sys dev; do
    mountpoint -q "$R/$m" && umount "$R/$m" || true
  done
}
trap cleanup EXIT
mount --bind /dev "$R/dev"
mount -t proc proc "$R/proc"
mount -t sysfs sys "$R/sys"
mount -t devpts devpts "$R/dev/pts"

if grep -q 'archive.ubuntu.com/ubuntu' "$R/etc/apt/sources.list.d/ubuntu.sources"; then
  sed -i 's#http://archive.ubuntu.com/ubuntu/#http://ports.ubuntu.com/ubuntu-ports/#g; s#http://security.ubuntu.com/ubuntu/#http://ports.ubuntu.com/ubuntu-ports/#g' \
    "$R/etc/apt/sources.list.d/ubuntu.sources"
fi
cat > "$R/usr/sbin/policy-rc.d" <<'EOF'
#!/bin/sh
exit 101
EOF
chmod +x "$R/usr/sbin/policy-rc.d"

chroot "$R" /usr/bin/env -i DEBIAN_FRONTEND=noninteractive PATH=/usr/sbin:/usr/bin:/sbin:/bin HOME=/root \
  bash -c 'apt-get update -qq && apt-get install -y --no-install-recommends \
    systemd systemd-sysv udev dbus openssh-server iproute2 iputils-ping \
    ca-certificates sudo kmod libdrm-tests evtest libinput-tools e2fsprogs \
    less nano file procps psmisc passwd'
rm -f "$R/usr/sbin/policy-rc.d"

echo xp11h > "$R/etc/hostname"
cat > "$R/etc/hosts" <<'EOF'
127.0.0.1	localhost xp11h
::1		localhost ip6-localhost ip6-loopback
EOF
echo 'root:12345' | chroot "$R" /usr/bin/env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin chpasswd
mkdir -p "$R/etc/ssh/sshd_config.d"
cat > "$R/etc/ssh/sshd_config.d/10-xp11h.conf" <<'EOF'
PermitRootLogin yes
PasswordAuthentication yes
PubkeyAuthentication yes
EOF
mkdir -p "$R/etc/systemd/network"
cat > "$R/etc/systemd/network/10-usb0.network" <<'EOF'
[Match]
Name=usb0

[Network]
Address=10.42.66.66/24
DHCPServer=yes
LinkLocalAddressing=no

[DHCPServer]
PoolOffset=100
PoolSize=100
DefaultLeaseTimeSec=3600
EOF
cat > "$R/etc/fstab" <<'EOF'
/dev/mmcblk0p37	/	ext4	defaults,noatime	0	1
proc		/proc	proc	defaults	0	0
sysfs		/sys	sysfs	defaults	0	0
EOF
cat > "$R/etc/systemd/system/xp11h-grow-root.service" <<'EOF'
[Unit]
Description=Grow root filesystem to fill userdata partition
After=local-fs.target
Before=basic.target
ConditionPathExists=!/var/lib/xp11h-grow-root.done

[Service]
Type=oneshot
ExecStart=/sbin/resize2fs /dev/mmcblk0p37
ExecStartPost=/bin/touch /var/lib/xp11h-grow-root.done

[Install]
WantedBy=multi-user.target
EOF
chroot "$R" /usr/bin/env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin \
  systemctl enable ssh.service systemd-networkd.service xp11h-grow-root.service || true
chroot "$R" /usr/bin/env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin \
  bash -c 'rm -rf /var/lib/apt/lists/* /var/cache/apt/archives/*.deb /tmp/* /var/tmp/*; truncate -s0 /etc/machine-id; ssh-keygen -A' >/dev/null
rm -f "$R/usr/bin/qemu-aarch64-static"
cleanup
trap - EXIT

IMG=$OUT/ubuntu-26.10-xp11h-arm64.img
rm -f "$IMG" "$IMG.gz"
truncate -s 8G "$IMG"
mkfs.ext4 -q -F -L xp11h-root -m 0 -d "$R" "$IMG"
e2fsck -fy "$IMG" >/dev/null 2>&1 || true
gzip -1 -c "$IMG" > "$IMG.gz"
sha256sum "$IMG" "$IMG.gz" > "$OUT/SHA256SUMS"
ls -lh "$IMG" "$IMG.gz"
