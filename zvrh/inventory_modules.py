#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read-only ELF .modinfo inventory for stock vendor_dlkm kernel modules.

Parses the 132 stock .ko files byte-by-byte (ELF64 LE section headers ->
.shstrtab -> .modinfo) without loading, executing, or disassembling any
proprietary code.  Only public module metadata (license, vermagic, alias,
depends, description, parm) and load-order text files are recorded.

Optionally joins that inventory with the 1-by-1 kernel config parity report
(``--audit``) to produce a boot-impact gap register mapping each Kconfig-absent
stock symbol to its stock module and clean-room rewrite disposition.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import struct
import sys
from collections import defaultdict

EXPECTED_VERMAGIC = (
    "5.4.254-android12-9-660864-g899afa163bc4-ab219 "
    "SMP preempt mod_unload modversions aarch64"
)

META_FILES = (
    "init.insmod.cfg", "modules.alias", "modules.dep", "modules.load",
    "modules.load.cali", "modules.load.charger", "modules.softdep",
)

# 1-by-1 reviewed mapping: stock CONFIG_* -> stock .ko basename(s).
# Evidence categories: modinfo-alias, name, dep-graph, built-in-no-ko.
SYMBOL_TO_KO = {
    "CONFIG_12BIT_BACKLIGHT": ([], "built-in-display"),
    "CONFIG_ARM_SPRD_HW_CPUFREQ_ARCH_UMS9230": ([], "built-in-cpufreq"),
    "CONFIG_ARM_SPRD_HW_CPUFREQ_NORMAL": ([], "built-in-cpufreq"),
    "CONFIG_CHARGER_SGM41516": (["sgm41516_charger.ko"], "dts-compat-sgm41516_chg"),
    "CONFIG_DSP_NOTIFIER": (["audio_sipc.ko", "audio-pipe.ko"], "dep-graph"),
    "CONFIG_F2FS_CATCH_STATUS": ([], "built-in-fs"),
    "CONFIG_F2FS_KFP_ENABLE": ([], "built-in-fs"),
    "CONFIG_FACTORY_TEST_EN": ([], "built-in-vendor"),
    "CONFIG_FINGERPRINT_REGULATOR": ([], "built-in-vendor"),
    "CONFIG_H_SCREEN_BORDER_SUPPRESSION": ([], "built-in-display"),
    "CONFIG_ION_BUF_INFO": (["sprd-ion.ko"], "name"),
    "CONFIG_SND_SOC_UNISOC": (["snd-soc-sprd-card.ko"], "name"),
    "CONFIG_SND_SOC_UNISOC_AUDIO_DMAENGINE": (["sprd-dmaengine-pcm.ko"], "name"),
    "CONFIG_SND_SOC_UNISOC_CODEC_DUMMY": (["snd-soc-sprd-dummy-codec.ko"], "name"),
    "CONFIG_SND_SOC_UNISOC_CODEC_SC2730": (["snd-soc-sprd-codec-sc2730.ko"], "name"),
    "CONFIG_SND_SOC_UNISOC_PA_UCP1301": (["snd-soc-sprd-pa-ucp1301.ko"], "name"),
    "CONFIG_SND_SOC_UNISOC_PDM_R2P0": (["snd-soc-sprd-pdm-r2p0.ko"], "name"),
    "CONFIG_SND_SOC_UNISOC_VBC_V4": (["snd-soc-sprd-vbc-v4.ko"], "name"),
    "CONFIG_SND_SOC_UNISOC_VBC_V4_SC2730_MCDT_R2P0": (["snd-soc-sprd-vbc-fe.ko", "snd-soc-sprd-codec-sc2730-power.ko"], "name"),
    "CONFIG_SPRD_CAMSYS_PW_DOMAIN": (["sprd_camsys_pw_domain.ko"], "name"),
    "CONFIG_SPRD_JPG": (["jpg.ko"], "name"),
    "CONFIG_SPRD_POWER_STAT": ([], "built-in-vendor"),
    "CONFIG_SPRD_POWER_STAT_CORE": ([], "built-in-vendor"),
    "CONFIG_SPRD_POWER_STAT_SHARKL6": ([], "built-in-vendor"),
    "CONFIG_SPRD_PROC_BOOTDEVICE": ([], "built-in-vendor"),
    "CONFIG_SPRD_PROC_MMC": ([], "built-in-vendor"),
    "CONFIG_SPRD_PROC_UFS": ([], "built-in-vendor"),
    "CONFIG_SPRD_SHARKL6_POWER_DEBUG": ([], "built-in-vendor"),
    "CONFIG_SPRD_VSP": (["vsp.ko"], "name"),
    "CONFIG_SPRD_VSP_PW_DOMAIN": (["sprd_vsp_pw_domain.ko"], "name"),
    "CONFIG_SWITCH": (["switch_class.ko"], "name"),
    "CONFIG_SWITCH_GPIO": (["switch_gpio.ko"], "name"),
    "CONFIG_TOUCHSCREEN_ADAPTIVE": (["adaptive-ts.ko"], "name"),
    "CONFIG_TOUCHSCREEN_ADAPTIVE_NT36XXX_SPI": (["adaptive-ts.ko"], "dts-compat-ats_nt36xxx"),
    "CONFIG_TOUCHSCREEN_ADAPTIVE_TD4XXX": (["adaptive-ts.ko"], "chipset-variant-unused"),
    "CONFIG_TOUCHSCREEN_ADAPTIVE_TD4XXX_SPI": (["adaptive-ts.ko"], "chipset-variant-unused"),
    "CONFIG_TPD_SENSORHUB": (["sensorhub.ko"], "name"),
    "CONFIG_TRANSSION_BIAS": (["transsion_bias_voltage.ko"], "name"),
    "CONFIG_TRANSSION_CALI_BACKLIGHT_ENABLE": (["transsion_bias_voltage.ko"], "dep-graph"),
    "CONFIG_TRANSSION_GESTURE": (["tran_gesture.ko"], "name"),
    "CONFIG_TRANSSION_HWINFO": (["tran_hwinfo.ko"], "name"),
    "CONFIG_TRANSSION_SUPPORT": ([], "built-in-vendor"),
    "CONFIG_TRAN_CHARGER": (["tran_charger.ko"], "name"),
    "CONFIG_TRAN_DARWIN_FRE_BOOST": (["tran_turbo.ko", "turbo_engine.ko"], "dep-graph"),
    "CONFIG_TRAN_DARWIN_SUPPORT": ([], "built-in-vendor"),
    "CONFIG_TRAN_DEL_OTG_TIP": (["tran_monitor.ko"], "dep-graph"),
    "CONFIG_TRAN_EXTENSION_WHITELIST_SUPPORT": ([], "built-in-vendor"),
    "CONFIG_TRAN_F2FS_DEFRAGMENT": (["app_defrag.ko"], "dep-graph"),
    "CONFIG_TRAN_FPSMGR_SUPPORT": (["tran_fpsmgr.ko"], "name"),
    "CONFIG_TRAN_HIGH_FPS_SUPPORT": (["tran_turbo.ko"], "dep-graph"),
    "CONFIG_TRAN_MEMORY_FUSION2_SUPPORT": (["memfusion.ko"], "name"),
    "CONFIG_TRAN_PNPMGR": (["transsion_resmonitor.ko"], "dep-graph"),
    "CONFIG_TRAN_RHI": ([], "built-in-vendor"),
    "CONFIG_TRAN_RM_SOLUTION": (["transsion_resmonitor.ko"], "name"),
    "CONFIG_TRAN_SUPPLY": (["tran_monitor.ko"], "name"),
    "CONFIG_TRAN_TNEK_SUPPORT": ([], "built-in-vendor"),
    "CONFIG_TRAN_TRANLOG": (["sysdumpdb_switch.ko"], "dep-graph"),
    "CONFIG_UNISOC_AUDIO_AGDSP_ACCESS": (["agdsp_access.ko"], "name"),
    "CONFIG_UNISOC_AUDIO_CPBOOT": (["sprd_audcp_boot.ko"], "name"),
    "CONFIG_UNISOC_AUDIO_DSP_DUMP": (["audio-dsp-dump.ko"], "name"),
    "CONFIG_UNISOC_AUDIO_MCDT_R2P0": (["mcdt_hw_r2p0.ko"], "name"),
    "CONFIG_UNISOC_AUDIO_MEMORY_MANAGER": (["audio_mem.ko"], "name"),
    "CONFIG_UNISOC_AUDIO_PIPE": (["audio-pipe.ko"], "name"),
    "CONFIG_UNISOC_AUDIO_SIPC": (["audio_sipc.ko"], "name"),
    "CONFIG_UNISOC_HW_DEVICE_DVFS_AGCP": (["sprd_audcp_dvfs.ko"], "name"),
    "CONFIG_ZRAM_DEDUP": (["zram.ko", "zsmalloc.ko"], "name"),
    "CONFIG_BOARD_THMZONE_NUM": ([], "built-in-dts"),
}


