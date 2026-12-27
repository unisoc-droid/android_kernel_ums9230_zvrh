#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""1-by-1 parity audit: stock ikconfig vs a generated kernel .config.

Classifies every differing symbol as:
  missing_enabled  stock =y/=m, generated not enabled
  valdiff          both present (incl. unset) with different values
  extra_enabled    generated =y/=m, stock not enabled
and annotates each with Kconfig-presence in the candidate kernel tree
(absent = vendor symbol with no OSS Kconfig in this tree; needs a
clean-room driver, not a defconfig tweak) and a coarse boot-impact class.

Also emits a corrective defconfig fragment (``--fragment``) containing only
symbols that are present in Kconfig: missing/valdiff -> stock value,
extra -> ``# CONFIG_X is not set``.  Toolchain symbols (compiler/linker/LTO/
CFI versions) are excluded from the fragment: they follow the builder, not
the device config.

Read-only: parses config text and Kconfig files; builds nothing.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import sys

UNSET = "__unset__"

TOOLCHAIN_PREFIXES = (
    "CONFIG_CC_", "CONFIG_CLANG_", "CONFIG_GCC_", "CONFIG_LD_", "CONFIG_LLD_",
    "CONFIG_AS_", "CONFIG_LTO", "CONFIG_CFI_", "CONFIG_SHADOW_CALL_STACK",
    "CONFIG_RELR", "CONFIG_COMPAT_VDSO", "CONFIG_ARM64_PTR_AUTH",
    "CONFIG_CC_VERSION_TEXT",
)
TOOLCHAIN_EXACT = {
    "CONFIG_CC_IS_CLANG", "CONFIG_CC_IS_GCC", "CONFIG_LD_IS_LLD",
    "CONFIG_LD_IS_BFD", "CONFIG_CLANG_VERSION", "CONFIG_GCC_VERSION",
    "CONFIG_LLD_VERSION", "CONFIG_LTO_NONE", "CONFIG_THINLTO",
    "CONFIG_COMPAT_VDSO",
}
# Kconfig auto-selected capability/toolchain symbols: cannot be assigned
# directly in a fragment; they follow the compiler and kernel Kconfig.
AUTO_EXACT = {
    "CONFIG_ARCH_SUPPORTS_SHADOW_CALL_STACK", "CONFIG_TOOLS_SUPPORT_RELR",
    "CONFIG_GENERIC_COMPAT_VDSO", "CONFIG_PGO_CLANG",
    "CONFIG_CFI_PERMISSIVE",
    "CONFIG_BLK_CGROUP_IOPRIO", "CONFIG_DEFAULT_CFQ",
    "CONFIG_EROFS_FS_PCPU_KTHREAD", "CONFIG_EROFS_FS_PCPU_KTHREAD_HIPRI",
    "CONFIG_GENERIC_TRACER", "CONFIG_HAVE_ARCH_PREL32_RELOCATIONS",
    "CONFIG_HAVE_FUNCTION_GRAPH_TRACER",
    "CONFIG_IOSCHED_ANXIETY", "CONFIG_IOSCHED_CFQ", "CONFIG_IOSCHED_DEADLINE",
    "CONFIG_IOSCHED_FIOPS", "CONFIG_IOSCHED_MAPLE", "CONFIG_IOSCHED_NOOP",
    "CONFIG_IOSCHED_SIO", "CONFIG_PREEMPTIRQ_TRACEPOINTS",
    "CONFIG_RING_BUFFER_ALLOW_SWAP", "CONFIG_TRACE_IRQFLAGS",
    "CONFIG_TRACE_PREEMPT_TOGGLE", "CONFIG_TRACER_MAX_TRACE",
}
AUTO_PREFIXES = ("CONFIG_CC_HAS_", "CONFIG_CC_HAVE_")
# Hidden Kconfig symbols with no prompt; olddefconfig recomputes their value
# from toolchain/defaults rather than from a fragment assignment.
HIDDEN_EXACT = {"CONFIG_XOR_BLOCKS", "CONFIG_KASAN_STACK"}
# Stock ikconfig omits these symbols entirely (Kconfig default in both trees).
DEFAULT_ONLY_EXACT = {
    "CONFIG_BOOTPARAM_HUNG_TASK_PANIC_VALUE", "CONFIG_DEFAULT_IOSCHED",
    "CONFIG_PLUGIN_HOSTCC",
    # AOSP android12-5.4.302 added a mandatory /proc/pid/mem Kconfig choice
    # (exactly one of these three is always set); absent from stock 5.4.254.
    "CONFIG_PROC_MEM_ALWAYS_FORCE", "CONFIG_PROC_MEM_FORCE_PTRACE",
    "CONFIG_PROC_MEM_NO_FORCE",
    # 5.4.302 added this ARM erratum workaround (default y); absent from stock.
    "CONFIG_ARM64_ERRATUM_3194386",
}
# Intentional ZVRH test-build identity divergence from stock release string.
CODENAME_EXACT = {"CONFIG_LOCALVERSION", "CONFIG_LOCALVERSION_AUTO"}
# Intentional ZVRH 5.4.302 feature additions (DroidSpaces, USB Arsenal, BBRv3,
# RTL8188EUS, NoMount, Panfrost) plus their unavoidable Kconfig select/choice
# dependencies. Everything else remains a strict stock-parity regression.
FEATURE_EXACT = {
    # power-efficient workqueue
    "CONFIG_WQ_POWER_EFFICIENT_DEFAULT",
    # DroidSpaces
    "CONFIG_SYSVIPC", "CONFIG_SYSVIPC_COMPAT", "CONFIG_SYSVIPC_SYSCTL",
    "CONFIG_POSIX_MQUEUE", "CONFIG_POSIX_MQUEUE_SYSCTL",
    "CONFIG_IPC_NS", "CONFIG_PID_NS", "CONFIG_USER_NS", "CONFIG_DEVTMPFS",
    "CONFIG_NETFILTER_XT_MATCH_ADDRTYPE", "CONFIG_IP6_NF_NAT",
    "CONFIG_IP6_NF_TARGET_MASQUERADE", "CONFIG_MACVLAN",
    "CONFIG_NETFILTER_XT_TARGET_LOG", "CONFIG_NF_LOG_COMMON",
    "CONFIG_NF_LOG_IPV4", "CONFIG_NF_LOG_IPV6",
    "CONFIG_NETFILTER_XT_MATCH_RECENT", "CONFIG_IP_SET", "CONFIG_IP_SET_MAX",
    "CONFIG_IP_SET_HASH_IP", "CONFIG_IP_SET_HASH_NET", "CONFIG_NETFILTER_XT_SET",
    "CONFIG_TMPFS_POSIX_ACL", "CONFIG_TMPFS_XATTR",
    # USB Arsenal
    "CONFIG_USB_CONFIGFS_ACM", "CONFIG_USB_CONFIGFS_OBEX",
    "CONFIG_USB_CONFIGFS_NCM", "CONFIG_USB_CONFIGFS_ECM",
    "CONFIG_USB_CONFIGFS_ECM_SUBSET", "CONFIG_USB_CONFIGFS_RNDIS",
    "CONFIG_USB_CONFIGFS_EEM", "CONFIG_USB_CONFIGFS_F_UAC2",
    "CONFIG_USB_CONFIGFS_F_UVC", "CONFIG_USB_F_ACM", "CONFIG_USB_F_ECM",
    "CONFIG_USB_F_EEM", "CONFIG_USB_F_NCM", "CONFIG_USB_F_OBEX",
    "CONFIG_USB_F_RNDIS", "CONFIG_USB_F_SUBSET", "CONFIG_USB_F_UAC2",
    "CONFIG_USB_F_UVC", "CONFIG_USB_U_AUDIO", "CONFIG_USB_U_ETHER",
    # BBRv3 (default congestion control remains stock "cubic")
    "CONFIG_TCP_CONG_ADVANCED", "CONFIG_TCP_CONG_BBR3",
    "CONFIG_DEFAULT_CUBIC", "CONFIG_TCP_CONG_BIC", "CONFIG_TCP_CONG_HTCP",
    "CONFIG_TCP_CONG_WESTWOOD",
    # RTL8188EUS (in-tree GPL staging r8188eu)
    "CONFIG_R8188EU", "CONFIG_88EU_AP_MODE", "CONFIG_LIB80211",
    "CONFIG_LIB80211_CRYPT_CCMP", "CONFIG_LIB80211_CRYPT_WEP",
    # NoMount
    "CONFIG_NOMOUNT",
    # Panfrost native DRM
    "CONFIG_DRM_PANFROST", "CONFIG_DRM_SCHED", "CONFIG_DRM_GEM_SHMEM_HELPER",
    # NFC boot modules rebuilt from GPL (stock built pn557/sec_nfc externally)
    "CONFIG_NFC", "CONFIG_NFC_PN557", "CONFIG_NFC_NCI", "CONFIG_NFC_I2C",
    # FloppyKernel 2100 v1.1.2 feature rebase (FLOPPY_REFERENCE_MATRIX.md)
    "CONFIG_DEFAULT_BBR3", "CONFIG_DEFAULT_FQ",
    "CONFIG_USB_CONFIGFS_F_UAC1", "CONFIG_USB_F_UAC1",
    "CONFIG_ZRAM_SIZE_AUTO", "CONFIG_ZRAM_SIZE_OVERRIDE",
    "CONFIG_ZRAM_DEFAULT_COMP_ALGORITHM", "CONFIG_ZRAM_LRU_WRITEBACK",
    "CONFIG_BOEFFLA_WL_BLOCKER",
    "CONFIG_KSHRINK_LRUVECD", "CONFIG_KSHRINK_SLABD",
    # FloppyKernel v1.1.2 network defaults (BBRv3 congestion + FQ qdisc)
    "CONFIG_DEFAULT_TCP_CONG", "CONFIG_DEFAULT_NET_SCH",
    "CONFIG_NET_SCH_DEFAULT", "CONFIG_NET_SCH_FQ",
    # KernelSU Next + SUSFS non-GKI 5.4.302 port
    "CONFIG_KSU_NEXT", "CONFIG_KSU", "CONFIG_KSU_MANUAL_HOOK",
    "CONFIG_KSU_SUSFS", "CONFIG_KSU_SUSFS_SUS_PATH",
    "CONFIG_KSU_SUSFS_SUS_MOUNT", "CONFIG_KSU_SUSFS_SUS_KSTAT",
    "CONFIG_KSU_SUSFS_TRY_UMOUNT", "CONFIG_KSU_SUSFS_SPOOF_UNAME",
    "CONFIG_KSU_SUSFS_ENABLE_LOG", "CONFIG_KSU_SUSFS_HIDE_KSU_SUSFS_SYMBOLS",
    "CONFIG_KSU_SUSFS_SPOOF_CMDLINE_OR_BOOTCONFIG",
    "CONFIG_KSU_SUSFS_OPEN_REDIRECT", "CONFIG_KSU_SUSFS_SUS_MAP",
}

