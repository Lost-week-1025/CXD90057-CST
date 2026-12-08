# 112 · AP 校验与变更台账（售后排障基础设施，2026-12-08）

> 目的：工具发出去后，用户改出问题时，我们手上必须有
> **"他改了什么、改了多少、改前改后是什么状态"** 的完整记录。
> 本文定义 AP 侧校验方法、台账格式、排障流程。

---

## 一 · AP 校验：已知与未知

### 1.1 相机自己会校验什么

| 环节 | 校验内容 | 状态 |
|---|---|---|
| 更新包（DAT） | L1 `DEND` CRC32 / L2 `.sum` / L3 每帧校验 / **RSA-2048** | ✅ 已解出（CST） |
| 更新执行（菜单点「执行」） | **验 RSA** | ✅【文献】+ 实机识别阶段不验 |
| **AP 加载 `appFw.so` 时** | **未知** | ⚠ 但有一条实测线索 |

**实测线索**：我们把 `appFw.so` 里 9 个门控位从 `00` 改成 `01`，
相机**照常启动、功能生效** —— 说明 **AP 在加载 `appFw.so` 时没有做严格的完整性校验**。

> 这条很关键：它意味着"改 appFw 不会导致启动失败"，
> 但也意味着**相机的自检帮不了我们**，校验只能自己做。

### 1.2 我们能做的校验（`_rt/verify_appfw.py`）

```
① 体积比对     是否仍为 89,027,992 B
② 整文件哈希   与官方 sha256 e65fd595… 逐字节对照
③ 字节级定位   列出所有不同的偏移、改前值、改后值
④ 字段级归属   每个偏移查字段模型 → 功能名 / 来源工具 / 用途
⑤ 未知改动告警 无法归属的改动单独列出 ← 最需要警惕
⑥ 按功能汇总   "shutter 9 字节" 这种可读结论
```

**支持三种输入**：单文件 / 解密后的分区镜像 / 整盘密文（自动解密+取 ext2+取文件）。

实测输出示例：

```
== AP 校验 ==
  待检 appFw : 89,027,992 B  sha256 041c1e03…
  官方基准   : 89,027,992 B  sha256 e65fd595…
  体积一致   : 是
  结论: ⚠ 已修改，9 字节不同（占 0.0000%）

== 改动明细 ==
  【已知字段】9 处
   0x03F17334  00→01  powerful  edit-001  model availability initializer
   ...
  【来历不明】0 处 ✅

== 按功能汇总 ==
  shutter  9 字节
```

---

## 二 · 变更台账（`_rt/ledger.py`）

### 2.1 设计原则

| 原则 | 做法 |
|---|---|
| **不可覆盖** | 追加写 JSONL，一行一条，崩了也不丢历史 |
| **可验真** | 每条记录含 `seal`（对记录体做规范化 JSON 后 sha256） |
| **可复现** | 记录工具版本 / 载荷 sha256 / 字段模型 sha256 |
| **不采集隐私** | 只记 USB PID，不记序列号（除非用户显式提供） |
| **自动化** | 总控脚本每次运行自动写，不依赖人记得 |

### 2.2 记录结构

```json
{
  "schema": 1,
  "id": "774018d8e3a6",
  "ts": "2026-12-08T20:03:46+08:00",
  "tool": "baseline_apply.py",
  "tool_version": "1.0.0",
  "operation": "write",
  "device": {"mode": "MSC", "pid": "0x0E76"},
  "payload": {"name": "write_baseline.so", "size": 29664, "sha256": "fa74f3a1…"},
  "plan": {"sectors": 22, "bytes": 11264,
           "partitions": ["nflasha15","nflasha5"], "target": "clean-baseline"},
  "model": {"present": true, "sha256": "…", "fields": 739, "changed": 30},
  "before": {"file0_sha256": "…", "file2_sha256": "…"},
  "result": {"status": "0xAF", "status_text": "成功",
             "summary_hex": "af1616ff…", "written": 22, "verified": 22},
  "restore": {"file0_ok": true, "file2_ok": true},
  "error": null,
  "state": "done",
  "finished_at": "2026-12-08T20:03:47+08:00",
  "seal": "4a58d85c0e6a70c0…"
}
```