def read_elf_modinfo(path: str) -> dict:
    """Read .modinfo strings from an ELF64 little-endian .ko file."""
    with open(path, "rb") as fh:
        data = fh.read()
    if data[:4] != b"\x7fELF" or data[4] != 2 or data[5] != 1:
        raise ValueError(f"not ELF64 LE: {path}")
    e_shoff = struct.unpack_from("<Q", data, 40)[0]
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", data, 58)
    if e_shentsize < 64 or e_shnum == 0:
        raise ValueError(f"unsupported section headers: {path}")
    sh = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        name, stype, flags, addr, offset, size, link, info, align, entsize = \
            struct.unpack_from("<IIQQQQIIQQ", data, off)
        sh.append(dict(name=name, type=stype, offset=offset, size=size, link=link))
    strtab = sh[e_shstrndx]
    strdata = data[strtab["offset"]:strtab["offset"] + strtab["size"]]

    def sec_name(idx: int) -> str:
        end = strdata.find(b"\0", idx)
        return strdata[idx:end].decode("utf-8", "replace")

    modinfo = {}
    for s in sh:
        if sec_name(s["name"]) != ".modinfo":
            continue
        blob = data[s["offset"]:s["offset"] + s["size"]]
        for raw in blob.split(b"\0"):
            if not raw:
                continue
            text = raw.decode("utf-8", "replace")
            if "=" in text:
                k, v = text.split("=", 1)
                if k in ("alias", "parm"):
                    modinfo.setdefault(k, []).append(v)
                else:
                    modinfo[k] = v
    return modinfo


