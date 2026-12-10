# CXD90057-CST

**CRC-Shell-Check** — 索尼 BIONZ XR（`CXD90057`）相机固件「壳」机制探讨。

目标机：Sony ILCE-6700（A6700），固件 **2.00**。

本仓库只做一件事：**把固件外层的封装、校验、加密机制讲清楚，并给出可离线复现的验证器**。
它不包含固件本体，不提供刷机步骤，也不试图绕过 RSA 私钥。

> ⚠️ **免责声明 / Disclaimer**
>
> 本仓库是**逆向研究记录**，不是固件修改工具，也不是维修服务。
>
> - **不含**索尼固件、解密后的分区镜像、私钥或任何刷写工具
> - **不提供**刷机、降级或解锁任何相机的操作指引
> - 所有结论来自**对官方更新包的离线分析**与**对设备的只读查询**
> - 任何修改尝试都有变砖与失去保修的真实风险，作者不为此类后果承担责任
> - **不作任何全设备恢复承诺**：救砖能力只能提供方法与可能性，不保证成功
> - 商标与固件版权归索尼集团所有
>
> This repository is a **reverse-engineering research record**, not a firmware
> modification tool and not a repair service. It contains no Sony firmware,
> no decrypted partition images, no private keys, and no flashing tools. It
> does not provide instructions to flash, downgrade, or unlock any camera.
> All observations come from offline analysis of officially distributed
> update packages and from read-only device queries. Any modification attempt
> carries a real risk of bricking the device; the authors assume no liability.
> Trademarks and firmware copyrights belong to Sony Group Corporation.

---

## 文档导航 / Documentation

| 文档 | 内容 |
|---|---|
| [docs/01-container.md](docs/01-container.md) | UFU 容器与记录链 |
| [docs/02-crypto.md](docs/02-crypto.md) | 第四代 AesCbcCrypter |
| [docs/03-integrity.md](docs/03-integrity.md) | 三层校验（L1/L2/L3） |
| [docs/04-rescue-plan.md](docs/04-rescue-plan.md) | 救砖分级 R0–R4 |
| [docs/05-cxd90045-vs-cxd90057.md](docs/05-cxd90045-vs-cxd90057.md) | 两代机制演进 |
| [docs/06-rescue-and-ei.md](docs/06-rescue-and-ei.md) | fastboot 回滚思路、EI 补丁表 |
| [docs/07-platform-crossvalidation.md](docs/07-platform-crossvalidation.md) | 三平台对照（CXD90045 / CXD90057 / FX30 BK4） |
| [docs/08-rollback-and-ei-rampatch.md](docs/08-rollback-and-ei-rampatch.md) | 回滚阶梯、EI 的 RAM 补丁路径 |
| [docs/09-ap-mechanism.md](docs/09-ap-mechanism.md) | AP 机制、Powerful 实证、机型差异 |
| [docs/71-v201-shell-build-and-verify.md](docs/71-v201-shell-build-and-verify.md) | **v2.01 外壳重打包实测**（含真机「发现新版本」现象） |
| [docs/100-route-a-failed-ram-overlay.md](docs/100-route-a-failed-ram-overlay.md) | Route A 失败复盘（RAM overlay） |
| [docs/104-appfw-emmc-vs-stock-diff.md](docs/104-appfw-emmc-vs-stock-diff.md) | 设备 appFw 与官方 stock 的逐字节差异 |
| [docs/106-RULESET-2026-12-08.md](docs/106-RULESET-2026-12-08.md) | **MSC 时序规则集 M1–M17**（操作前必读） |
| [docs/118-payload-delivery-ruleset.md](docs/118-payload-delivery-ruleset.md) | **载荷发送规则集**（7 步流程 / 红线 / 异常对照） |
| [docs/111-comparison-based-modification-architecture.md](docs/111-comparison-based-modification-architecture.md) | 字段模型与探测原语（四层架构） |
| [docs/116-toolkit-delivery-and-baseline-verification.md](docs/116-toolkit-delivery-and-baseline-verification.md) | **校验器交付与基线可复核验证** |
| [tools/cst-6700-verifier/](tools/cst-6700-verifier/) | **基线校验器**（检测 + 回滚，独立子项目，含 README） |
| [docs/evidence/](docs/evidence/) | 真机验证照片与说明 |
| [HANDOFF.md](HANDOFF.md) | 项目交接记录（含未完成事项） |
| [GITHUB_RELEASE_PLAN.md](GITHUB_RELEASE_PLAN.md) | 本仓库的开源发布方案 |

