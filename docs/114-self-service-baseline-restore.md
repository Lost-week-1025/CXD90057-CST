# 114 · 第三方自助：扫描与恢复干净基线（A6700 v2.00）

> 面向：拿到本仓库、想自己确认/恢复相机出厂状态的用户，或用 AGENT 自动执行的场景。
> 全部操作**只读扫描 → 精确回写**，不需要理解底层加密细节。

---

## 一 · 前置条件

| 需要 | 说明 |
|---|---|
| 官方 2.0 更新包 `BODYDATA.DAT` | MD5 应为 `92cefb207c53e3ac3f00ee8b3bdb8bd2` |
| 本仓库 `_rt/` 工具 | Python 3.11+，需 `pycryptodome`、`pyusb`、`libusb_package` |
| 相机 | A6700 v2.00，正常开机，USB 接 PC，出现 `054C:0E76` |

---

## 二 · 一次性准备（离线，不接相机）

```powershell
# ① 解包官方包 → 得到 a6700_fdat_plain.bin（FDAT 明文）
#    方法见 docs/01-container.md 与 _rt/ 里的解包脚本

# ② 从 boot0 派生 loader 密钥 → 解出 loader
python _rt\derive_a6700_loader.py

# ③ 从 loader 派生分区 AES-XTS 密钥（表在 esram[[偏移已省略]]）
python _rt\verify_emmc_key.py

# ④ 解密需要的分区
python _rt\decrypt_emmc.py --part nflasha15
python _rt\decrypt_emmc.py --part nflasha5

# ⑤ 建立字段模型（把 POWERFUL/Wildcard/FireHydrant 的补丁点统一到一套坐标）
python _rt\build_field_model.py

# ⑥ 生成基线参照探针（分 5 批）
python _rt\make_baseline_ref_probe.py
```

---

## 三 · 扫描：与官方基线差哪些扇区

**规则：一次插拔只跑一批**（认证挑战每次 USB 枚举只能用一次）。

```powershell
python _rt\baseline_scan.py --status    # 看进度
python _rt\baseline_scan.py --next      # 跑下一批 ← 每批前都要拔插一次
```

跑完 5 批后：

```powershell
python _rt\baseline_scan.py --report
```

产出 `_data/scan_report.md`：

```
## 与官方基线不同的扇区
| 分区 | 差异扇区数 |
| nflasha15 | N |
| nflasha5  | M |
合计 N+M 个扇区
（附完整扇区号清单）
```

**这一步完全只读**，最坏结果只是"读失败"，不会改任何东西。

---

## 四 · 判读扫描结果

| 现象 | 含义 |
|---|---|
| 差异扇区数 = 0 | 相机与官方逐字节一致，无需回滚 |
| 只有少数扇区不同（如 5~80 个） | 有工具装过功能，可按清单回滚 |
| 大面积不同（成百上千） | 可能装过很多功能，或分区结构不同 —— 先别动，比对字段模型确认 |

差异扇区里通常会出现：

| 来源 | 典型数量 |
|---|---|
| `shutter`（关机快门帘及静音联动） | App 9 + WBI 21 字节 |
| `exposure`（灵活曝光） | App 17 + WBI 39 字节 |
| `sound`（电子快门声音） | CP 少量字节 |

---

## 五 · 回滚（按扫描清单，不猜）

```powershell
# ① 用扫描结果生成补丁（只包含真正不同的扇区）
python _rt\make_baseline_patch.py

# ② 只读核对：三态分类，确认可以写
python _rt\baseline_apply.py --probe

# ③ 写入
python _rt\baseline_apply.py --write --yes

# ④ 复核：此时 --probe 应报"写前状态不符"，这是正常的
```

---

## 六 · 安全规则（务必遵守）

| # | 规则 |
|---|---|
| 1 | **一次插拔一条命令**；载荷失败就拔插重来，不要重试 |
| 2 | 写之前**必须**先跑 `--probe`，状态不符就不要写 |
| 3 | **绝不写** `nflasha1`（updater）、`nflasha2`（/setting）、boot0、boot1 |
| 4 | 每步都会自动备份 `file 0` / `file 2` 到 `_rt/backup/`，**不要删** |
| 5 | 所有写操作都进台账 `_logs/ledger.jsonl`，可用 `ledger.py --export` 打包 |

---

## 七 · 出问题时

```powershell
# 自助体检
python _rt\verify_appfw.py --dump <相机整盘 dump>   # 或 --img 解密分区 / --file appFw.so
python _rt\ledger.py --report                      # 看历史操作
python _rt\ledger.py --export 问题包.zip           # 打包给我们

# 撤销上次回滚
python _rt\baseline_apply.py --undo --yes
```

`verify_appfw.py` 会告诉你：
- 是否被改过
- 具体改了哪些字节
- 每个字节归属哪个工具、什么功能
- **有没有来历不明的改动**

---

## 八 · 关于"能不能再刷回来"

三个社区工具（POWERFUL / Wildcard / FireHydrant）的功能都是**按字段安装**的。
回滚只把字段恢复成 `00`（= 工具的 `disabled` 值），等于回到工具的"干净起点"，
所以**可以重新安装**。

但要先确认工具自己的前置校验能过（部分工具会校验 `appFw.so` 的 SHA-256 或设备身份绑定）。