def parse_dep_line(line: str) -> tuple[str, list[str]]:
    left, _, right = line.partition(":")
    mods = [p.rsplit("/", 1)[-1] for p in left.strip().split()]
    deps = [p.rsplit("/", 1)[-1] for p in right.strip().split()]
    return mods[0] if mods else "", deps


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("stock_ko_dir", help="directory with stock .ko and modules.* files")
    ap.add_argument("--audit", help="audit_config.py JSON report for gap join")
    ap.add_argument("--json", help="write full inventory + gap register JSON")
    ap.add_argument("--markdown", help="write boot-impact gap register Markdown")
    ap.add_argument("--strict", action="store_true",
                    help="fail if vermagic mismatch or unmapped vendor-gap symbol")
    args = ap.parse_args(argv)

    kos = sorted(f for f in os.listdir(args.stock_ko_dir) if f.endswith(".ko"))
    modules = {}
    vermagic_mismatch = []
    for ko in kos:
        info = read_elf_modinfo(os.path.join(args.stock_ko_dir, ko))
        vm = info.get("vermagic", "")
        info["_file"] = ko
        info["_size"] = os.path.getsize(os.path.join(args.stock_ko_dir, ko))
        modules[ko] = info
        if vm != EXPECTED_VERMAGIC:
            vermagic_mismatch.append((ko, vm))

    meta = {}
    for name in META_FILES:
        p = os.path.join(args.stock_ko_dir, name)
        if os.path.isfile(p):
            with open(p, encoding="utf-8", errors="replace") as fh:
                meta[name] = [l.rstrip("\n") for l in fh]

    deps = {}
    for line in meta.get("modules.dep", []):
        mod, ds = parse_dep_line(line)
        if mod:
            deps[mod] = ds

    load_order = {}
    for name in ("modules.load", "modules.load.charger", "modules.load.cali"):
        load_order[name] = [m.rsplit("/", 1)[-1] for m in meta.get(name, []) if m.strip()]

    extra_kos = sorted(m for m in set(deps) | set(load_order["modules.load"])
                       if m not in modules)
    unmapped_extra = [m for m in extra_kos if m]

    inventory = {
        "expected_vermagic": EXPECTED_VERMAGIC,
        "ko_count": len(kos),
        "license_counts": {},
        "vermagic_mismatch": vermagic_mismatch,
        "modules": modules,
        "meta_files": meta,
        "deps": deps,
        "load_order": load_order,
        "referenced_but_missing_ko": unmapped_extra,
    }
    lic = defaultdict(int)
    for info in modules.values():
        lic[info.get("license", "<none>")] += 1
    inventory["license_counts"] = dict(sorted(lic.items()))

    gap_rows = []
    if args.audit:
        with open(args.audit, encoding="utf-8") as fh:
            report = json.load(fh)
        for key in ("missing_enabled", "valdiff"):
            for row in report[key]:
                if row["disposition"] != "vendor-gap":
                    continue
                sym = row["symbol"]
                kos_for_sym, evidence = SYMBOL_TO_KO.get(sym, ([], "unmapped"))
                missing = [k for k in kos_for_sym if k not in modules]
                gap_rows.append({
                    "symbol": sym,
                    "stock": row["stock"],
                    "boot_impact": row["boot_impact"],
                    "evidence": evidence,
                    "stock_kos": kos_for_sym,
                    "missing_kos": missing,
                    "first_load_index": next(
                        (i for i, m in enumerate(load_order["modules.load"])
                         if m in kos_for_sym), None),
                })
        gap_rows.sort(key=lambda r: (
            {"high-boot": 0, "medium-boot": 1, "medium": 2,
             "low": 3, "low-vendor-extra": 4}.get(r["boot_impact"], 5),
            r["first_load_index"] if r["first_load_index"] is not None else 9999,
            r["symbol"],
        ))
    inventory["gap_register"] = gap_rows

    print(f"ko_count={len(kos)} vermagic_mismatch={len(vermagic_mismatch)} "
          f"license_counts={inventory['license_counts']} "
          f"gap_rows={len(gap_rows)}")
    if vermagic_mismatch:
        for ko, vm in vermagic_mismatch:
            print(f"  VERMAGIC MISMATCH {ko}: {vm!r}")
    if gap_rows:
        unmapped = [r["symbol"] for r in gap_rows if r["evidence"] == "unmapped"]
        missing_ref = [r["symbol"] for r in gap_rows if r["missing_kos"]]
        print(f"unmapped_symbols={len(unmapped)} missing_ko_refs={len(missing_ref)}")
        for r in gap_rows[:20]:
            print(f"  {r['boot_impact']:<16} {r['symbol']:<52} "
                  f"ko={','.join(r['stock_kos']) or '-'} ({r['evidence']})")
    if args.json and os.path.dirname(args.json):
        os.makedirs(os.path.dirname(args.json), exist_ok=True)
    if args.json:
        with open(args.json, "w", encoding="utf-8") as fh:
            json.dump(inventory, fh, indent=2, sort_keys=True)
            fh.write("\n")
        print(f"json -> {args.json}")
    if args.markdown and os.path.dirname(args.markdown):
        os.makedirs(os.path.dirname(args.markdown), exist_ok=True)
    if args.markdown:
        lines = [
            "# KI5m V218 kernel config gap register (1-by-1)",
            "",
            f"Stock vermagic: `{EXPECTED_VERMAGIC}`",
            f"Stock `.ko` count: {len(kos)}; vendor-gap symbols: {len(gap_rows)}",
            "",
            "Priority order: high-boot (cpufreq/charger/bus/display), "
            "medium-boot, medium, low, vendor extras. "
            "All rows are mapping/metadata only; no proprietary code is copied.",
            "",
            "| Priority | Symbol | Stock | Stock module(s) | Evidence | Load idx |",
            "|---|---|---|---|---|---|",
        ]
        for r in gap_rows:
            lines.append(
                f"| {r['boot_impact']} | `{r['symbol']}` | `{r['stock']}` | "
                f"{', '.join('`'+k+'`' for k in r['stock_kos']) or '(built-in)'} | "
                f"{r['evidence']} | "
                f"{r['first_load_index'] if r['first_load_index'] is not None else '-'} |")
        with open(args.markdown, "w", encoding="utf-8") as fh:
            fh.write("\n".join(lines) + "\n")
        print(f"markdown -> {args.markdown}")
    if args.strict:
        if vermagic_mismatch or unmapped_extra:
            return 1
        if gap_rows and any(r["evidence"] == "unmapped" or r["missing_kos"]
                            for r in gap_rows):
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
