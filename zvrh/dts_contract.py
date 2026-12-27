#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Clean-room DTS/DTB -> kernel driver contract checker for TECNO KI5m (V218).

Derives the required driver surface directly from public device-tree
compatibles in the stock DTBO text and stock base DTB, plus stock
``modules.alias`` OF modaliases, then checks each requirement against the
generated ZVRH kernel config parity report.

No proprietary source or binary code is copied: compatibles, modaliases and
CONFIG_* names are public interface metadata.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import sys

# Hardware blocks relevant to boot-to-home-screen, in priority order.
# Values are literal interface strings expected in the stock DTB/DTBO.
REQUIRED_BLOCKS = {
    "display": ("sprd,display-subsystem", "sprd,generic-mipi-panel"),
    # Touch controller strings observed in stock DTB/DTBO; ats_nt36xxx is a
    # vendor GT9271/NT36xxx tuning node name (see NODE_EVIDENCE below).
    "touch": ("adaptive-touchscreen", "focaltech,FT8722", "TD4160-B0", "NT36528"),
    "charger": ("sgm41516_chg", "charger-manager"),
    "nfc": ("nxp,pn557",),
    "cpufreq": ("sprd,hwdvfs-apsys-qogirl6", "sprd,hwdvfs-dpu-qogirl6"),
    "sensorhub": ("sprd,qogirl6-sensorhub", "sprd,sensor-main"),
}

# DTBO tuning node names / symbol labels that are not compatible strings.
NODE_EVIDENCE = {
    "touch": ("ats_nt36xxx", "nt36xxx", "adaptive_touchscreen"),
}

COMPAT_RE = re.compile(r'compatible\s*=\s*"([^"]+)"')
ALIAS_OF_RE = re.compile(r"^alias\s+of:N\*T\*C([^\s*]+)\s+(\S+)$")
DTB_STR_RE = re.compile(rb"[ -~]{4,}")


def parse_dts_compatibles(path: str) -> list[str]:
    """All distinct compatible strings from a DTS/DTBO text dump, in order."""
    out: list[str] = []
    seen: set[str] = set()
    with open(path, encoding="utf-8", errors="replace") as fh:
        for line in fh:
            for m in COMPAT_RE.finditer(line):
                c = m.group(1)
                if c not in seen:
                    seen.add(c)
                    out.append(c)
    return out


def parse_dtb_strings(path: str) -> list[str]:
    """Printable strings from a binary DTB (property names/values/compatibles)."""
    out: list[str] = []
    seen: set[str] = set()
    with open(path, "rb") as fh:
        blob = fh.read()
    for m in DTB_STR_RE.finditer(blob):
        s = m.group(0).decode("ascii")
        if s not in seen:
            seen.add(s)
            out.append(s)
    return out


def parse_of_aliases(path: str, known_kos: set[str] | None = None) -> dict[str, list[str]]:
    """Map OF compatible -> stock .ko basenames from modules.alias."""
    out: dict[str, list[str]] = {}
    if not os.path.isfile(path):
        return out
    with open(path, encoding="utf-8", errors="replace") as fh:
        for line in fh:
            m = ALIAS_OF_RE.match(line.strip())
            if not m:
                continue
            compat, mod = m.group(1), m.group(2).rsplit("/", 1)[-1]
            if not mod.endswith(".ko"):
                if known_kos and (mod + ".ko") in known_kos:
                    mod += ".ko"
                else:
                    continue
            if mod not in out.setdefault(compat, []):
                out[compat].append(mod)
    return out


