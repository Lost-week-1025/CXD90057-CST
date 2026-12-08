# 100 · 路线 A 失败：相机文件系统是 RAM 覆盖层（2026-12-08）

> 结论：**在相机上"写文件"不可能把数据带出 eMMC**。要拿数据只有两条路：
> ① 载荷自己 mount SD 卡块设备（A′）；② 写 eMMC 块设备（B，用户已排除）。

---

## 一 · 事实链

| 步 | 观察 | 结论 |
|---|---|---|
| 1 | v5 遍历 12 个 vfat 挂载点，**11 个写成功**，每个 2 MiB，回读首 4 字节 `EXBL` ✅ | 写操作在进程内**看起来**成功 |
| 2 | 拔卡检查 SD 根目录 → **没有** `boot0_*.bin` | SD 卡没有被挂进相机 Linux |
| 3 | v6 解析 `/proc/mounts` 设备名 → 挂载点对应 `nflasha2/3/8/12/18/10…` | 文件应落在这些分区 |
| 4 | fastboot 只读扫描全部 13 个 vfat 分区（**约 750 MiB**）→ **无任何 512 对齐的 `EXBL`** | 数据不在 eMMC 上 |
| 5 | 在 `nflasha2 / nflasha3 / nflasha30` 原始字节里搜文件名 `boot0_` → **0 处** | **FAT 目录项都不存在** |

第 5 步是决定性的：如果文件真的建在磁盘上，FAT 目录区必然有目录项。
连目录项都没有 ⇒ **写入从未到达块设备**。

## 二 · 机制

相机把这些 vfat 挂载点做成了 **RAM 覆盖层**（类似 overlay/tmpfs）：

```
进程视角：  /setting/boot0_1.bin 存在、可读、内容正确
断电之后：  eMMC 上既没有数据，也没有文件名
```

所以 `open(O_WRONLY|O_CREAT)` + `write` + `fsync` 全部成功，却什么也没留下。

这也解释了一个反常现象：v5 有 1 个挂载点返回 **ENOSPC** ——
覆盖层容量有限，写满就报错，但与 eMMC 无关。

## 三 · 被排除的方案

| 方案 | 状态 |
|---|---|
| 写 vfat 挂载点上的文件 | ❌ **不可能**（本节事实链） |
| 让相机自己挂载 SD | ❌ 空闲时 SD 不在挂载表里 |
| fastboot 读内部文件 | ❌ 磁盘上不存在该数据 |

## 四 · 剩余可行路线

| 路线 | 做法 | 是否碰 eMMC | 风险 |
|---|---|---|---|
| **A′（进行中）** | 载荷 `mount("/dev/mmcblk*"/"/dev/nfsd*", "/tmp/sdmnt", "vfat"/"exfat")`，直接把 2 MiB 写到**卡**上 | **否** | 低：只写卡 |
| B | 写 `/dev/nflasha` 块设备 2 MiB + fastboot 读回 | **是** | 用户已排除 |

### 4.1 A′ 的载荷（v7 `boot0sd.so`，5,240 B）

```
1. 只读探测 10 个候选块设备（/dev/mmcblk1p1、/dev/mmcblk1、/dev/nfsd1 …）
2. mkdir /tmp/sdmnt
3. 对存在的候选：mount(dev, "/tmp/sdmnt", "vfat") → 失败再试 "exfat"
4. mount 成功：读 /dev/nflashaB0 的 2 MiB → 写 /tmp/sdmnt/boot0_a6700.bin
5. fsync → 回读前 4 字节校验 EXBL → umount2(MNT_DETACH)
6. 16 字节回报：设备存在位图 / 成功的候选序号 / 文件系统类型 / 块数 / EXBL
```

**唯一写入目标是 SD 卡上的一个文件；对 `/dev/nflasha*` 只有 `O_RDONLY`。**

## 五 · 附带收获

- 旧 fastboot 载荷（20,992 B）**只接受裸 `nflasha` + 绝对扇区**，
  `oem partition dump nflasha2 …` 会被拒（`command unavailable`）；
  正确形式：`oem partition dump nflasha <绝对扇区> <扇区数>`
- `oem partition` 能列出完整分区表，与 dump 里的表**逐项一致**
- 在 750 MiB 里搜 `EXBL` 会撞到**误命中**（`nflasha30 @0xA07A06`，非对齐、
  头字段是随机数）—— 必须用 **512 对齐 + 头字段交叉校验** 双重过滤