---

## 结论摘要

| 层 | 机制 | 能否离线重算 |
|---|---|---|
| L0 | `UFU` 容器 / 记录链（DATV·PROV·UDID·FDAT·DEND） | 解析 ✅ |
| L1 | `DEND` 记录里的 **zlib CRC-32**，覆盖 `[0, N-12)`，大端 | **✅ 实测命中** |
| L2 | tar 内 `NN01_*_sum/*.sum` 文本清单，逐文件 CRC-32 | **✅ 88/88** |
| L3 | 每 1024 B 块的 `Σ(511 × u16le) & 0xFFFF` | **✅ bad=0** |
| — | **RSA-2048 签名**（PKCS#1 v1.5 / SHA-256，覆盖整个 FDAT 载荷） | ❌ 需公钥 |

**A6700 v2.00 实测**：

```
文件大小       1,024,017,848
FDAT 载荷      1,024,017,680  = 1,000,017 × 1024 + 272
L1 DEND        0xEABB5F09 == 0xEABB5F09        PASS
L3 帧          1,000,017 帧, bad=0, endflag=1  PASS
Header CRC32   0x5D0B3237 == 0x5D0B3237        PASS
L2 .sum        9 清单 / 88 条目 / 88 通过       PASS
版本           v2.00 (versionMajor=0x02, versionMinor=0x00)
机型码         model = 0x20030001
```

### 最重要的一条

**「识别」和「执行」是两个独立阶段，信任边界不同：**

- **识别**（菜单提示"发现新版本"）由 `appFw.so` 在正常运行环境完成 → **不验签名**（已实机确认）
- **执行**（点「执行」后）在 `nflasha1` 更新环境 → **验 RSA-2048**（文献确认）

所以：**"能弹出更新提示" ≠ "能刷进去"**。这一点在社区讨论里经常被混为一谈。

### 真机验证（2026-11-17 16:20）

把改动版 `BODYDATA.DAT` 放 SD 卡根目录，A6700（当前 2.00）开机后菜单弹出：

> **机身更新 / 更新? 2.00 → 2.01**

![真机识别](docs/evidence/a6700-v201-identified-on-camera.jpg)

**仅拍摄此屏，未点击「执行」。** 这是「识别层不验 RSA」的直接证据。
详见 [docs/evidence/README.md](docs/evidence/README.md)。

### v2.00 → v2.01 重打包实测（2026-11-17）

**目的**：做一份「版本标签是 2.01、内部文件仍是 2.00」的包，用来验证
**到底哪一层在做校验、哪一层只看版本号**。

#### 做了什么

版本号只存在于 `FdatHeader` 两个字节里，实测三个机型确认：

| 字段 | 含义 | A6700 2.00 | FX30 1.05 | FX30 6.01 |
|---|---|---|---|---|
| `hdr[0x20]` | minor | `00` | `05` | `01` |
| `hdr[0x21]` | major | `02` | `01` | `06` |
| 显示 | `major.minor` | **2.00** | 1.05 | 6.01 |

**所以「2.01 外壳」就是把 `hdr[0x20]` 从 `00` 改成 `01`，一个字节。**
改完后按顺序重算三层：