def build_contract(dts_path: str, alias_path: str, audit_path: str,
                   dtb_path: str | None, gap_path: str | None) -> dict:
    compatibles = parse_dts_compatibles(dts_path)
    dtb_strings = parse_dtb_strings(dtb_path) if dtb_path else []
    corpus = set(compatibles) | set(dtb_strings)

    gaps = {}
    known_kos = set()
    ko_to_gaps: dict[str, list[str]] = {}
    if gap_path and os.path.isfile(gap_path):
        with open(gap_path, encoding="utf-8") as fh:
            inv = json.load(fh)
        gaps = {r["symbol"]: r for r in inv.get("gap_register", [])}
        known_kos = set(inv.get("modules", {}))
        for sym, row in gaps.items():
            for ko in row.get("stock_kos", []):
                ko_to_gaps.setdefault(ko, []).append(sym)
    aliases = parse_of_aliases(alias_path, known_kos)

    with open(audit_path, encoding="utf-8") as fh:
        audit = json.load(fh)
    extra_syms = {r["symbol"] for r in audit["extra_enabled"]}

    rows = []
    for block, expected in REQUIRED_BLOCKS.items():
        for token in expected:
            kos = list(aliases.get(token, []))
            # DTB struct blocks store compatible strings inline, so the
            # printable string may carry a leading byte; use substring match.
            in_dt = any(token in s for s in corpus)
            # Join gap symbols through the reviewed module association first,
            # then through literal token overlap as a fallback.
            related = sorted({s for k in kos for s in ko_to_gaps.get(k, [])})
            if not related:
                related = sorted(
                    s for s in gaps
                    if token.lower().replace("-", "_") in s.lower()
                    or s.lower().replace("_", "-") in token.lower())
            if not kos:
                for s in related:
                    kos.extend(k for k in gaps.get(s, {}).get("stock_kos", [])
                               if k not in kos)
            rows.append({
                "block": block,
                "token": token,
                "in_dt": in_dt,
                "stock_modules": kos,
                "vendor_gap_symbols": related,
                "gap_details": [gaps[s] for s in related if s in gaps],
                "extra_config_symbols": [s for s in sorted(extra_syms)
                                         if any(k.rsplit(".", 1)[0].replace("-", "_")
                                                in s.lower() for k in kos)],
            })
    with open(dts_path, encoding="utf-8", errors="replace") as fh:
        dts_text = fh.read()
    node_evidence = {}
    for block, names in NODE_EVIDENCE.items():
        node_evidence[block] = {n: n in dts_text for n in names}
    return {
        "dts_path": dts_path, "dtb_path": dtb_path,
        "compatible_count": len(compatibles),
        "compatibles": compatibles,
        "dtb_string_count": len(dtb_strings),
        "of_alias_count": len(aliases),
        "node_evidence": node_evidence,
        "blocks": rows,
    }


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("dts", help="stock DTBO text dump (.dts)")
    ap.add_argument("--dtb", help="stock base DTB binary (optional)")
    ap.add_argument("--alias", required=True, help="stock modules.alias")
    ap.add_argument("--audit", required=True, help="audit_config.py JSON")
    ap.add_argument("--gap", help="inventory_modules.py JSON")
    ap.add_argument("--json", help="write contract JSON")
    ap.add_argument("--strict", action="store_true",
                    help="fail if a boot-critical DTS/DTB token is absent")
    args = ap.parse_args(argv)
    contract = build_contract(args.dts, args.alias, args.audit,
                              args.dtb, args.gap)
    print(f"compatibles={contract['compatible_count']} "
          f"dtb_strings={contract['dtb_string_count']} "
          f"of_aliases={contract['of_alias_count']} blocks={len(contract['blocks'])}")
    for r in contract["blocks"]:
        print(f"  {r['block']:<10} {r['token']:<28} in_dt={r['in_dt']} "
              f"ko={','.join(r['stock_modules']) or '-'} "
              f"gaps={','.join(r['vendor_gap_symbols']) or '-'}")
    if args.json:
        d = os.path.dirname(args.json)
        if d:
            os.makedirs(d, exist_ok=True)
        with open(args.json, "w", encoding="utf-8") as fh:
            json.dump(contract, fh, indent=2, sort_keys=True)
            fh.write("\n")
        print(f"json -> {args.json}")
    for block, evidence in contract["node_evidence"].items():
        for name, found in evidence.items():
            print(f"  node-evidence {block:<10} {name:<28} in_dts={found}")
    if args.strict and any(not r["in_dt"] for r in contract["blocks"]):
        return 1
    if args.strict and any(not found
                          for ev in contract["node_evidence"].values()
                          for found in ev.values()):
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
