# 上机串口 bring-up 清单

本仓库完成的是 **源码补丁 + 主机侧验证**。没有在 OPD2513 上实际引导 macOS。下面是上机顺序。

## 0. 准备

1. 用 `scripts/apply_and_verify.sh` 确认补丁仍能打上钉扎树。
2. 在 UniXNU 设备树中加入 `boards/iceland-16gb/defconfig` 与 `unixnu/kconfig/clustered-16k4k.config`。
3. 内核 `CFLAGS_EXTRA` 增加 `-DXNU_CLUSTERED_16K_ON_4K=1 -DXNU_PMAP_TT_SLAB_4IN1=1 -DXNU_PMAP_CONT_64K=1`。
4. 保持 `CONFIG_XNU_ARM64_16K_PAGES=n`、`CONFIG_XNU_NATIVE_CS_HASH_CACHE=n`。

## 1. UEFI 内存图

1. 打印 EFI memory map，核对低段 `0x81960000..` 与高段 `0x880000000..0xbffffffff`。
2. 核对 `reserved-memory` / `no-map`：TZ、Gunyah、modem、audio `0xac000000`、Wi-Fi `0xb0000000`、splash `0xfc800000`。
3. 确认 2 MiB physmap 块若与 carveout 重叠或相邻，会走 L3 4K 拆分，而不是 SError。

## 2. Gunyah EL2

见 [gunyah-el2-tcr.md](gunyah-el2-tcr.md)。先确认 4 KiB TG，再考虑 48-bit VA。

## 3. Phase 1 → 4

1. **Phase 1**：串口看到 `PAGE_SHIFT_CONST=14`，`TCR` 仍为 4K granule，用户态 commpage 报 16K。`cs_validate_page` 走 16K CodeDirectory，无 4K hash cache。
2. **Phase 2**：确认 `FEAT_TLBIRANGE`，2 MiB 内核映射，carveout 分裂。
3. **Phase 3**：64K CONT 聚合、BBM 窗口内并发翻译错误应重试而不是 `SIGSEGV`。
4. **Phase 4**：ArmSmmu4K 对同一连续块发出 64K CONT / 2 MiB section。

任何一步出现同步异常，先回到上一阶段 defconfig，不要同时打开全部开关。
