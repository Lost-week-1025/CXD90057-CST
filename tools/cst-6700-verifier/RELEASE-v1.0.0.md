# CST-6700 Verifier v1.0.0

**A6700（ILCE-6700，固件 v2.00）基线校验器** —— 判断相机上有多少字节、在哪些扇区，与官方出厂状态不一致。

纯只读。不写闪存，不改相机。

---

## 它能做什么

- 列出相机上与官方 v2.00 出厂状态**不同的所有扇区**（精确到扇区号）
- 告诉你这些差异来自哪个已知工具（POWERFUL / FireHydrant / Project-Wildcard），
  以及**有没有来历不明的改动**
- 给出可复核的报告，便于存档、排查或提交反馈

## 它不能做什么

- ❌ 不写闪存（只读，见下方证明）
- ❌ 不回滚（写回链路未验证，代码层面已锁定）
- ❌ 不解锁任何功能
- ❌ **不作全设备恢复承诺** —— 即便后续能力完善，也只能说「存在机会」，不是保证
- ❌ 不能恢复保修 —— 设备是否被认定非官方修改由索尼判断，本工具改变不了

---

## 怎么用

1. 相机正常开机，USB 连电脑
2. 运行 `CST-6700-Verifier.exe`（或 `python ui/app.py`）
3. 点「跑下一批」→ **拔插一次 USB** → 再点「跑下一批」（共 5 批）
4. 全部完成后点「生成报告」

命令行等价：

```bash
python verify_scan.py --check     # 先自检资源，不连相机
python verify_scan.py --next      # 跑一批（拔插一次跑一批）
python verify_scan.py --status    # 看进度
python verify_scan.py --report    # 出清单
```

> **为什么必须一次插拔跑一批**：相机的认证挑战每次 USB 枚举只能用一次。
> 跑完一个载荷后设备停在服务模式，必须重新枚举才能再次认证。这是协议约束，不是 bug。

---

## 只读性证明

三个探针的系统调用集合（aarch64 反汇编）：

| 载荷 | 系统调用 | `pwrite64(68)` |
|---|---|---|
| `probe_baseline_ref_*.so`（扫描） | 56,57,64,67,82 | **不存在** |
| `probe_baseline.so`（三态核对） | 56,57,64,67,82 | **不存在** |

```
56=openat  57=close  64=write  67=pread64  68=pwrite64  82=fsync
```

源码里 `O_RDWR` 与 `pwrite` 出现次数均为 **0**，源码随发行包提供，可自行复核。
会话过程中对相机服务层 `file 0/2` 的写入是**内存缓冲区**，不是闪存；
每次结束都会用执行前的备份还原并回读校验。

---

## 基线是怎么来的

参照物是**官方 v2.00 更新包**，不是任何第三方的猜测：

```
官方包 BODYDATA.DAT  MD5 = 92cefb207c53e3ac3f00ee8b3bdb8bd2
  → 解包 FDAT → 分区镜像 nflasha15 / nflasha5
  → AES-XTS 加密（tweak = 绝对扇区号）
  → CRC32 → 探针内嵌参考表
```

覆盖：**313 个字段扇区，0 跳过**（全部落在官方镜像范围内）。
正确性反证：若基线有误，扫描会接近 100% 不匹配；实测 313 个中 **233 个精确吻合**。

---

## 已知限制

| 项 | 说明 |
|---|---|
| 范围 | 只覆盖已知功能字段所在的 313 个扇区，**不是全盘扫描** |
| 连续运行 | 每批之间需拔插 USB；自动等待可能失效，拔插后重试即可 |
| 回滚 | 写回与撤销**已锁定**（`_lib/channel.py: ALLOW_WRITE = False`） |
| 固件版本 | 仅 v2.00 |
| 驱动前置 | Windows 下相机需已绑定 WinUSB / libusb 驱动；本包不分发驱动安装器 |

---

## 环境

- Windows x64
- Python 3.11+（源码运行）：`pyusb`、`libusb-package`、`pycryptodome`、`PySide6-Essentials`
- 发行版 exe 免安装 Python

---

## 许可

**MIT**。第三方组件保留原许可，详见 `third_party/`。

---

## 相关文档

| 文档 | 内容 |
|---|---|
| [README.md](README.md) | 完整说明 |
| [src/payloads/README.md](src/payloads/README.md) | 探针源码与构建方法 |
| [../../docs/116](../../docs/116-toolkit-delivery-and-baseline-verification.md) | 交付与基线可复核验证 |
| [../../docs/114](../../docs/114-self-service-baseline-restore.md) | 第三方自助流程 |

---

> 本工具帮助你把状态看清楚；它**不改变、也不能改变**保修、售后与责任认定。
> 关于救砖：我们提供的是**方法与可能性**，不是承诺。
