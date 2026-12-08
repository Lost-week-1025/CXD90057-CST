# 109 · POWERFUL / FireHydrant 到底改了哪里，以及写回干净基线的手段（2026-12-08）

> 社区里被刷得最多的是 **POWERFUL** 和 **FireHydrant**。
> 本文把两者的补丁表与相机实际差异逐字节对位，得出**确定的持久足迹**，
> 并给出可直接写入的"回到干净基线"补丁包。

---

## 一 · POWERFUL 0.5.5 的补丁表

位置：`Powerful6700-0.5.5-Windows-x64\Powerful6700\_internal\a6700_unlock\data\a6700-2.00.json`

```
bundle_version : 0.5.4
catalog_id     : a6700-2.00-english-ftp-r3
device_write_supported : false        ← 自述"不支持设备写入"
edits          : 562 条
```

每条 edit 的结构：

```json
{
  "id": "edit-001",
  "image": "app",                 // app / cpapp / wbi
  "offset": 66155196,             // 镜像内文件偏移
  "elf_address": "0x3f17320",
  "feature": "shutter",
  "purpose": "model availability initializer",
  "enabled": "01", "disabled": "00", "known_values": ["00","01"]
}
```

### 1.1 分布

| image | 条数 |
|---|---:|
| **app**（→ nflasha15 的 `/lib/appFw.so`） | **237** |
| **cpapp**（→ nflasha8 的 CP 固件） | **2** |
| **wbi**（→ nflasha5） | **323** |
| 合计 | **562** |

---

## 二 · 与相机实际差异逐字节对位

相机相对官方基线的总差异：**nflasha15 = 9 字节、nflasha5 = 21 字节**。

### 2.1 nflasha15（appFw）—— **9 / 9 全部命中 POWERFUL**

| appFw 偏移 | POWERFUL id | feature | 用途（原文） |
|---|---|---|---|
| `0x03F17334` | edit-001 | shutter | model availability initializer |
| `0x03F1773C` | edit-011 | shutter | model availability initializer |
| `0x04BDEB90` | edit-019 | shutter | current product menu permission |
| `0x04C1D8F2` | edit-067 | shutter | current product menu permission |
| `0x04C1FF9A` | edit-069 | shutter | current product menu permission |
| `0x04C2003A` | edit-070 | shutter | current product menu permission |
| `0x04C262BA` | edit-076 | shutter | current product menu permission |
| `0x04C2D95A` | edit-084 | shutter | current product menu permission |
| `0x04C2D9FA` | edit-085 | shutter | current product menu permission |

**9/9 命中。** 全部属于 `feature = "shutter"`，用途分两类：
**型号可用性初始化** 与 **产品菜单权限**。

### 2.2 nflasha5（WBI）—— **21 / 21 全部命中 POWERFUL**

`image = "wbi"` 的 323 条编辑中，有 21 条与相机实际差异完全一致。

### 2.3 nflasha8（CP）—— cpapp 的 2 条**没有落地**

```
cp-5d38b5  offset 6,109,365  (0x5D38B5)  CP 曝光起始音 mark
cp-5d3900  offset 6,109,440  (0x5D3900)  CP 曝光起始音 common tail
```

在 nflasha8 的全部差异（186,150 字节）里**都不存在**这两个偏移。
→ **cpapp 补丁没被应用**（或只作用于 RAM）。

### 2.4 FireHydrant（CineEI）—— **0 / 9**

把 `plan.h` 里的 **180 个站点**（去重 177）与 9 个实际差异对位：

```
命中 0 / 9
```

→ **FireHydrant 在这台相机上没有留下任何持久改动。**
它的 129 个写入点里 114 个在 `.bss`（文件里没内容）、9 个在 `.text`、6 个在 `.data.rel.ro`，
**全部是运行期 RAM 补丁**。

---

## 三 · 结论：POWERFUL 的持久足迹 = **30 字节**