# Ordered (keyword-substrings, impact) rules; first match wins.
IMPACT_RULES = [
    (("TRANSSION", "TRAN_", "OPLUS"), "low-vendor-extra"),
    (("CPUFREQ", "CHARGER", "BATTERY", "POWER_SUPPLY", "REGULATOR"), "high-boot"),
    (("DRM", "DISPLAY", "PANEL", "DSI", "DPU", "GPU", "MALI"), "high-boot"),
    (("MMC", "I2C", "SPI", "PINCTRL", "GPIO", "CLOCK", "INTERCONNECT",
      "PMIC", "WATCHDOG", "RTC"), "high-boot"),
    (("THERMAL", "POWER"), "medium-boot"),
    (("TOUCHSCREEN", "NFC", "FINGERPRINT", "FOD", "SENSOR"), "medium"),
    (("SND", "AUDIO", "CODEC"), "medium"),
    (("CAMERA", "VSP", "JPG", "CAMSYS", "IMS", "SIPC"), "medium"),
    (("EXFAT", "HYBRIDSWAP", "ZRAM"), "low"),
]


def is_toolchain(sym: str) -> bool:
    return (sym in TOOLCHAIN_EXACT or sym.startswith(TOOLCHAIN_PREFIXES)
            or sym in AUTO_EXACT or sym.startswith(AUTO_PREFIXES))


