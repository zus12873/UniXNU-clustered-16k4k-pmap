# 验证记录

日期：2026-12-23。环境：Cloud Agent Linux VM。XNU 源码只存在于 `/tmp`，未提交进本仓库。

## `git apply`

`scripts/apply_and_verify.sh` 在钉扎树上执行：

- UniXNU arm64e 系列：90 个补丁，全部 `git apply --check` 通过
- SM8850 SoC 系列：2 个补丁通过
- macOS 27.3 系列：81 个补丁通过
- iceland 16 GB 系列：按 `UPSTREAM.md` 的三处基线修正后全部通过
- 本仓库 Phase 1–3：3 个补丁 `git apply --check` 与 `git apply` 均通过，无 fuzz

ArmSmmu4K 补丁在 `UniXNU/ArmSmmu4K@caa70b01` 上 `git apply --check` 通过。

## 主机测试

```
cc -Wall -Wextra -Werror -O2 -std=c11
PASS clustered PMAP host tests
```

覆盖：`TLBI RVAE1IS` 16K/64K/2MiB 精确范围（2MiB 使用 SCALE=1 NUM=7，不会扩成 8MiB）、4-in-1 slab、16K/64K 对齐、BBM 屏障顺序、carveout 2MiB 拆分。

## 基准

16 GB 模型：

- 4-in-1 TT slab 相对“每个 4K 表占用一个 16K VM 页”节省 **75%**
- 16K 范围 TLBI 相对逐 4K `vae1is` 节省 **75%**
- `pv_head` 保持 1,048,576 个 16K 项

两项都高于任务要求的 60%。

## 未做的验证

- 没有用 Apple/UniXNU 交叉工具链完整编译 `mach_kernel`
- 没有在 OPD2513 上引导
- 48-bit `T0SZ=16`/`T1SZ=16` 未默认启用，见 `docs/gunyah-el2-tcr.md`