### 2.3 命令行

```powershell
python _rt\ledger.py --list            # 最近 20 条
python _rt\ledger.py --show <id>       # 某条详情（含自校验结果）
python _rt\ledger.py --report          # 汇总：按操作计数、写入扇区总数、还原异常次数
python _rt\ledger.py --verify          # 全台账完整性校验
python _rt\ledger.py --export out.zip  # 打包（台账 + 字段模型 + 备份）
```

### 2.4 存放位置

```
E:\Agent\CXDD90057-6700-FP\_logs\ledger.jsonl
```

---

## 三 · 排障流程

### 3.1 用户报"改出问题了"，我们怎么做

```
① 让用户跑：python _rt\ledger.py --export 用户问题.zip
   我们拿到：台账 + 字段模型 + 服务文件备份

② 查台账：最后一次 --write 的 result 是什么？
     status=0xAF 且 verified=22 → 写入是成功的
     status=0xE2                 → 被自证拦住，没写
     status=0xE5                 → 回读不一致，写入有问题

③ 查还原：restore.file0_ok / file2_ok 是否都 true？
     有 false → 服务文件没还原，可能是功能异常的直接原因

④ 让用户提供相机上的 appFw（或整盘 dump）
   跑：python _rt\verify_appfw.py --dump xxx.bin
     "未修改"          → 问题不是我们造成的
     "已知字段 N 处"   → 是已知工具改的，能对应到具体功能
     "来历不明 N 处"   → **重点排查对象**

⑤ 按需回滚：--undo（写回 POWERFUL 状态）或 --write（写回基线）
```

### 3.2 判断表

| 用户现象 | 台账特征 | 最可能原因 |
|---|---|---|
| 功能没变化 | 没写过 / `written=0` | 只跑了 probe |
| 功能异常 | `verified=22` 但 `restore` 有 false | 服务文件没还原 |
| 相机起不来 | 台账里没有 write 记录 | 不是本工具造成的 |
| 部分功能异常 | `status=0xE5` | 写入未完成，需续写 |
| 反复异常 | 多条 `0xE2` | 相机状态已变，被人改过 |

---

## 四 · 改动量的三重口径

"改了多少"有三个不同的度量，台账里都有：

| 口径 | 含义 | 本次数值 |
|---|---|---|
| **字节数** | 实际改动的字节 | 30 字节 |
| **扇区数** | 需要重写的 512 B 扇区 | 22 个（11,264 B） |
| **字段数** | 对应字段模型里的字段 | 30 条（全是 POWERFUL 的 shutter） |

**为什么要三个**：用户问"改了多少"通常指字节，但排查时看扇区（写操作单位），
审计时看字段（语义单位）。

---

## 五 · 已就绪的模块

| 模块 | 文件 | 用途 |
|---|---|---|
| AP 校验 | `_rt\verify_appfw.py` | 判定是否被改、改在哪、是谁改的 |
| 变更台账 | `_rt\ledger.py` | 记录 + 自校验 + 打包 |
| 总控 | `_rt\baseline_apply.py` | 每次运行自动写台账 |
| 字段模型 | `_data\a6700_fields.json` | 739 条，三重坐标 + 语义 |

---

## 六 · 待补

| 事项 | 说明 |
|---|---|
| 服务文件内容哈希入台账 | 现在只记 sha256 前 16 位，可扩到全量 |
| 设备序列号（可选） | 需要用户显式同意才采 |
| 台账加密 | 若涉及用户隐私，可加口令加密 |
| UI 层的"体检"按钮 | 一键跑 verify_appfw + ledger report |
