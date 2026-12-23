# 补丁与真实源文件对照

所有 XNU 补丁都打在 **xnu-12377.121.6 + UniXNU/SM8850/iceland 基线** 之后。

## Phase 1 — `0001-phase1-clustered-16k-on-4k.patch`

| 文件 | 作用 |
| --- | --- |
| `pexpert/pexpert/arm64/BCM2837.h` | `VM_PAGE_SHIFT=14` / `HW_PAGE_SHIFT=12`，禁止与 native 16K TCR 同时打开 |
| `osfmk/arm/arm_init.c` | `PAGE_SHIFT_CONST=14`，32-bit 用户页也报 16K |
| `bsd/kern/mach_loader.c` | 恢复 16K `vm_map` 对齐 |
| `osfmk/arm/commpage/commpage.c` | commpage 64-bit 用户页大小回到 16K |
| `osfmk/vm/vm_shared_region*.{c,h}` | dyld Shared Cache 走 16K 路径 |
| `osfmk/ipc/mach_kernelrpc.c` | dyld 16K image alignment 检查改为 14 |
| `osfmk/arm64/proc_reg.h` | 保持 4K TG；记录 48-bit VA 未默认打开的原因 |
| `osfmk/arm64/start.s` | 注明 clustered 仍使用 `TCR_EL1_BOOT` 4K granule |
| `osfmk/arm/pmap/pmap_pt_geometry.h` | 引入 clustered 几何头 |
| `osfmk/arm/pmap/pmap.c` | 16K VA / `base_idx % 4 == 0` 断言；声明 `pmap_enter_4k_io` |
| `osfmk/arm/pmap/pmap_clustered.{c,h}` | 4×4K 辅助、IO 映射、slab/TLBI/BBM 实现 |
| `osfmk/conf/files.arm64` | 编译 `pmap_clustered.c` |
| `makedefs/MakeInc.def` | 把 clustered 宏传给汇编 |
| `bsd/kern/ubc_subr.c` | 标明 clustered 关闭 4K CS hash cache |

XNU 在 `PAGE_SHIFT=14` 且 `ARM_PGSHIFT=12` 时已有 `PAGE_RATIO=4`，`pmap_enter_options_internal` / `pmap_remove_range_options` / `pmap_protect_options` 按 4 个硬件 PTE 步进。

## Phase 2 — `0002-phase2-slab-tlbi-carveout.patch`

| 文件 | 作用 |
| --- | --- |
| `osfmk/arm/pmap/pmap.c` | `pmap_find_pa_internal` 保留 4K 子页偏移 |
| `osfmk/arm64/arm_vm_init.c` | iceland carveout 校验 |
| `osfmk/arm64/tlb.h` | 引入 `clustered_tlbi.h` |

4-in-1 slab、`TLBI RVAE1IS` 编码、2 MiB/carveout 拆分逻辑在 `pmap_clustered.c`。

## Phase 3 — `0003-phase3-bbm-fault-retry.patch`

| 文件 | 作用 |
| --- | --- |
| `osfmk/arm64/sleh.c` | BBM 窗口内用户翻译错误直接返回重试 |
| `osfmk/vm/vm_fault.c` | `vm_fault` 快速路径同样重试 |

CONT 聚合、BBM 状态机、64K 优先池接口在 `pmap_clustered.c`。

## ArmSmmu4K

`patches/armsmmu4k/0001-clustered-16k-contig-from-cpu-blocks.patch` 修改真实 `ArmSmmu4KLive.c` 的 `can_l3_contig()`。
