# 52 · 相机内只读勘察结果：挂载图、`/setting` 真身、加密层、WBI2 明文确认（2026-12-06）

> 载荷：`src\recon_storage.c` → `D:\A6700-FB\载荷\recon_storage.so`（67,592 B，只读）
> 结果：`status 0x00000000 (OK)`，一次拿到全部答案。
> **核心结论：`/setting` 在 `/dev/nflasha2`（vfat，20 MB，剩 6.89 MB）；OS 侧读 `/dev/nflasha5` 直接是 `WBI2` 明文。**

---

## 一 · ★`/setting` 的真身：`/dev/nflasha2`（vfat）

```
mounted at /setting  dev=/dev/nflasha2  fstype=vfat
statvfs  total = 20,938,752 B   free = 7,225,344 B (6.89 MB)
FL23 载体 952,468 B -> FITS ✓
/setting/fl23 absent (errno=2)     ← FL23 未安装
```

**这推翻了之前所有猜测（nflasha4 / nflasha7 都不对）：**

| 候选 | 结论 |
|---|---|
| `nflasha15`（ext2，appFw） | ❌ 根目录根本没有 `setting` |
| `nflasha7`（ext2，`/`） | ❌ 有 `/setting` **目录**，但它是**挂载点**，不是存储；且只剩 0.3 MB |
| **`nflasha2`（vfat，20 MB）** | ✅ **真身**，mount 到 `/setting`，剩 6.89 MB |

**代价评估更新**：FL23 载体只要 952 KB，而 `/setting` 有 6.89 MB 空余 → **放得下**。

---

## 二 · 完整挂载图（实测 `/proc/mounts`，24 行）

| 设备 | 挂载点 | 类型 | 选项 |
|---|---|---|---|
| `/dev/nflasha7` | **`/`** | ext2 | **ro**,sync,noatime |
| `/dev/nflasha15` | **`/usr`** | ext2 | **ro**,sync,noatime ← `appFw.so` 在这里 |
| **`/dev/nflasha2`** | **`/setting`** | **vfat** | **rw**,sync |
| `/dev/nflasha3` | `/system` | vfat | rw,sync |
| `/dev/nflasha8` | `/cp` | vfat | rw,sync |
| `/dev/nflasha12` | `/cert` | vfat | rw |
| `/dev/nflasha18` | `/lens` | vfat | rw,sync |
| **`/dev/nflasha10`** | **`/tmp`、`/etc`、`/var`** | vfat | rw,sync |
| `/dev/nflasha11` | `/log` | vfat | rw |
| `/dev/nflasha22` | `/usr/data/ai_dict/usr` | vfat | rw,dirsync |
| `/dev/nflasha30` | `/usr/data/lut` | vfat | rw,dirsync |
| **`/dev/nflasha6`** | **`/tmp/jiritsu`** | **vfat** | **rw,sync,dirsync** |
| `none` | `/tmp_wbshd`、`/tmp_ipsec`、`/tmp_cloud`、`/tmp_network` | tmpfs | — |

**三条重要推论：**

1. **`/tmp` 不是内存盘** —— 它是 `nflasha10`（vfat）。所以 `/tmp/jiritsu/libJit.so` **掉电不消失**。
2. **`/tmp/jiritsu` 还在另一个设备上** —— `nflasha6`（25.6 MB vfat）。载荷残留会跨重启存活。
3. `/usr` 与 `/` 都是 **只读挂载**（`ro`），所以改 appFw 必须走"临时 remount"或直接写块设备（这就是 Powerful6700 的做法）。

---

## 三 · ★加密层：OS 看明文，fastboot 看密文 —— 已确证

```
=== /dev/nflasha5 ===
  head: WBI2...."................gJ.....
  WBI2 magic: PRESENT -> OS sees plaintext
  sections=1314 sector_size=512
```

**同一条命令在 fastboot 下读到的是高熵密文，在相机 OS 内部读到的是 `WBI2` 明文。**

`/proc/crypto` 现状：

```
algorithms=48   hits: xts=8  aes=38  cbc=8  essiv=0  fscrypt=0
first xts: name : xts(aes)
```

内核注册了 `xts(aes)`，但 **essiv=0、fscrypt=0** —— 没有 fscrypt，也没有 ESSIV。
结合 7M4 的结论（硬件 SPACC 做 AES-XTS，tweak=绝对扇区号），
**最可能：解密发生在块设备层之下（硬件/内核驱动），对文件系统完全透明。**

### 3.1 这也解释了 `nflasha4` 的"零 vs 熵"矛盾

| 视角 | nflasha4 |
|---|---|
| fastboot（密文） | **12 MB 全零** |
| 相机 OS（明文） | 高熵，ext2 魔数 = `0xbfde`（不是 ext2） |

**一致的唯一解释**：该分区**从未格式化**，磁盘上是全零（密文），
而"解密全零"给出的是**确定的非零垃圾** —— 正是 OS 看到的那些字节。

→ 所以 **nflasha4 是空的、且没有任何挂载点**。它不是 `/setting`，也不值得再查。

### 3.2 对"密文原样回写"的影响：**仍然是正确的**

fastboot 读到的就是"存储的原样字节"；把同样的字节写回同样的扇区，
无论中间有没有解密层，**明文结果必然相同**。回滚方案不受影响。