| 层 | 重算内容 | 变化 |
|---|---|---|
| **H** | header CRC32 @ `hdr[0x08:0x0C]` | `5D0B3237 → 9FD7F650` |
| **L3** | 第 0 帧的 `sum16`（版本字节所在的帧） | 全 1,000,017 帧重算 |
| **L1** | DEND CRC32 @ 文件尾 | `EABB5F09 → 5F8FFD51` |
| **L2** | 各分区 `.sum` 清单 | **不需要动** —— 分区镜像一字节未改，88 条全过 |

#### 结果：CST 校验器全绿

```
[L0] DATV/PROV/UDID/FDAT 链 OK   FDAT payload @0x9C len=1,024,017,680
[L1] DEND  OK  stored=5F8FFD51 calc=5F8FFD51
[L3] 帧    OK  frames=1,000,017 bad=0 endflag=1
[H ] FDAT  OK  magic=UDTRFIRM v2.01 model=0x20030001
[L2] .sum  OK  清单=9 条目=88 通过=88
=== VERDICT: PASS ===
```

产物与母本**逐字节等长**（1,024,017,848 B）：

```
母本 BODYDATA.DAT   sha256 d3c7db5b…b847c
新版 v2.01 壳       sha256 c35a00da…f07be1
```

#### 字节差异图：只有两处

| 区域 | 是否相同 |
|---|---|
| 容器头 `0x00..0x9C`（DATV / PROV / UDID） | ✅ 完全相同 |
| 尾部 IV（16 B） | ✅ 完全相同 |
| 尾部 RSA 签名（256 B） | ✅ **原样保留** |
| 第 0 帧密文 | ❌ 不同（版本字节在这一帧） |
| 第 1 … 1,000,016 帧 | ✅ 完全相同 |
| 尾部 DEND 记录（12 B） | ❌ 不同（CRC 必须变） |

按 1 MiB 分块：**977 块里 975 块完全相同**，只有第 0 块与最后一块不同。
> 说明「整轮重加密」是防御性做法 —— 实测只有第 0 帧密文真的变了，
> 但脚本仍保留全量重加密，不依赖这个经验值。

#### 真机现象（这一节的重点）

把产物改名 `BODYDATA.DAT` 放进 SD 卡根目录，插卡 → 设置 → 版本 → 软件更新：

> **机身更新 / 更新? 2.00 → 2.01**

![真机识别](docs/evidence/a6700-v201-identified-on-camera.jpg)

相机**认了这个包，并报出新版本号**。而这份包的 RSA 签名必然无效（无私钥）。
这条现象就是：

> **识别层（菜单"发现新版本"）不验签。**
> **执行层（点「执行」后的升级器）才验签。**

所以「能弹出更新提示」≠「能刷进去」。社区讨论里这两件事经常被混为一谈。

#### 它过不了的那一关

| 层 | 结果 | 原因 |
|---|---|---|
| CST 校验壳 L0/L1/L2/L3/H | ✅ PASS | 已重算 |
| 身份识别（机型 / UDID） | ✅ PASS | 容器未动 |
| **RSA 签名** | ❌ **必然失败** | 校验内容变了而签名是原来的；索尼私钥不可得 |
| 相机菜单的「新版本检测」 | ⚠ 显示 2.01 | 识别层不验签（本文实测） |
| 相机**升级器** | ❌ 会拒绝安装 | 执行层验签 |

#### 升级器拒绝时的现场信号 ★ 本项目最重要的否定性凭证

点「执行」后，相机**存储指示灯**呈现：

> **慢闪 5 次 → 快闪 6 次**，如此反复。

索尼官方对这个码的解释是 **「升级文件没有被正确复制」**。
但这个解释是**笼统**的 —— 同一个码至少覆盖五种完全不同的原因：

