# Gunyah EL2 与 TCR_EL1 检查清单

iceland 实机由 Gunyah EL2 接管。DarwinBoot 交接日志显示 `CurrentEL=1`。

## 已确认的板级约束

- SM8850P / Oryon V3：**仅 4 KiB stage-1 granule**。`CONFIG_XNU_ARM64_16K_PAGES=y` 会编程 16 KiB TG，本板不可用。
- iceland 现有补丁 `iceland-4k-39bit-va.patch` 使用：
  - 内核 `T1SZ_BOOT=25`（39-bit）
  - 用户 `T0SZ_USER=17`（47-bit）
  - 4 KiB `TG0=0` / `TG1=2`
- Gunyah 会拦截对 `apps-smmu@15000000` 全局寄存器的直接写。CPU PMAP 改动不得假设可以重编程 SMMU 全局状态。

## Clustered 模式保持的 TCR 字段

| 字段 | 值 | 原因 |
| --- | --- | --- |
| TG0 | `0b00`（4 KiB） | 硬件 granule |
| TG1 | `0b10`（4 KiB） | 硬件 granule |
| T0SZ_USER | 17 | 与现有 iceland 47-bit 用户 VA / start.s L1 根表兼容 |
| T1SZ_BOOT | 25 | 与现有 iceland 39-bit 内核 VA 兼容 |

用户任务书中的 48-bit `T0SZ=16` / `T1SZ=16` **没有**在本系列默认打开。原因：

1. 4 KiB granule 下 48-bit 翻译从 **L0** 开始，而 iceland `start.s` 目前按 L1 根表建立 bootstrap 映射。
2. 必须先在 EL1 读取 Gunyah 允许的 `TCR_EL1` 回读值，确认 EL2 没有把 T0SZ/T1SZ 钳位到 25/17。

## 上机串口检查

1. 在 EL1 打印 `ID_AA64MMFR0_EL1.TGran4` / `TGran16`。预期 TGran16 不可用。
2. 打印 `TCR_EL1` 的 TG0/TG1/T0SZ/T1SZ，确认仍是 4 KiB granule。
3. 打印 `ID_AA64ISAR0_EL1.TLB`。若 `< 2`，`pmap_tlbi_range` 回退到 `tlbi vae1is` 循环。
4. 若后续要试 48-bit VA，先单步 `start.s` 的 TCR 写入，确认 Gunyah 没有注入 UNDEFINED / 改写 TCR。
