# UniXNU Clustered 16K-on-4K PMAP

面向 **OnePlus Pad 3 Pro**（`OPD2513` / `iceland`，Qualcomm **SM8850P / Oryon V3**，**16 GB RAM**）在 **macOS 27.3（26C5035r，arm64e）**、原生 EL1 上的 **Clustered 16K-on-4K PMAP** 补丁与集成仓库。

本仓库**不内置** XNU 源码。所有补丁都针对真实上游树生成，并用 `git apply --check` 在钉扎的 `xnu-12377.121.6` 上验证。

## 为什么需要 Clustered 16K-on-4K

- Apple macOS 用户态 ABI、commpage、`mach_loader`、dyld Shared Cache、CodeDirectory 都以 **16 KiB** 页为契约。
- iceland 实机 `TTBR1` 探测表明 SM8850P **只实现 4 KiB** stage-1 granule；Gunyah EL2 也不允许按 `sheng` 的方式打开 native 16K TCR。
- 现有 iceland 路径是完整 4K ABI（`PAGE_SHIFT=12` + `CONFIG_XNU_NATIVE_CS_HASH_CACHE=y`）。本系列把 **逻辑页恢复为 16K**，同时让 MMU 继续走 **4K L3 PTE**（每个 16K VM 页对应 4 个硬件 PTE，`PAGE_RATIO=4`）。

这与 UniXNU 默认的 “native 16K CPU + 4K GPU SMMU” 不同：CPU MMU 本身仍是 4K granule。

## 上游钉扎

详见 [UPSTREAM.md](UPSTREAM.md) 与 [manifest.json](manifest.json)。

| 组件 | Commit |
| --- | --- |
| UniXNU `main` | `6a8a3639b16b2bae452034e3701b03d8d9a4b111` |
| UniXNU-iceland 16 GB | `ed9dc17c91cfc994d755c8bc76c2de70aed3c20d` |
| XNU `xnu-12377.121.6` | `ac9718fb1af618d5ce8678d0dc6e8a58f252216f` |
| ArmSmmu4K | `caa70b01196ddc4c19f464076478aece48e1e389` |
| SM8850 SoC（公开重建） | `6eb6d2e5fa6d14778b44339929d28471a51eef1b` |

## 补丁

应用顺序：UniXNU arch → SM8850 soc → macOS 27.3 os → iceland device → 本仓库 `patches/xnu-12377/series`。

| 补丁 | 阶段 |
| --- | --- |
| `0001-phase1-clustered-16k-on-4k.patch` | 16K VM / 4K HW 解耦、ABI、TCR 4K granule、pmap 断言、`pmap_enter_4k_io` |
| `0002-phase2-slab-tlbi-carveout.patch` | find_pa、carveout 校验、TLBI 头 |
| `0003-phase3-bbm-fault-retry.patch` | BBM 窗口内 `sleh` / `vm_fault` 重试 |

逐文件说明见 [docs/patches.md](docs/patches.md)。

Phase 2/3 的 slab、`TLBI RVAE1IS`、CONT、BBM、carveout 拆分实现位于补丁新增的 `osfmk/arm/pmap/pmap_clustered.c`。

## 如何验证

```sh
./scripts/apply_and_verify.sh
make test bench
```

脚本会把上游克隆到 `/tmp/unixnu-study`（可用 `UNIXNU_STUDY` 覆盖），应用基线与本系列，并运行主机测试。

2026-12-23 在本 VM 上的结果见 [docs/verification.md](docs/verification.md)：

- 基线 + 本系列 `git apply --check` / `git apply`：**0 失败，0 fuzz**
- 主机测试 `-Wall -Wextra -Werror`：**全部通过**
- 16 GB 模型：4-in-1 表内存与 16K 范围 TLBI 均减少 **75%**

## 如何接入 UniXNU 构建

1. 按 iceland 现有流程准备 `xnu-12377` 工作树。
2. 在设备 defconfig 叠加 `boards/iceland-16gb/defconfig`。
3. 把 `unixnu/kconfig/clustered-16k4k.config` 并入配置片段。
4. 保证编译宏：
   - `XNU_CLUSTERED_16K_ON_4K=1`
   - `XNU_ARM64_16K_PAGES=0`
   - `XNU_NATIVE_CS_HASH_CACHE=0`
5. 将 `patches/xnu-12377/series` 追加到 `board.toml` 的 `patch_series`。
6. 如需 GPU/存储 SMMU 连续块，再对 `ArmSmmu4K` 应用 `patches/armsmmu4k/`。

上机顺序见 [docs/bring-up.md](docs/bring-up.md)。Gunyah / TCR 限制见 [docs/gunyah-el2-tcr.md](docs/gunyah-el2-tcr.md)。

## 诚实边界

- **已验证**：真实上游 SHA、真实文件上下文、`git apply`、主机算法测试与基准。
- **未验证**：完整 `mach_kernel` 交叉编译、OPD2513 实机引导、Gunyah 对更宽 TCR 的回读。
- 任务书中的 48-bit `T0SZ=16` / `T1SZ=16` **没有默认打开**。iceland `start.s` 目前建立的是 L1 根表；4K granule 的 48-bit 翻译从 L0 开始，必须先做 EL2/TCR 实测。
- `pmap_enter_4k_io` 目前完成参数、kernel VA、CONT 禁止与 `io_4k_mask` 记账；把它接到真实 L3 walk 仍需上机前的 pmap 联调。
- 16 GB iceland 的 `feeds.toml` 指向未公开 SoC 树；本仓库使用可克隆的 KMUIPRO SM8850 重建系列作为 SoC 基线，并在文档中写明。

## 目录

```
patches/xnu-12377/     对基线 xnu-12377 的有序补丁
patches/baseline/      为当前 UniXNU HEAD 重定基的 iceland 补丁
patches/armsmmu4k/     ArmSmmu4K 集成补丁
boards/iceland-16gb/   16 GB overlay defconfig
unixnu/kconfig/        UniXNU 配置片段
scripts/               应用、生成、验证
tests/ benchmarks/     主机 C 测试
docs/                  补丁对照、验证、bring-up
src/xnu/               新增内核文件的生成源（不是完整 XNU）
```