def is_auto(sym: str) -> bool:
    return sym in AUTO_EXACT or sym.startswith(AUTO_PREFIXES)


def is_hidden(sym: str) -> bool:
    return sym in HIDDEN_EXACT


def disposition(sym: str, in_kconfig: bool | None) -> str:
    if is_toolchain(sym):
        return "toolchain"
    if in_kconfig is False:
        return "vendor-gap"  # no Kconfig in this OSS tree
    if is_hidden(sym):
        return "hidden-kconfig"
    if sym in DEFAULT_ONLY_EXACT:
        return "default-only"
    if sym in CODENAME_EXACT:
        return "test-codename"
    if sym in FEATURE_EXACT:
        return "intentional-feature"
    if is_auto(sym):
        return "auto-selected"
    return "fix-in-fragment"


def boot_impact(sym: str) -> str:
    if (is_toolchain(sym) or is_auto(sym)
            or sym in DEFAULT_ONLY_EXACT or sym in CODENAME_EXACT
            or sym in FEATURE_EXACT):
        return "toolchain"
    if is_hidden(sym):
        return "hidden-kconfig"
    for keys, impact in IMPACT_RULES:
        if any(k in sym for k in keys):
            return impact
    return "medium"


def parse_config(path: str) -> dict[str, str]:
    cfg: dict[str, str] = {}
    unset_re = re.compile(r"^# (CONFIG_[0-9A-Z_]+) is not set\s*$")
    set_re = re.compile(r"^(CONFIG_[0-9A-Z_]+)=(.*)$")
    with open(path, encoding="utf-8", errors="replace") as fh:
        for line in fh:
            line = line.rstrip("\n")
            m = unset_re.match(line)
            if m:
                cfg[m.group(1)] = UNSET
                continue
            m = set_re.match(line)
            if m:
                cfg[m.group(1)] = m.group(2).strip()
    return cfg