```
POWERFUL 声明 562 条编辑
  ├─ app   237 条 → 实际持久  9 条
  ├─ wbi   323 条 → 实际持久 21 条
  └─ cpapp   2 条 → 实际持久  0 条
                    ─────────────
                    合计 30 字节
```

**这说明 POWERFUL 绝大多数编辑是运行期 RAM 补丁，只有 30 字节被真正写进闪存。**

而这 30 字节**全部属于 `feature = "shutter"`** ——
即"自定义快门音"这个功能会持久改写门控位，其它功能不会。

> 由此也解释了社区里"刷了 POWERFUL 后状态不干净"的观感：
> 它没有大面积改固件，只留了 30 个开关位，但这 30 个位足以让后续工具的前置校验失败。

---

## 四 · 写回干净基线的手段（已完成，可直接执行）

### 4.1 载荷端不做加解密

为了让载荷最小、最不容易出错，**密文预先算好**：

```
_baseline_patch.bin   22 × 512 B = 11,264 B   ← 最终密文，按清单顺序
_baseline_patch.json  清单：绝对扇区号 + 明文/密文 sha256
```

载荷只需要：打开 `/dev/nflasha` → 按扇区号 `pwrite` 这 11 KiB → `fsync` → 回读校验。

### 4.2 要改的 22 个扇区

| 分区 | 扇区数 | 扇区号 |
|---|---:|---|
| nflasha5（WBI） | 14 | `0x049E22` `0x0541C6` `0x054525` `0x054558` `0x054559` `0x05458A` `0x0545C5` `0x07BB23` `0x07BB25` `0x07BD5F` `0x07BE6E` `0x081F2B` `0x0B3BAB` `0x0B3D33` |
| nflasha15（appFw） | 8 | `0x22AE09` `0x22AE0B` `0x23B403` `0x23B5FC` `0x23B60F` `0x23B610` `0x23B641` `0x23B67C` |

**合计 11 KiB。**

### 4.3 已验证的链条

| 步骤 | 结果 |
|---|---|
| 差异来自"基线 vs 解密镜像"比对 | ✅ 30 字节 |
| 明文打补丁后重新提取 appFw | ✅ sha256 = `e65fd595…` = 官方 stock |
| 两个分区整体与基线比对 | ✅ **0 差异** |
| 生成密文后逐扇区解密回验 | ✅ **22/22 通过** |
| 加密镜像 round-trip | ✅ 通过 |

### 4.4 工具

```powershell
# 1) 出计划并验证（明文镜像层面）
python _rt\rollback_plan.py --apply

# 2) 生成最终密文包（载荷要写的东西）
python _rt\make_baseline_patch.py
```

产物：
- `D:\A6700-FB\dump\dec\baseline_patch.bin`（11,264 B）
- `D:\A6700-FB\dump\dec\baseline_patch.json`

---

## 五 · 写入时的纪律

| # | 要求 |
|---|---|
| 1 | 相机正常开机 + MSC（`054C:0E76`），**不需要 Pico / fastboot** |
| 2 | 写前先备份 file 0 / file 2（`M11`） |
| 3 | 只写这 22 个扇区，**不碰别的** |
| 4 | 每写一个扇区立刻回读比对 |
| 5 | 写完 `fsync` |
| 6 | 写后恢复 file 0 / file 2 |
| 7 | 重启后**重新读一遍整盘**，与基线比对确认 0 差异 |

第 7 步是最终证明：只有重新读盘比对通过，才算真的回到基线。

---

## 六 · 顺带澄清的两个常见误解

| 误解 | 事实 |
|---|---|
| "POWERFUL 改了 562 处固件" | ❌ 只有 **30 字节**真正写进闪存，其余是 RAM 补丁 |
| "FireHydrant 也会留下持久改动" | ❌ **0 字节**。它的 177 个站点全是运行期补丁（`.bss` 占 114 个，文件里没有内容） |
