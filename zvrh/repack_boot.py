#!/usr/bin/env python3
"""Host-only boot.img v4 repack (no mkbootimg dependency) for ZVRH KI5m.

Takes the exact stock 64 MiB boot.img as header/ramdisk template and replaces
the arm64 Image while preserving the v4 header, ramdisk payload, 64 MiB size
and AVB0 gap. AVB0/AVBf attachment is done afterward by
zvrh/attach_avb_boot_vbmeta.py.
"""
import argparse
import hashlib
import struct

STOCK_SIZE = 64 * 1024 * 1024
PAGE = 4096
HEADER_SIZE = 1584

def align(n: int, a: int = PAGE) -> int:
    return (n + a - 1) // a * a

def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--stock-boot", required=True)
    ap.add_argument("--kernel", required=True)
    ap.add_argument("--output", required=True)
    args = ap.parse_args()

    stock = open(args.stock_boot, "rb").read()
    kernel = open(args.kernel, "rb").read()
    assert len(stock) == STOCK_SIZE, len(stock)
    assert stock[:8] == b"ANDROID!"
    ksz, rsz, osv, hsz = struct.unpack_from("<4I", stock, 8)
    hv = struct.unpack_from("<I", stock, 40)[0]
    assert hsz == HEADER_SIZE and hv == 4, (hsz, hv)
    assert struct.unpack_from("<4I", stock, 24) == (0, 0, 0, 0)
    r_off = PAGE + align(ksz)
    ramdisk = stock[r_off : r_off + rsz]
    assert hashlib.sha256(ramdisk).hexdigest() == \
        "5abddbd615d5a40c2a17b82b847c32d9007476e7680fe76915a67f62c94ccbbd"

    f_magic, f_major, f_minor, f_orig, voff, f_vsize = struct.unpack_from(
        "!4sIIQQQ", stock, STOCK_SIZE - 64
    )
    assert f_magic == b"AVBf" and f_major == 1 and f_minor == 0

    out = bytearray(STOCK_SIZE)
    hdr = bytearray(stock[:HEADER_SIZE])
    struct.pack_into("<I", hdr, 8, len(kernel))
    struct.pack_into("<I", hdr, 12, len(ramdisk))
    # Keep stock header v4 signature_size=4096; the zeroed signature area is
    # part of the stock/#9 layout and is covered by the boot AVB hash.
    out[:HEADER_SIZE] = hdr

    out[PAGE : PAGE + len(kernel)] = kernel
    new_r_off = PAGE + align(len(kernel))
    out[new_r_off : new_r_off + len(ramdisk)] = ramdisk
    payload_end = new_r_off + align(len(ramdisk))

    assert f_orig == voff == 0x26c9000
    assert payload_end <= voff, (payload_end, voff)
    assert not any(out[payload_end:voff])

    open(args.output, "wb").write(out)
    print("stock_boot_sha256:", hashlib.sha256(stock).hexdigest())
    print("kernel_size:", len(kernel), "kernel_sha256:", hashlib.sha256(kernel).hexdigest())
    print("ramdisk_off:", new_r_off, "ramdisk_size:", len(ramdisk))
    print("payload_end:", payload_end, "vbmeta_offset:", voff)
    print("candidate_sha256:", hashlib.sha256(out).hexdigest())

if __name__ == "__main__":
    main()
