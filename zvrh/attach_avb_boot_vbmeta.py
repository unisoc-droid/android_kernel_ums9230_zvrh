#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Attach the stock boot AVB vbmeta blob + AVBf footer to a rebuilt boot.img.

The KI5m top-level vbmeta_a chain-descriptor for `boot` expects a validly
formatted AVB0 struct in the boot partition. A plain mkbootimg boot image has
no AVB footer, so libavb's load_and_verify_vbmeta() falls back to offset 0,
sees INVALID_VBMETA_HEADER, and returns ERROR_INVALID_METADATA (6) -- a fatal
error even when AVB verification errors are permitted on an unlocked device.

Copying the existing stock boot AVB vbmeta blob (signature metadata, not code)
into the same offset and restoring the stock AVBf footer yields:
  * valid AVB0 header and signature matching the chain public key;
  * unchanged vbmeta digest (so bootloader cmdline vbmeta digest still agrees);
  * ERROR_VERIFICATION (3) for the modified boot hash, which is permitted on
    an unlocked device (allow_verification_error).

Host-side only; never talks to a device.
"""

import argparse
import hashlib
import struct

FOOTER_FMT = "!4sIIQQQ28x"
FOOTER_SIZE = struct.calcsize(FOOTER_FMT)
MAGIC = b"AVBf"


def digest_salt(image: bytes, salt: bytes) -> str:
    return hashlib.sha256(salt + image).hexdigest()


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--stock-boot", required=True)
    ap.add_argument("--candidate", required=True)
    ap.add_argument("--output", required=True)
    args = ap.parse_args()

    stock = open(args.stock_boot, "rb").read()
    cand = bytearray(open(args.candidate, "rb").read())
    assert len(stock) == len(cand) == 67108864, (len(stock), len(cand))

    magic, major, minor, orig_size, voff, vsize = struct.unpack(
        FOOTER_FMT, stock[-FOOTER_SIZE:]
    )
    assert magic == MAGIC and major == 1 and minor == 0
    assert orig_size == voff and 0 < vsize <= 65536
    vbmeta = stock[voff : voff + vsize]
    assert vbmeta[:4] == b"AVB0"
    stock_vb_sha = hashlib.sha256(vbmeta).hexdigest()

    # Candidate must fit in the original image area with zero padding between
    # the mkbootimg payload and vbmeta_offset.
    payload_end = len(cand.rstrip(b"\x00"))
    assert payload_end <= orig_size, (payload_end, orig_size)
    assert not any(cand[payload_end:voff]), "non-zero data in AVB padding gap"

    cand[voff : voff + vsize] = vbmeta
    cand[-FOOTER_SIZE:] = struct.pack(
        FOOTER_FMT, MAGIC, major, minor, orig_size, voff, vsize
    )

    with open(args.output, "wb") as f:
        f.write(cand)

    out = bytes(cand)
    assert out[-FOOTER_SIZE:] == stock[-FOOTER_SIZE:]
    assert out[voff : voff + vsize] == vbmeta
    print("stock_boot_sha256:", hashlib.sha256(stock).hexdigest())
    print("candidate_boot_sha256:", hashlib.sha256(out).hexdigest())
    print("payload_end:", payload_end, "vbmeta_offset:", voff, "vbmeta_size:", vsize)
    print("avb_vbmeta_sha256:", stock_vb_sha, "(identical to stock)")
    print("avb_footer:", out[-FOOTER_SIZE:].hex())


if __name__ == "__main__":
    main()
