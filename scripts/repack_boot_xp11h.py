#!/usr/bin/env python3
"""Repack the boot partition image for the Seewo XP11H (MT6771/MT8788).

The stock XP11H boot image differs from the T1100/Aurora one:

  * header version 1 (not 2), page size 2048, single `boot` partition;
  * no separate DTB section: `dtb_size`/`dtb_addr` at 0x670/0x674 are 0;
  * the kernel blob is `gzip(Image)` followed immediately by the raw FDT
    (DTS blob) -- the stock image has gzip stream + 109087-byte FDT in one
    `kernel_size` blob, with no MTK 64-byte container header;
  * the stock ramdisk is a raw newc cpio archive; a gzip-compressed cpio
    initramfs is accepted as well (the kernel has CONFIG_RD_GZIP).

Everything else in the header (load addresses, tags_addr, os_version, id)
is copied from a reference stock boot image and only sizes/cmdline are
patched, so LK sees exactly the layout it expects.

Usage:
  scripts/repack_boot_xp11h.py --ref stock-boot.img --image Image.gz \
      --dtb mt6771-seewo-xp11h.dtb --ramdisk initramfs.cpio.gz \
      --cmdline "bootopt=64S3,32N2,64N2 console=tty0 root=/dev/mmcblk0p37 rootwait rw" \
      --out boot_xp11h.img

  scripts/repack_boot_xp11h.py --inspect boot_xp11h.img
"""
import argparse
import gzip
import struct
import sys
import zlib

BOOT_MAGIC = b"ANDROID!"
HEADER_SIZE = 0x670          # as stored by the stock v1 image at 0x66c
PAGE_DEFAULT = 2048
DTB_MAGIC = b"\xd0\x0d\xfe\xed"


def align(x, p):
    return (x + p - 1) // p * p


def read_ref(path):
    d = open(path, "rb").read()
    if d[:8] != BOOT_MAGIC:
        sys.exit(f"{path}: not an Android boot image (missing ANDROID!)")
    (ks, ka, rs, ra, ss, sa, ta, ps, hv, osv) = struct.unpack_from("<10I", d, 8)
    if hv != 1:
        sys.exit(f"{path}: header version {hv}, expected 1 (XP11H stock layout)")
    if ps == 0 or ps > 65536:
        sys.exit(f"{path}: unexpected page size {ps}")
    cmdline = d[0x40:0x240].split(b"\0")[0]
    ext = d[0x260:0x280].split(b"\0")[0]
    return dict(
        raw=d, page=ps, ksize=ks, kaddr=ka, rsize=rs, raddr=ra,
        ssize=ss, saddr=sa, tags=ta, hv=hv, osv=osv,
        cmdline=cmdline, ext=ext,
    )


def inspect(path):
    d = open(path, "rb").read()
    if d[:8] != BOOT_MAGIC:
        sys.exit(f"{path}: not an Android boot image")
    (ks, ka, rs, ra, ss, sa, ta, ps, hv, osv) = struct.unpack_from("<10I", d, 8)
    cmdline = d[0x40:0x240].split(b"\0")[0].decode(errors="replace")
    print(f"{path}: {len(d)} bytes, header v{hv}, page {ps}")
    print(f"  kernel  size={ks} addr={ka:#x}")
    print(f"  ramdisk size={rs} addr={ra:#x}")
    print(f"  second  size={ss} addr={sa:#x} tags_addr={ta:#x}")
    print(f"  cmdline: {cmdline}")
    off = ps
    k = d[off:off + ks]
    z = zlib.decompressobj(16 + zlib.MAX_WBITS)
    try:
        img = z.decompress(k)
    except zlib.error as e:
        sys.exit(f"  kernel blob is not a valid gzip stream: {e}")
    tail = z.unused_data
    print(f"  kernel gzip -> Image {len(img)} bytes (eof={z.eof}), "
          f"appended DTB {len(tail)} bytes, magic={tail[:4].hex()}")
    if tail[:4] != DTB_MAGIC:
        sys.exit("  appended DTB: missing FDT magic")
    fdt_size = struct.unpack(">I", tail[4:8])[0]
    if fdt_size != len(tail):
        print(f"  WARNING: FDT totalsize {fdt_size} != appended length {len(tail)}")
    off += align(ks, ps)
    r = d[off:off + rs]
    print(f"  ramdisk at {off:#x}: first bytes {r[:4].hex()} "
          f"({'gzip' if r[:2] == b'\x1f\x8b' else 'cpio/other'})")
    return len(img), len(tail), len(r)


