# 113 · Project-Wildcard 情况排除 + 一个决定性的机制发现（2026-12-08）

> 社区里刷得最多的三个：**POWERFUL**、**FireHydrant**、**Project-Wildcard**。
> 本文把 Wildcard 也纳入排查，并给出一个**能解释"刷了 POWERFUL 就刷不进别的"**的硬证据。

---

## 一 · Wildcard 是什么

| 项 | 内容 |
|---|---|
| 目标 | Sony ILCE-6700，FW v2.00，**stock appFw.so（89,027,992 B）** |
| 实现方式 | **`/dev/mem` + `MAP_PRIVATE` 写时复制**，纯 RAM 补丁 |
| 自述 | `Source: 1-to-1 verified against Powerful6700 upstream a6700-2.00.json` |
| 功能 | `FEAT_SHUTTER` / `FEAT_EXPOSURE` / `FEAT_FTP` |
| 补丁规模 | 115 条字节补丁 + 15 个 PID + 60 个排除对 |

**它自己的安全声明（原文）：**

```c
SAFETY GUARANTEES:
  - ZERO flash writes to /usr/lib/appFw.so, /cp/cpapp-b.bin,
    /dev/nflasha5 (WBI), or /setting/.
  - All memory writes hit MAP_PRIVATE copy-on-write RAM pages only;
    battery pull (10s) = 100% stock.
  - PASS 0 verifies appFw.so file SHA-256 + /proc/self/maps PT_LOAD[0]/[1] layout.
```

---

## 二 · 排除结论：**持久足迹 = 0 字节**

| 工具 | 持久足迹 | 写哪里 | 重启后 |
|---|---:|---|---|
| **POWERFUL** | **30 字节** | nflasha15(9) + nflasha5(21) | 保留 |
| **FireHydrant** | **0 字节** | 只有 RAM（`.bss` 114 / `.text` 9 / `.data.rel.ro` 6） | 消失 |
| **Wildcard** | **0 字节** | `/dev/mem` + COW 页 | **消失（拔电池即 100% stock）** |

**→ 相机上那 30 字节差异，与 FireHydrant 和 Wildcard 都无关，只与 POWERFUL 有关。**

---

## 三 · 坐标系对齐：一个差点误判的 0x10000

Wildcard 的 115 条补丁用的是 **ELF 虚拟地址**，我们用的是**文件偏移**。两者差一个段映射：

```
第二个 LOAD 段：  p_offset = 0x04489AA0
                 p_vaddr  = 0x04499AA0      → VA = 文件偏移 + 0x10000

第一个 LOAD 段：  p_offset = p_vaddr = 0        → VA = 文件偏移
```

所以：

| Wildcard 的 VA | 我们的文件偏移 | 段 |
|---|---|---|
| `0x03f17334` | `0x03F17334` | 段 1（无偏移） |
| `0x04beeb90` | `0x04BDEB90` | 段 2（−0x10000） |

**换算后 9/9 完全命中。**

> ⚠ 这是字段模型必须记录**第四重坐标（elf_va）**的原因。
> 已经补进 `_data/a6700_fields.json`。

---

## 四 · 三工具的关系：Wildcard ⊂ POWERFUL

```
POWERFUL app 编辑   237 条
Wildcard 字节补丁   115 条
重叠                115 条   ← Wildcard 是 POWERFUL 的子集
仅 Wildcard 独有      0 条
仅 POWERFUL 独有    122 条
```

Wildcard 的功能分布：`shutter 9` / `exposure 17` / `ftp 89`。
**其中 9 条 shutter 正好就是相机上被 POWERFUL 改掉的 9 个字节。**

---

## 五 · ★ 决定性发现：Wildcard 硬编码了 stock 的 SHA-256

`a6700_features_spec.h` 开头：

```
Target: Sony ILCE-6700 (a6700) FW v2.00 stock appFw.so (89027992 B)
SHA-256: e65fd595052be5d0e98ce8000dfcb94f90a2f8309de70ef140375052009b0ef3
```

而 `a6700_cine_ei_ram.c` 明确写着：

```
PASS 0 verifies appFw.so file SHA-256 + /proc/self/maps PT_LOAD[0]/[1] layout.
```

### 5.1 因果链

```
① 相机出厂        appFw sha256 = e65fd595…  → Wildcard 校验通过 ✅
② 刷了 POWERFUL   9 字节被改，sha256 = 041c1e03…  → Wildcard **校验失败** ❌
③ 刷了 Wildcard   纯 RAM，sha256 不变  → 但重启即失效
④ 回滚到基线      sha256 恢复 e65fd595…  → Wildcard **恢复可用** ✅
```

**这就解释了"刷了 POWERFUL 之后刷不进别的/新功能"** ——
不是功能冲突，而是**后续工具的前置校验过不了**。

### 5.2 对我们回滚方案的意义

> **回滚到基线 = 把 appFw 的 SHA-256 恢复成 `e65fd595…` = 恢复与 Wildcard（以及任何以 stock 哈希为前提的工具）的互认。**

这正好回答了之前那个"纯探讨"的猜想 —— 现在不是猜想了，是**代码里写死的机制**。

---

## 六 · 更新后的字段模型

| 来源 | 字段数 |
|---|---:|
| POWERFUL | 562 |
| FireHydrant | 177 |
| **Wildcard** | **115** |
| 未认领 | **0** |
| **合计** | **854** |

**相机上实际被改：30 字节（去重后）** —— 全部归属 POWERFUL 的 `shutter` 功能。

字段记录现在有四重坐标：

```json
{
  "image_offset": 66155196,     // 文件偏移
  "elf_va": 66155196,           // ELF 虚拟地址（段 1）
  "partition_offset": 228331316,// 分区内偏移
  "absolute_sector": 2273801,   // 绝对扇区
  "byte_in_sector": 308,
  "source": "powerful", "source_id": "edit-001",
  "feature": "shutter", "purpose": "model availability initializer"
}
```

---

## 七 · 对用户的实际建议

| 场景 | 建议 |
|---|---|
| 想用 Wildcard | **先回滚到基线**（恢复 stock sha256），否则它的 PASS 0 校验会失败 |
| 想用 POWERFUL | 基线或已开启都可以，但**只有 shutter 功能会持久化** |
| 两者都用 | **不能同时** —— Wildcard 要求 stock，POWERFUL 的 shutter 会破坏 stock |
| 想恢复原厂 | 回滚 30 字节 → sha256 = e65fd595 → 与出厂逐字节一致 |

---

## 八 · 工具

| 文件 | 作用 |
|---|---|
| `_rt\build_field_model.py` | 三工具合并建模（已含 Wildcard + elf_va） |
| `_data\a6700_fields.json` | 854 字段，四重坐标 |
| `_data\a6700_fields.md` | 人可读表 |