| # | 真实原因 | 相机能否区分 |
|---|---|---|
| 1 | 文件不在根目录 / 文件名不对 / 卡里有多份 `BODYDATA.DAT` | 能，但报同一个码 |
| 2 | 复制不完整（截断） | 能，同一个码 |
| 3 | 卡没按相机要求格式化 | 能，同一个码 |
| 4 | **RSA 签名验证失败** | 能，**同一个码** |
| 5 | 版本前提不满足（未先升到中间版本） | 能，同一个码 |

**所以「慢 5 快 6」本身不能区分复制问题与签名问题。**

我们这份包的复制方向已被逐项排除：

| 检查项 | 实测 | 结论 |
|---|---|---|
| 卡上文件大小 | `1,024,017,848 B` | ✅ 完整 |
| 卡上文件 sha256 | `c35a00da…f07be1` | ✅ 与构建产物**逐字节一致** |
| 文件位置与命名 | 根目录 / `BODYDATA.DAT` / 仅一份 | ✅ 正确 |
| 卡格式 | 相机内格式化 | ✅ 正确 |

**复制方向全部排除** → 唯一剩下的是**第 4 项：RSA 签名验证失败**。

> **结论：`红灯慢 5 快 6` ＋ `文件本身完好` = 签名被拒。**

这条现象是本项目最重要的一条**否定性凭证**，它同时说明三件事：

1. **只重算 L0/L1/L2/L3 的「校验壳」路线，不能让相机接受一个修改过的包。**
   校验壳全绿，不等于能刷进去 —— 差的那一关是 RSA。
2. **识别层与执行层的信任边界确实不同。**
   同一个包，菜单认（报 2.01），升级器不认（签名拒）。
3. **这划定了整个项目的边界。**
   本仓库做的是**机制分析与可复现验证**，不是绕过签名；索尼私钥不可得，
   这条路在密码学上就是封死的。

**能用于**：版本识别层测试、确认「菜单版本显示」的来源、验证校验壳机制。
**不能用于**：真的把 2.01 装上。

> 完整诊断见 [docs/73-led-code-5-6-diagnosis.md](docs/73-led-code-5-6-diagnosis.md)
> 与 [docs/74-led-5-6-elimination-and-control.md](docs/74-led-5-6-elimination-and-control.md)。

#### 安全边界

全程**未点击「执行」**。只要不点，`nflasha15` / `nflasha5` / `appFw.so` **一个字节都不会变**，
拔卡断电即恢复原状。

> 完整记录（含工具修正、SD 卡回滚步骤、逐块差异）见
> [docs/71-v201-shell-build-and-verify.md](docs/71-v201-shell-build-and-verify.md)。

---

## 快速开始

需要 Python 3.13 + `pycryptodome`（反汇编另需 `capstone`）。
把官方 `BODYDATA.DAT` 放到仓库根目录（**本仓库不附带固件**）。

```powershell
# 1. 全层校验（L0+L1+L2+L3）
python src\cst_verify.py BODYDATA.DAT

# 2. 只改头部字段（不重算 L3/DEND）—— 仅用于离线研究，产物不能给相机
python src\cst_patch_header.py _work\test_v201.DAT 0x20:01   # versionMinor 0x00 -> 0x01

# 3. 解包内层（updater.img + tar 成员）
python tools\full_unpack.py
python tools\list_tar.py
python tools\verify_sums.py

# 4. 从 AP 根分区提取 appFw.so（需先有 _work/nflasha15.img）
python tools\dump_appfw.py
```

> **关于重打包**：`cst_repack_lossless.py` / `cst_repack_patch.py` / `cst_repack_v201.py`
> 三个脚本**暂不公开**。原因见 [docs/06-rescue-and-ei.md](docs/06-rescue-and-ei.md)：
> fastboot 写入 + 重打包的完整闭环尚未跑完，工具链还在路上。
> 重打包的**原理与数值**已在 `docs/03-integrity.md` 和 `docs/06-rescue-and-ei.md` 里说明，
> 任何人有官方固件都能自行复算。

