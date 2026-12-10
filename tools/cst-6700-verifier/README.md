# CST-6700 Verifier

**Sony ILCE-6700（A6700）固件 v2.00 基线校验器** —— 判断相机上有多少字节、在哪些扇区，与官方出厂状态不一致。

**分区扫描是纯只读的**，不写闪存。
另附一项独立的 CP 参数组核对/恢复功能：它只写相机自己管理的参数组，
走相机自己的 Backup 命令，不改闪存扇区 —— 详见 [CP 参数组](#cp-参数组附加功能) 一节。

> 本项目是 [CXD90057-CST](../..) 的一个子工具。
> 校验器做**检测**，也做**回滚**。写回与撤销已在真机验证通过，默认放行；
> 但仍保留熔断开关（`_lib/channel.py: ALLOW_WRITE`），任何写操作都要求显式确认。

---

## 目的是什么（请先读这段）

**校验器的唯一目的：帮你判断相机是否偏离官方原始基线，从而方便回滚到出厂状态。**

它是一把**尺子**，不是**修复工具**。

### 它不代表什么

| 误解 | 事实 |
|---|---|
| "能恢复保修" | ❌ **不能**。设备一旦被认定经过非官方修改，保修是否有效由索尼判断，任何本地工具都改变不了这个结论 |
| "能修好已损坏的硬件" | ❌ 不能。写坏的硬件不会因为回滚而恢复 |
| "回滚后就没人看得出来" | ❌ 不能保证。售后有无其他判定手段，我们无从得知，也不做承诺 |
| "能解锁功能" | ❌ 这是校验工具，不是破解工具 |
| **"能保证把设备救回来"** | ❌ **不作任何全设备恢复承诺**。即便后续写入能力完善，也只能说"**存在恢复的机会**"，不是保证 |

换句话说：

> **本工具帮助你把状态拉回基线；它不改变、也不能改变保修、售后与责任认定。**
>
> 关于救砖：**我们能提供的是方法与可能性，不是承诺。**

---

## 它能做什么

- 把相机上与官方 v2.00 出厂状态**不同的扇区全部列出来**（精确到扇区号）
- 告诉你哪些差异来自已知的社区工具（POWERFUL / Wildcard / FireHydrant），
  以及**有没有来历不明的改动**
- 给出可复核的报告，用于排查、存档、或提交 issue

## 它不能做什么

- ❌ 分区扫描不写闪存（只读载荷，见下方「只读性证明」）
- ⚠️ **CP 参数组恢复是一项写操作**（默认关闭，需 `--yes`）；它写的是相机自管的参数组，不是闪存扇区
- ✅ 可以回滚（写回 / 撤销），但**写入前必须三态核对通过**，状态不符会拒绝写入
- ❌ 不解锁功能（这是校验工具，不是破解工具）

---

## 只读性证明（针对分区扫描）

> **本仓库只分发只读探针。** 写类载荷（`write_baseline.so` / `undo_baseline.so`）
> 不随仓库分发。
>
> CP 参数组恢复（下一节）不经过这些探针，也不写闪存扇区 —— 
> 它用的是相机自己的 Backup 命令 `0x603/0x41`，只接受该参数组的完整内容。

两个只读探针的系统调用集合（aarch64 反汇编）：

| 载荷 | 系统调用号 | `pwrite64(68)` |
|---|---|---|
| `probe_baseline_ref_*.so`（扫描） | 56,57,64,67,82 | **不存在** |
| `probe_baseline.so`（三态核对） | 56,57,64,67,82 | **不存在** |


```
56=openat  57=close  64=write  67=pread64  68=pwrite64  82=fsync
```

两个探针都是 `open("/dev/nflasha", O_RDONLY)` + `pread64`，
`O_RDWR` 与 `pwrite` 出现次数均为 **0**。

会话过程中对相机服务层 `file 0` / `file 2` 的写入是**内存缓冲区**，不是闪存；
每次结束都会用执行前的备份还原，并回读校验。

---

## 快速开始

### 打包版（不装 Python 也能用）

`build.ps1` 只产出**一个** exe，界面与命令行共用：

```powershell
.\dist\CST-6700-Verifier.exe                      # 不带参数 → 图形界面
.\dist\CST-6700-Verifier.exe --check              # 带参数   → 命令行
.\dist\CST-6700-Verifier.exe --cp-status          # 核对 CP 参数组
.\dist\CST-6700-Verifier.exe --cp-restore --yes   # 写回出厂值
```

判断规则：**参数里只要有以 `-` 开头的项就走命令行**，否则开界面。
界面启动后会自动隐藏控制台窗口。

> 命令行走 Windows 控制台默认编码（GBK），中文正常显示；
> `✅` 一类符号会显示为 `?`，不影响功能。

### 方式一：直接用发行版

1. 下载 `CST-6700-Toolkit.exe`
2. 相机正常开机 → USB 连 PC → 确认设备管理器出现 `054C:0E76`
3. 双击 exe → 「基线扫描」→ 点「跑下一批」
4. **每跑完一批，拔插一次 USB**，再点「跑下一批」（共 5 批）
5. 点「生成报告」查看差异清单

### 方式二：命令行

```bash
python verify_scan.py --check      # 先确认资源齐全（不连相机）
python verify_scan.py --next       # 跑一批（拔插一次跑一批）
python verify_scan.py --status     # 看进度
python verify_scan.py --report     # 出清单
```

### 自检（不连相机也能跑）

```bash
python ui/app.py --selftest     # 资源/环境自检
python ui/app.py --authcheck    # 认证链路自检（需连相机）
```

---

## 为什么必须"一次插拔一条命令"

相机的认证挑战**每次 USB 枚举只能使用一次**。跑完一个载荷后设备停在服务模式（`0x0336`），
必须重新枚举才能再次认证。所以扫描被切成 5 批，每批之间要拔插一次。

这不是缺陷，是设备协议约束。

---

## 基线是怎么来的

校验的参照物是**官方 v2.00 更新包**里的分区镜像，不是任何第三方的猜测：

```
官方 CDN 原包
  MD5 = 92cefb207c53e3ac3f00ee8b3bdb8bd2   ← 与上游记录的 ETag 一致
    ↓ 解包（FDAT）
分区镜像 0700_part_image/dev/nflasha15 · nflasha5
    ↓ AES-XTS 加密（tweak = 绝对扇区号，与设备一致）
基线密文
    ↓ CRC32
探针内嵌参考表
```

覆盖完整性（所有字段所在扇区）：

| 分区 | 起始扇区 | 官方镜像大小 | 覆盖扇区 | 跳过 |
|---|---|---:|---:|---:|
| nflasha15 | `0x1BE000` | 673,741,824 B | 159 | **0** |
| nflasha5 | `0x041800` | 248,637,568 B | 154 | **0** |
| **合计** | | | **313** | **0** |

**正确性反证**：若基线有误（来源/密钥/偏移任一错），扫描会呈现接近 100% 的不匹配。
实测 313 个扇区中 **233 个精确吻合**，只有 80 个真实差异 —— 这只在基线完全正确时成立。

---

## CP 参数组（附加功能）

除了分区基线扫描，本工具还能核对/恢复相机上的一对 **CP 参数组** ——
它们是 FL23 / Creative Look 一类功能的状态位：

| unit | key | 大小 | 出厂 sha256 |
|---|---|---:|---|
| unit0 | `0x02A40001` | 8,192 B | `91d5e040…c066c` |
| unit1 | `0x02A4000D` | 28,672 B | `64ceb9aa…9b209` |

**本仓库不含任何厂商字节内容。** 恢复方式是：读出你自己设备上的块，
用随包附带的**修正表**（`res/cp/cp_units.json`，仅 28 字节偏移与出厂值）把偏差改回出厂值，
再写回 —— 改完立刻回读，哈希不等于出厂值就自动回滚。

**界面入口**：侧栏「CP 参数组」页 —— 只读核对 / 导出当前值 / 恢复出厂值。
恢复按钮受熔断开关约束（`ALLOW_WRITE` 为 `False` 时自动置灰）。

```bash
python verify_scan.py --cp-status          # 只读核对
python verify_scan.py --cp-dump            # 只读导出
python verify_scan.py --cp-restore         # 预演，只列出要改什么
python verify_scan.py --cp-restore --yes   # 真正写回出厂值
```

**为什么需要**：第三方工具做过「恢复出厂外观」后，unit0 可能停在
**既不是出厂、也不是已安装**的第三种状态，之后所有功能安装都会被预检拒绝
（`FL23 CP parameter content does not match a verified version`）。
本功能把它拉回出厂值。

**安全设计**：默认只读；写前自动备份原块到 `_data/cp_backup/`；
写完立刻回读比对，不符**自动写回原块**并中止。
写入走相机自己的 Backup 命令（`0x603/0x41`），不是 raw flash。

> 恢复后请**正常关机再开机**，再跑一次 `--cp-status` 复验持久化。

---
## 输出示例

```
════════ 基线差异报告 ════════
参考：官方 v2.00 包 0700_part_image
合计差异扇区：80 个

── nflasha15（33 个）──
  0x226A9C  0x226A9D  0x22AD87  0x22AD8B  0x22AD8F
  ...

── nflasha5（47 个）──
  0x049E22  0x0541C6  ...
```

报告同时写入 `_data/scan_report.md`。

---

## 已知限制

| 项 | 说明 |
|---|---|
| 范围 | 只覆盖**已知功能字段**所在的 313 个扇区，不是全盘扫描 |
| 连续运行 | 每批之间需要拔插 USB；自动等待回 MSC 的逻辑未经真机验证 |
| 回滚 | 写回与撤销**已放行**（`_lib/channel.py: ALLOW_WRITE = True`）；改回 False 即熔断 |
| 工具归属 | 字段模型来自公开的 POWERFUL / Wildcard / FireHydrant 数据，可能随其版本变化 |
| 固件版本 | 仅 v2.00 |

---

## 目录结构

```
cst-6700-verifier/
├── verify_scan.py            命令行入口
├── build.ps1                 PyInstaller 打包脚本
├── _lib/                     纯逻辑库（无 Qt 依赖）
│   ├── paths.py              路径与常量
│   ├── channel.py            相机通道（认证/mount/读写/自动还原）
│   ├── scan.py               分批扫描、可续跑
│   ├── ledger.py             变更台账
│   ├── verify.py             AP（appFw.so）字节级校验
│   └── vendor/a6700_unlock/  相机 SDK（MIT，见 third_party/）
├── ui/                       PySide6 界面
│   ├── app.py
│   └── assets/               图标与头像
├── res/
│   ├── probes/ payloads/     只读探针
│   ├── baseline_ref_plan.json 扫描计划
│   └── cp/                   CP 参数组出厂块（unit0 / unit1）
└── third_party/              第三方许可
```

---

## 依赖

| 组件 | 版本 | 用途 |
|---|---|---|
| Python | 3.11+ | 运行 |
| [`pyusb`](https://github.com/pyusb/pyusb) | 1.2+ | USB 通信 |
| [`libusb-package`](https://github.com/vpelletier/libusb-package) | — | 自带 libusb DLL |
| [`pycryptodome`](https://www.pycryptodome.org/) | — | AES-XTS |
| [`PySide6`](https://doc.qt.io/qtforpython-6/) | 6.5+ | 可选，仅界面需要 |

**系统前置**：Windows 下相机需要已绑定 WinUSB / libusb 驱动。
若设备管理器里相机显示为普通 MTP 设备，需先用其他工具（如 POWERFUL）完成一次驱动绑定。
本仓库不分发驱动安装器。

安装：

```bash
pip install pyusb libusb-package pycryptodome PySide6-Essentials
```

---

## 安全须知

1. **一次插拔一条命令** —— 连续投递会卡在服务模式
2. 只读扫描最坏结果是"读取失败"，不会损坏相机
   （CP 恢复是唯一写操作，默认关闭，且写前自动备份、写后回读校验）
3. 若载荷超时无返回，**拔插后重试**，不要在原位重复投递
4. 若你把 `ALLOW_WRITE` 改回 `False`，界面里回滚按钮会变灰 —— 那是熔断生效，不是 bug

---

## 许可

- 本项目：**MIT**（见仓库根 LICENSE）
- `_lib/vendor/a6700_unlock/`：**MIT**，Copyright (c) 2026 A7C II FL2/FL3 preview contributors
  详见 `third_party/a6700_unlock-MIT.txt`

---

## 相关文档

| 文档 | 内容 |
|---|---|
| [RELEASE-v1.1.0.md](RELEASE-v1.1.0.md) | **v1.1.0 发布说明（CP 参数组 + 写操作放行）** |
| [RELEASE-v1.0.0.md](RELEASE-v1.0.0.md) | v1.0.0 发布说明 |

| 文档 | 内容 |
|---|---|
| [`docs/116`](../../docs/116-toolkit-delivery-and-baseline-verification.md) | 交付内容、基线可复核验证、打包踩坑 8 条 |
| [`docs/114`](../../docs/114-self-service-baseline-restore.md) | 第三方自助恢复流程 |
| [`docs/111`](../../docs/111-comparison-based-modification-architecture.md) | 字段模型与探测原语架构 |
| [`docs/106`](../../docs/106-RULESET-2026-12-08.md) | MSC 时序规则集（M1–M17） |