def enabled(cfg: dict[str, str]) -> dict[str, str]:
    return {s: v for s, v in cfg.items() if v in ("y", "m")}


def kconfig_symbols(kernel_src: str | None) -> set[str] | None:
    """All symbols defined by config/menuconfig in Kconfig* under kernel_src."""
    if not kernel_src:
        return None
    syms: set[str] = set()
    pat = re.compile(r"^(?:menu)?config\s+([0-9A-Z_]+)\s*$")
    for root, dirs, files in os.walk(kernel_src):
        dirs[:] = [d for d in dirs if d not in (".git", "Documentation")]
        for name in files:
            if not name.startswith("Kconfig"):
                continue
            try:
                with open(os.path.join(root, name), encoding="utf-8",
                          errors="replace") as fh:
                    for line in fh:
                        m = pat.match(line.strip())
                        if m:
                            syms.add("CONFIG_" + m.group(1))
            except OSError:
                continue
    return syms


def classify(stock: dict[str, str], gen: dict[str, str],
             ksyms: set[str] | None) -> dict:
    se, ge = enabled(stock), enabled(gen)
    exact = sum(1 for s, v in se.items() if ge.get(s) == v)

    def annotate(syms, vals):
        rows = []
        for s in sorted(syms):
            rows.append({
                "symbol": s,
                "stock": vals.get(("stock", s)),
                "generated": vals.get(("gen", s)),
                "in_kconfig": (s in ksyms) if ksyms is not None else None,
                "toolchain": is_toolchain(s),
                "auto_selected": is_auto(s),
                "hidden_kconfig": is_hidden(s),
                "boot_impact": boot_impact(s),
                "disposition": disposition(
                    s, (s in ksyms) if ksyms is not None else None),
            })
        return rows

    missing = [s for s in se if s not in ge]
    extra = [s for s in ge if s not in se]
    def canon(cfg, s):
        v = cfg.get(s)
        return UNSET if v is None else v

    # Absent ("# CONFIG_X is not set" omitted) and explicit "is not set"
    # both mean disabled; only compare when they actually differ.
    valdiff = [s for s in stock.keys() | gen.keys()
               if s not in missing and s not in extra
               and canon(stock, s) != canon(gen, s)]

    def vals_for(syms):
        vals = {}
        for s in syms:
            vals[("stock", s)] = stock.get(s)
            vals[("gen", s)] = gen.get(s)
        return vals

    return {
        "counts": {
            "stock_enabled": len(se), "generated_enabled": len(ge),
            "exact": exact, "missing_enabled": len(missing),
            "valdiff": len(valdiff), "extra_enabled": len(extra),
        },
        "missing_enabled": annotate(missing, vals_for(missing)),
        "valdiff": annotate(valdiff, vals_for(valdiff)),
        "extra_enabled": annotate(extra, vals_for(extra)),
    }