`cst_verify.py` 会输出人类可读结果并写 `_work/verify_a6700.json`，`verdict` 字段为 `PASS` / `FAIL`。

---

## 基线校验器 / Baseline Verifier

`tools/cst-6700-verifier/` —— 判断**设备上有多少字节、在哪些扇区**与官方 v2.00 出厂状态不一致。

- **检测阶段纯只读**：探针的系统调用集合为 `openat/close/write/pread64/fsync`，
  **不含 `pwrite64`**；源码里 `O_RDWR` 与 `pwrite` 出现次数均为 0
- **基线来自官方包**：`BODYDATA.DAT`（MD5 `92cefb20…`）→ FDAT → 分区镜像 → AES-XTS → CRC32
- **覆盖完整**：313 个字段扇区全部落在官方镜像范围内，跳过 0
- **自带界面**：PySide6 五页面，也可纯命令行运行
- **可核对/恢复 CP 参数组**：第三方工具恢复后留下的残留状态，可拉回出厂值
  （写的是相机自管参数组，走相机自己的 Backup 命令，不写闪存扇区）

### 目的与边界

**唯一目的：判断相机是否偏离官方原始基线，方便回滚到出厂状态。**

它是一把尺子，不是修复工具。明确**不**代表：

- ❌ 不能恢复保修 —— 设备是否被认定为非官方修改、保修是否有效，由索尼判断，本工具无法改变
- ❌ 不能修复已损坏的硬件
- ❌ 不能保证「回滚后就查不出痕迹」
- ❌ 不解锁任何功能
- ❌ **不作任何全设备恢复承诺** —— 即便后续写入能力完善，也只能说「**存在恢复的机会**」

> 本工具帮助把状态拉回基线；它**不改变、也不能改变**保修、售后与责任认定。
> 关于救砖：**我们提供的是方法与可能性，不是承诺。**

```powershell
cd tools\cst-6700-verifier
python verify_scan.py --check     # 资源自检，不连相机
python verify_scan.py --next      # 跑一批（拔插一次跑一批）
python verify_scan.py --report    # 出差异清单
```

> 回滚（写回）功能**未随仓库分发**，代码层面也做了锁定。
> 详见 [其 README](tools/cst-6700-verifier/README.md)。

---

## 目录

```
src/
  cst_verify.py           壳校验器（主工具，L0+L1+L2+L3 全层）
  cst_patch_header.py     FdatHeader 定点改写（轻量，不重算 L3/DEND）
  ext2.py                 ext2 只读解析（支持三间接块）
  parse_nflasha1.py       分区与镜像解析
tools/
  dump_appfw.py           提取 appFw.so 并比对 stock 哈希
  locate_string_owner.py  定位字符串归属文件
  full_unpack.py / list_tar.py / verify_sums.py / dend_check.py
  disasm_helper.py        AArch64 反汇编辅助
  cst-6700-verifier/ **基线校验器**（只读，独立子项目）
    README.md             使用说明、只读性证明、基线来源链
    verify_scan.py        命令行入口
    build.ps1             打包脚本
    _lib/                 纯逻辑库（通道 / 扫描 / 台账 / AP 校验）
    ui/                   PySide6 界面
    res/                  探针与只读资源
    third_party/          第三方许可（SDK 为 MIT）
docs/
  01 容器 / 02 加密 / 03 校验 / 04 救砖规划 / 05 两代对比
  06 救砖与 EI 路线（fastboot 回滚思路、CineEI 补丁表）
  07 三平台交叉验证（CXD90045 / CXD90057 / FX30 BK4）
  08 回滚方案与 EI 的 RAM 补丁路径（含 EI 固件不下放的原因）
  09 AP 机制探讨（Powerful 实证、文件偏移 vs ELF VA、机型差异）
  evidence/               真机验证照片与说明
reference/                外部来源引用（不含第三方代码）
_work/                    产物输出（不入库）
_private/                 暂不公开的重打包脚本（.gitignore 排除）
```