def build(ref, kernel_gz, dtb, ramdisk, cmdline, kernel_addr, out_size):
    if dtb[:4] != DTB_MAGIC:
        sys.exit("dtb: not a flattened device tree (bad FDT magic)")
    if kernel_gz[:2] != b"\x1f\x8b":
        sys.exit("kernel: expected gzip-compressed Image (Image.gz)")
    page = ref["page"]

    # Stock layout: gzip Image stream followed immediately by the raw FDT.
    kernel_blob = kernel_gz + dtb
    hdr = bytearray(ref["raw"][:0x67C])
    struct.pack_into("<I", hdr, 0x08, len(kernel_blob))          # kernel_size
    if kernel_addr:
        struct.pack_into("<I", hdr, 0x0c, kernel_addr)            # kernel_addr
    struct.pack_into("<I", hdr, 0x10, len(ramdisk))               # ramdisk_size
    struct.pack_into("<I", hdr, 0x18, 0)                          # second_size
    hdr[0x40:0x240] = cmdline.ljust(512, b"\0")[:512]
    struct.pack_into("<I", hdr, 0x670, 0)                         # dtb_size: in kernel blob
    struct.pack_into("<I", hdr, 0x674, 0)                         # dtb_addr: unused

    out = bytearray(hdr.ljust(page, b"\0"))
    for blob in (kernel_blob, ramdisk):
        out += blob
        out += b"\0" * (align(len(blob), page) - len(blob))
    if out_size:
        if len(out) > out_size:
            sys.exit(f"image {len(out)} > partition/image size {out_size}")
        out += b"\0" * (out_size - len(out))
    return bytes(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--inspect", help="only parse and print a boot image")
    ap.add_argument("--ref", help="stock XP11H boot image (header template)")
    ap.add_argument("--image", help="Image or Image.gz")
    ap.add_argument("--dtb", help="bare board FDT")
    ap.add_argument("--ramdisk", help="initramfs.cpio.gz or cpio")
    ap.add_argument("--cmdline", help="kernel cmdline (default: reference)")
    ap.add_argument("--kernel-addr", type=lambda x: int(x, 0),
                    help="override kernel load address (mainline: 0x40200000)")
    ap.add_argument("--size", type=lambda x: int(x, 0), default=0,
                    help="pad image to this size (e.g. 0x2000000 for 32 MiB); 0 = exact")
    ap.add_argument("--out", help="output boot image")
    a = ap.parse_args()

    if a.inspect:
        inspect(a.inspect)
        return
    for req in ("ref", "image", "dtb", "ramdisk", "out"):
        if not getattr(a, req):
            ap.error(f"--{req} is required")

    ref = read_ref(a.ref)
    image = open(a.image, "rb").read()
    if image[:2] == b"\x1f\x8b":
        kernel_gz = image
    elif image[56:60] == b"ARM\x64":
        kernel_gz = gzip.compress(image, compresslevel=9, mtime=0)
    else:
        sys.exit("--image: neither Image.gz nor raw arm64 Image")
    dtb = open(a.dtb, "rb").read()
    ramdisk = open(a.ramdisk, "rb").read()
    cmdline = a.cmdline.encode() if a.cmdline else ref["cmdline"]

    img = build(ref, kernel_gz, dtb, ramdisk, cmdline, a.kernel_addr, a.size)
    open(a.out, "wb").write(img)
    print(f"wrote {a.out}: {len(img)} bytes "
          f"(kernel blob {len(kernel_gz) + len(dtb)} = gz {len(kernel_gz)} + dtb {len(dtb)}, "
          f"ramdisk {len(ramdisk)})")
    print(f"cmdline: {cmdline.decode(errors='replace')}")
    if a.kernel_addr:
        print(f"kernel load addr: {a.kernel_addr:#x}")
    inspect(a.out)


if __name__ == "__main__":
    main()