def make_fragment(report: dict) -> str:
    lines = [
        "# SPDX-License-Identifier: GPL-2.0",
        "# Auto-generated corrective fragment (audit_config.py --fragment).",
        "# Only Kconfig-present, non-toolchain symbols are emitted.",
        "# Missing/valdiff -> stock value; extra -> unset.",
    ]
    def emit(rows, mode):
        sel = [r for r in rows
               if r["disposition"] == "fix-in-fragment"]
        if not sel:
            return
        lines.append("")
        lines.append(f"# --- {mode} ({len(sel)}) ---")
        for r in sel:
            if mode == "unset-extra":
                lines.append(f'# {r["symbol"]} is not set')
                continue
            val = r["stock"] if r["stock"] is not None else UNSET
            if val == UNSET:
                continue  # stock disabled: no need to emit an explicit set
            lines.append(f'{r["symbol"]}={val}')
    emit(report["missing_enabled"], "set-to-stock")
    emit(report["valdiff"], "set-to-stock")
    emit(report["extra_enabled"], "unset-extra")
    return "\n".join(lines) + "\n"


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("stock", help="stock ikconfig / .config")
    ap.add_argument("gen", help="generated .config")
    ap.add_argument("--kernel-src", help="kernel tree for Kconfig presence")
    ap.add_argument("--json", help="write JSON report here")
    ap.add_argument("--fragment", help="write corrective fragment here")
    ap.add_argument("--strict", action="store_true",
                    help="exit 1 if any non-toolchain missing/valdiff/extra")
    args = ap.parse_args(argv)

    stock = parse_config(args.stock)
    gen = parse_config(args.gen)
    ksyms = kconfig_symbols(args.kernel_src)
    report = classify(stock, gen, ksyms)
    c = report["counts"]
    print(f"stock_enabled={c['stock_enabled']} generated_enabled={c['generated_enabled']} "
          f"exact={c['exact']} missing_enabled={c['missing_enabled']} "
          f"valdiff={c['valdiff']} extra_enabled={c['extra_enabled']}")
    for key in ("missing_enabled", "valdiff", "extra_enabled"):
        rows = report[key]
        absent = sum(1 for r in rows if r["in_kconfig"] is False)
        tool = sum(1 for r in rows if r["toolchain"])
        print(f"  {key}: {len(rows)} (kconfig-absent={absent}, toolchain={tool})")
        for r in rows:
            print(f"    {r['symbol']} stock={r['stock']} gen={r['generated']} "
                  f"kconfig={r['in_kconfig']} impact={r['boot_impact']} "
                  f"disposition={r['disposition']}")
    if args.json:
        with open(args.json, "w", encoding="utf-8") as fh:
            json.dump(report, fh, indent=2, sort_keys=True)
            fh.write("\n")
    if args.fragment:
        with open(args.fragment, "w", encoding="utf-8") as fh:
            fh.write(make_fragment(report))
        print(f"fragment -> {args.fragment}")
    if args.strict:
        bad = [r for k in ("missing_enabled", "valdiff", "extra_enabled")
               for r in report[k] if r["disposition"] == "fix-in-fragment"]
        return 1 if bad else 0
    return 0


if __name__ == "__main__":
    sys.exit(main())
