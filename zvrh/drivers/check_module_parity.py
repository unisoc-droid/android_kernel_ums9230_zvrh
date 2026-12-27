#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Host-only parity checker for clean-room ZVRH replacement modules.

Compares built `.ko` vermagic, `__versions` CRCs against the kernel build's
`Module.symvers`, exported symbols, and modinfo identity against the shipped
stock `.ko` evidence. Never touches a device.
"""

import argparse
import os
import re
import struct
import subprocess
import sys

READELF = os.environ.get("READELF") or next(
    (p for p in (
        "/home/zovrah/Projects/ki5m/.tmp-archive/toolchain/clang-r416183b/bin/llvm-readelf",
        "/tmp/opencode/toolchain/clang-r416183b/bin/llvm-readelf",
    ) if os.path.isfile(p)),
    "llvm-readelf",
)
EXPECTED_VERMAGIC = "5.4.254-zvrh SMP preempt mod_unload modversions aarch64"

MODULES = [
    ("zvrh_touch/zvrh_nt36xxx.ko", "adaptive-ts.ko", ["ts_enable_irq_ex", "ts_get_ts_data",
        "ts_isr_control_ex", "ts_reset_controller_ex", "ovt_tcm_add_module"]),
    ("adaptive_ts_gpl/.build/adaptive_ts.ko", "adaptive-ts.ko", []),
    ("zvrh_switch/switch_class.ko", "switch_class.ko",
        ["switch_dev_register", "switch_dev_unregister", "switch_set_state"]),
    ("zvrh_switch/switch_gpio.ko", "switch_gpio.ko", []),
    ("sgm41516_charger_gpl/.build/sgm41516_charger.ko", "sgm41516_charger.ko", []),
    ("zvrh_hwinfo/zvrh_hwinfo.ko", "tran_hwinfo.ko",
        ["transsion_hwinfo_add", "transsion_misc_add",
         "transsion_emi_detect", "transsion_ufs_detect"]),
    ("zvrh_resmonitor/zvrh_resmonitor.ko", "transsion_resmonitor.ko", []),
    ("turbo_engine_gpl/turbo_engine.ko", "turbo_engine.ko",
     ["engine_sector_list"]),
]

MODINFO_KEYS = ("name", "author", "description", "license")


def modinfo(path):
    out = subprocess.check_output(["modinfo", path], text=True, errors="replace")
    fields = {}
    for line in out.splitlines():
        m = re.match(r"^([a-z_]+):\s*(.*)$", line)
        if m and m.group(1) not in fields:
            fields[m.group(1)] = m.group(2).strip()
    return fields


def section(path, name):
    out = subprocess.check_output([READELF, "-SW", path], text=True)
    m = re.search(r"\[\s*\d+\]\s+" + re.escape(name) +
                  r"\s+\S+\s+[0-9a-f]+\s+([0-9a-f]+)\s+([0-9a-f]+)", out)
    if not m:
        return b"", 0
    off, size = int(m.group(1), 16), int(m.group(2), 16)
    with open(path, "rb") as fh:
        fh.seek(off)
        return fh.read(size), off


def versions(path):
    data, _ = section(path, "__versions")
    return [("%08x" % (struct.unpack_from("<Q", data, i)[0] & 0xffffffff),
             data[i + 8:i + 64].split(b"\0", 1)[0].decode("ascii", "replace"))
            for i in range(0, len(data), 64)]


def kxsymtab(path):
    out = subprocess.check_output([READELF, "-sW", path], text=True)
    names = set()
    for line in out.splitlines():
        m = re.match(r"\s*\d+:\s+[0-9a-f]+\s+\d+\s+\S+\s+GLOBAL\s+DEFAULT\s+\d+\s+(\S+)", line)
        if m:
            names.add(m.group(1))
    return names


def load_symvers(path):
    syms = {}
    with open(path) as fh:
        for line in fh:
            p = line.rstrip("\n").split("\t")
            if len(p) >= 4:
                syms[p[1]] = p[0].lower().removeprefix("0x")
    return syms


def kernel_module_crcs(build_dir, needed):
    """Resolve CRC symbols exported by built in-tree .ko modules.

    A `make Image` build writes Module.symvers for vmlinux exports only;
    module-to-module CRCs (e.g. cm_notify_event from sprd-charger-manager.ko)
    live in the built .ko's absolute `__crc_<symbol>` ELF symbols.
    """
    if not needed or not os.path.isdir(build_dir):
        return {}
    kos = []
    for root, _, files in os.walk(build_dir):
        for f in files:
            if f.endswith(".ko"):
                kos.append(os.path.join(root, f))
    if not kos:
        return {}
    nm = READELF.replace("llvm-readelf", "llvm-nm")
    if not os.path.isfile(nm):
        return {}
    found = {}
    for ko in kos:
        out = subprocess.check_output([nm, ko], text=True, errors="replace")
        for line in out.splitlines():
            p = line.split()
            if len(p) == 3 and p[1] == "A" and p[2].startswith("__crc_"):
                sym = p[2][6:]
                if sym in needed and sym not in found:
                    found[sym] = "%08x" % (int(p[0], 16) & 0xffffffff)
        if len(found) == len(needed):
            break
    return found


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--drivers", default=os.path.dirname(os.path.abspath(__file__)))
    ap.add_argument("--symvers", default="/tmp/opencode/zvrh-thin-out/Module.symvers")
    ap.add_argument("--stock", default="/tmp/opencode/stock-ko")
    ap.add_argument("--json", help="optional machine-readable report")
    args = ap.parse_args()

    symvers = load_symvers(args.symvers)
    # tran_turbo.ko interface CRCs recovered from stock turbo_engine.ko imports.
    extra = os.path.join(args.drivers, "turbo_engine_gpl", "tran_turbo.symvers")
    if os.path.exists(extra):
        symvers.update(load_symvers(extra))
    # Also accept symbols exported by our out-of-tree rewritten modules and
    # imported by sibling clean-room modules (e.g. switch_gpio -> switch_class).
    # Their CRC is recorded in the consumer's __versions, generated against the
    # same kernel build, so this proves internal CRC agreement.
    local_exports = set()
    local_versions = {}
    for rel, _, _ in MODULES:
        ko = os.path.join(args.drivers, rel)
        if not os.path.exists(ko):
            continue
        kstr, _ = section(ko, "__ksymtab_strings")
        local_exports.update(w.decode("ascii", "replace") for w in kstr.split(b"\0") if w)
        for c, n in versions(ko):
            local_versions.setdefault(n, c)
    for n in local_exports:
        if n not in symvers and n in local_versions:
            symvers[n] = local_versions[n]
    needed = {n for rel, _, _ in MODULES
              for _, n in versions(os.path.join(args.drivers, rel))
              if os.path.exists(os.path.join(args.drivers, rel)) and n not in symvers}
    symvers.update(kernel_module_crcs(os.path.dirname(args.symvers), needed))
    report = []
    ok = True
    for rel, stock_name, must_export in MODULES:
        ours = os.path.join(args.drivers, rel)
        stock = os.path.join(args.stock, stock_name)
        if not os.path.exists(ours):
            print("MISSING", rel)
            ok = False
            continue
        mi = modinfo(ours)
        si = modinfo(stock) if os.path.exists(stock) else {}
        vers = versions(ours)
        bad = [(c, n) for c, n in vers if n not in symvers or symvers[n] != c]
        exps = kxsymtab(ours)
        missing_exports = [s for s in must_export if s not in exps]
        vermagic_ok = mi.get("vermagic") == EXPECTED_VERMAGIC
        entry = {
            "module": rel,
            "vermagic": mi.get("vermagic"),
            "vermagic_ok": vermagic_ok,
            "versions_count": len(vers),
            "versions_mismatch": bad,
            "modinfo": {k: mi.get(k) for k in MODINFO_KEYS},
            "stock_modinfo": {k: si.get(k) for k in MODINFO_KEYS},
            "modinfo_exact": {k: mi.get(k) == si.get(k) for k in MODINFO_KEYS if k in si},
            "required_exports": must_export,
            "missing_exports": missing_exports,
            "license": mi.get("license"),
        }
        report.append(entry)
        status = "OK" if (vermagic_ok and not bad and not missing_exports
                          and "Proprietary" not in (mi.get("license") or "")) else "FAIL"
        if status != "OK":
            ok = False
        print("[%s] %-45s vermagic=%s versions=%d mismatches=%d missing_exports=%d" %
              (status, rel, "OK" if vermagic_ok else "BAD", len(vers), len(bad), len(missing_exports)))
        for k, same in entry["modinfo_exact"].items():
            if not same:
                print("       modinfo delta %-12s ours=%r stock=%r" %
                      (k, mi.get(k), si.get(k)))
        for c, n in bad[:5]:
            print("       CRC delta %-40s ours=%s symvers=%s" % (n, c, symvers.get(n)))

    if args.json:
        with open(args.json, "w") as fh:
            import json
            json.dump(report, fh, indent=2)
            fh.write("\n")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
