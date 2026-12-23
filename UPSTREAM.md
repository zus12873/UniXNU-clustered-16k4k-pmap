# 上游钉扎

本仓库不内置 XNU / UniXNU 源码。验证脚本把上游浅克隆到 `/tmp/unixnu-study`。

| 仓库 | URL | 分支/标签 | Commit |
| --- | --- | --- | --- |
| UniXNU | https://github.com/UniXNU/UniXNU | `main` | `6a8a3639b16b2bae452034e3701b03d8d9a4b111` |
| UniXNU-iceland 16 GB | https://github.com/zhangxucheng018/UniXNU-iceland | `main` | `ed9dc17c91cfc994d755c8bc76c2de70aed3c20d` |
| UniXNU-iceland 12 GB | https://github.com/KMUIPRO/UniXNU-iceland | `main` | `541e892903f6f54b3ddadb331697264b7bbb3964` |
| UniXNU-iceland Pad 4 | https://github.com/mzakamin-hub/UniXNU-iceland | `main` | `a059578f57184e72fe992dbdf2b254c8130eb44b` |
| SM8850 SoC feed | https://github.com/KMUIPRO/UniXNU-sm8850-common | `main` | `6eb6d2e5fa6d14778b44339929d28471a51eef1b` |
| Apple XNU | https://github.com/apple-oss-distributions/xnu | `xnu-12377.121.6` | `ac9718fb1af618d5ce8678d0dc6e8a58f252216f` |
| ArmSmmu4K | https://github.com/UniXNU/ArmSmmu4K | `main` | `caa70b01196ddc4c19f464076478aece48e1e389` |

macOS 27.3 profile 把 XNU 钉在 `xnu_revision = ac9718fb1af618d5ce8678d0dc6e8a58f252216f`（`xnu-12377.121.6`）。iceland 16 GB 仓库的 `unixnu.lock` 使用同一 XNU commit。

## 基线补丁顺序

与 `board.toml` 一致：

1. `UniXNU/profiles/arch/arm64e/patches/xnu/series`
2. `KMUIPRO/UniXNU-sm8850-common/patches/xnu-12377/series`
3. `UniXNU/profiles/os/macos-27.3-26C5035r/patches/xnu/series`
4. `zhangxucheng018/UniXNU-iceland/patches/xnu-12377/series`

当前 UniXNU HEAD 上有两处 iceland 16 GB 补丁上下文漂移，验证脚本按下面方式处理，并写进文档：

- `iceland-4k-39bit-va.patch`：UniXNU `arm64-bcm2837-16k-option.patch` 在 `pmap_bootstrap` 插入了 `bcm2837_16k_kernel_pt_attr`。仓库提供重定基副本 `patches/baseline/iceland-4k-39bit-va-on-unixnu-head.patch`。
- `iceland-arm64e-ptmf-workloop.patch`：16 GB 仓库仍按旧 `controlG` 上下文；KMUIPRO 12 GB 仓库已按 UniXNU `arm64e-workloop-active-eventsource.patch` 前移。验证时使用 KMUIPRO 的前移版本。
- `iceland-wifi-association-event.patch`：内容已由 UniXNU `native-wifi-association-event.patch` 应用，跳过重复补丁。

`zhangxucheng018/UniXNU-iceland/feeds.toml` 仍指向未公开的本地 `../UniXNU-sm8850-common`（注释中的 `8ac73efc`）。公开可克隆的 SoC 系列来自 KMUIPRO 重建树。