---

## 四 · `/proc/partitions`（内核视角，权威）

```
252:0   pnflasha    1933312   ← 整盘 1.86 GB
252:1   pnflasha1     24512
252:2   pnflasha2     20480   ← /setting
252:3   pnflasha3     76800
252:4   pnflasha4     12288   ← 空/未格式化
252:5   pnflasha5    307200   ← WBI2
252:6   pnflasha6     25600   ← /tmp/jiritsu
252:7   pnflasha7     16384   ← /
252:8   pnflasha8     65536   ← /cp
252:10  pnflasha10    12288   ← /tmp /etc /var
252:11  pnflasha11   307200   ← /log
252:12  pnflasha12    40960   ← /cert
252:13  pnflasha13     4096
252:15  pnflasha15   732160   ← /usr (appFw)
252:18  pnflasha18    20480   ← /lens
252:22  pnflasha22    66560   ← /usr/data/ai_dict/usr
252:23  pnflasha23    65536
252:30  pnflasha30    22528   ← /usr/data/lut
252:126 nflashaB0      2048   ← boot 硬件分区
252:127 nflashaB1      2048
252:129 cnflasha1     24512   ← CP 侧镜像
252:130 cnflasha2     20480
252:131 cnflasha3     76800
```

与我们从 fastboot dump 解析出的分区表**逐项吻合**（容量单位 1 KB 块）。

---

## 五 · 新踩的坑：**载荷必须"快"**

### 5.1 现象

第一版 `recon_storage.so`（含 384 MB 的 vptr 扫描）连续两次投递都失败：

```
error: Senser response sequence 0 does not match request 2
```

而**同一个通道、同一台相机**，投一个只做几步读的载荷（`pixelshift_gate.so`）：

```
status: 0x00000000 (OK)
RESULT=APPLY_OK
```

### 5.2 结论

**`SET_FILE file_id=2` 的回包要等载荷构造函数跑完。**
载荷耗时过长 → 主机侧等不到正常回包 → 读到陈旧/错位的数据包 → 报 `sequence mismatch`。

**这不是"通道坏了"，也不是"载荷崩了"，是超时伪装成了协议错。**

### 5.3 规避（已写入规则）

| 规则 | 说明 |
|---|---|
| **载荷单次执行 ≤ 数秒** | 重活拆成多个载荷，或分批 |
| 输出逐行 `fflush` | 即使超时也能拿到已完成部分（**但不能依赖**：这次一行都没回来） |
| 大范围扫描单独做 | vptr 扫描改为独立、有界（≤32 MB）载荷 |

> 顺带解释了一个历史现象：`NotImplementedError` / `sequence mismatch` 交替出现，
> 之前被误判成"驱动/会话问题"，实际和载荷耗时强相关。

---

## 六 · 顺带确认：RAM 补丁确实会丢

本次 `pixelshift_gate` 复跑时，三个目标字节**又变回 `00`** ——
说明自上轮写入后，appFw 进程**重启过**，RAM 补丁已消失。
（上一轮写入是 `01`，且回读一致。）

**→ 这正面印证：RAM 补丁 = 断电/重启即恢复，适合试验，不适合作为"功能"。**

---

## 七 · 行动项（更新）

| 序 | 动作 | 风险 | 说明 |
|---|---|---|---|
| 1 | **FL23 载体落点已确定**：`/setting/fl23`（`nflasha2`，6.89 MB 空余，放得下） | — | 只差"怎么装" |
| **2** | **装 FL23 现在有三条路**（见 §八） | 见下 | — |
| 3 | vptr 扫描（`view_histogram` 实例） | 0 | 需改成有界版，单独投 |
| 4 | 若要走 fastboot 写：`oem dumpbrom` → 派生 XTS 密钥 | 低 | 只为离线分析，回滚不需要 |

---

## 八 · 装 FL23 的三条路（按代价排序）

| 路 | 做法 | 代价 | 风险 | 备注 |
|---|---|---|---|---|
| **A** | RAM 载荷直接写 `/setting/fl23` | **最低** | **中**（写 flash，持久化） | `/setting` 是 **rw**，文件系统级写，不需要加密知识、不需要 fastboot |
| B | dump `nflasha2`（20 MB）→ 离线加文件 → fastboot 写回 | 中 | 中 | 需要 fastboot 写能力 |
| C | USB 服务通道按 Powerful6700 原路写扇区 | 中高 | 中 | 需要算 ext2/fat 布局 |

**路 A 是唯一不需要"写能力建设"的**：载荷在 OS 里跑，`/setting` 本来就可写。
但它**违反当前"载荷只写 `/tmp/jiritsu/tmmc.jit`"这条铁律**，需要用户明确放开。

> 而且它仍受 §五 的"必须快"约束：952 KB 写入 + fsync，预计几秒内完成，可行。

---

## 九 · 一句话

> **`/setting` = `/dev/nflasha2`（vfat，20 MB，剩 6.89 MB），FL23 载体放得下；**
> **OS 侧读 `nflasha5` 就是 `WBI2` 明文 —— "RAM 方向拿明文"这条路已被实测证实。**
> **另外新学到一条：载荷跑太久会让通道报假的协议错，必须做快。**