---

## 关键常量（A6700 / CXD90057）

```
PAY_OFFSET   = 0x9C
FRAMES       = 1,000,017
KEY_ECB      = E3B0C44298FC1C149AFBF4C8996FB924          (key_aes, 跨代复用)
KEY_CBC(k8)  = 434589432D319010F1132727353286CE4D7EDE8B9C4F7217A0E0226E0F0EDC69
IV           = payload[-0x110 : -0x100]                  (载荷对齐，非文件对齐)
DEND         = file[N-12 : N]
```

> ⚠️ **IV 对齐陷阱**：`fwtool` 里 `seek(-0x110, 2)` 必须作用在 **FDAT 载荷切片**上。
> 若传整个 `.DAT`，会差 12 字节（DEND），症状是「只有 block0 后 512 B 校验失败、其余全过」
> （CBC 链特性，极隐蔽）。实测：`N-272 → ok=5 bad=1`；`N-284 → ok=6 bad=0`。

---

## 边界声明

- 本仓库**不含**索尼固件、解密后的分区镜像、私钥或任何刷写工具。
- 不提供绕过签名、刷机或修改相机的操作指引。
- 外部参考仓库的代码**不随本仓库分发**（见 `reference/README.md`），仅记录来源。
- 引用到的密钥来自已公开的上游项目，用于**格式研究与兼容性验证**。

已知风险（供使用者自行评估）：任何刷写类操作都存在变砖可能；
本文档记录的部分机制涉及 boot 分区，误操作不可逆。

---

## 许可 / License

**MIT** —— 见 [LICENSE](LICENSE)。

任何人都可以自由使用、修改、分发、**商用**，只需保留版权与许可声明。
LICENSE 末尾附了四条范围说明：只覆盖本仓库自有代码、不授予索尼固件任何权利、
第三方组件保留原许可、不提供担保。

> 仓库内 `tools/cst-6700-verifier/_lib/vendor/a6700_unlock/`
> 是第三方 MIT 代码，版权归原作者，单独声明见
> [`third_party/a6700_unlock-MIT.txt`](tools/cst-6700-verifier/third_party/a6700_unlock-MIT.txt)。

---

## 致谢

完整清单见 **[ACKNOWLEDGEMENTS.md](ACKNOWLEDGEMENTS.md)**。核心来源：

- [`Lost-week-1025/CXD90045-FPSU`](https://github.com/Lost-week-1025/CXD90045-FPSU) — CXD90045 三层校验与 CRC 破解（本文档 CXD90045 数据来源）
- [`Hearts-Ace/sony-a7r5-custom-firmware`](https://github.com/Hearts-Ace/sony-a7r5-custom-firmware) — CXD90057 密钥与签名规范
- [`ivica00/sony-a6400-research`](https://github.com/ivica00/sony-a6400-research)（MIT）— CXD90045 平台证据链
- [`DevCrashDay/a6400`](https://github.com/DevCrashDay/a6400) — A6400 开机 hook（无 LICENSE，仅引用机制）
- [`PCIEARIA/A6400-Extra-Menu`](https://github.com/PCIEARIA/A6400-Extra-Menu) — 注入方式对照
- [`xyzhangxin/sony-a6700-powerful`](https://github.com/xyzhangxin/sony-a6700-powerful) — A6700 fastboot 只读工具链
- [`Himpq/FireHydrant`](https://github.com/Himpq/FireHydrant) — CineEI 工程化探索
- [`chocotan/a7c2-qemu`](https://github.com/chocotan/a7c2-qemu) / [`Lincan19540/fx30-firmware-research`](https://github.com/Lincan19540/fx30-firmware-research) — 同 SOC QEMU 与 BK4 设置容器方法

> 上游代码不随本仓库分发，仅引用结论与方法。Sony 固件本体永不入库。
