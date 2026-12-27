# KI5m V218 `transsion_resmonitor.ko` — clean-room contract (`zvrh_resmonitor`)

Status: rewritten (GPL-2.0-only, clean-room), compiled against ZVRH ThinLTO
`Module.symvers`. Pure read-only `/proc` telemetry; no hardware writes.

## Stock evidence

| Item | Value |
|---|---|
| SHA-256 | `2c8126b9db84df9deb664eab3913ac881cba924f4d9a646ce20602172bbb5148` |
| REA evidence | `ev_48ca10789da8bd46d0182f28ae4ea22cae1e70fb703365ad45cbb40a43aebd5d` |
| modinfo author / description / license | `yafang.mao@reallytek.com` / `RLK ResourceMonitor driver` / `GPL` |
| depends / exports | none / none |
| live path | `/proc/resource_monitor/mem_info` (0444, read-only) |

Decompiled output contract (REA `show_top_mem_info`
`ev_2d5954f766fd2372e554fbfb7993d8fb633450c1e115c930617ec5777793d536`,
`get_pid_meminfo` `ev_ef5ee26020b08a4d2c560bff10c12c8a5690e12277ec746fa2d010b056caa6f7`):

```
pid_cnt is <N>
Current time is: (<MM>-<DD> <hh>:<mm>:<ss>)

==========show top mem info=============== 
Show top process mem info 
\t  PID\t  UID\t  ADJ\t            Name\t      Resident\t     Total_Vm\t      Shared
\t%5d\t%5d\t%5d\t%16s\t%15ld\t%15ld\t%15ld\n
```
`Resident`, `Total_Vm`, `Shared` are in KiB (`pages << 2`); names have spaces
replaced with `_`; rows are top 50 user processes sorted by RSS descending.

## Clean-room behavior

- Reads RSS via `get_mm_rss(mm)` under RCU + `get_task_mm()`/`mmput()`,
  `mm->total_vm`, `p->signal->oom_score_adj`, `p->cred->euid`; sorts top 50.
- `Shared` is reported as `0` because the stock vendor `mm_struct` custom
  file/shared RSS counters at `mm+0x2c0/0x2c8/0x2d8` do not exist in the
  clean OSS kernel; this is a documented read-only telemetry delta.
- No proc write handlers, no task/hardware/clock/thermal modifications.
- modinfo author/description/license/name and vermagic `5.4.254-zvrh` match
  the build contract; `__versions` CRCs agree with `Module.symvers`.
