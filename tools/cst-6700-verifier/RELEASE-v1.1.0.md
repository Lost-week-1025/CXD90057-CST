# CST-6700 Verifier v1.1.0

两项内容：**新增 CP 参数组核对/恢复**，以及**写操作（回滚）放行**。
另外修掉一个会让界面启动即崩的遗留 bug。

---

## 一 · 新增：CP 参数组核对与恢复

相机上有一对 **CP 参数组**，是 FL23 / Creative Look 一类功能的状态位：

| unit | key | 大小 | 出厂 sha256 |
|---|---|---:|---|
| unit0 | `0x02A40001` | 8,192 B | `91d5e040…c066c` |
| unit1 | `0x02A4000D` | 28,672 B | `64ceb9aa…9b209` |

```bash
python verify_scan.py --cp-status          # 只读核对
python verify_scan.py --cp-dump            # 只读导出
python verify_scan.py --cp-restore         # 预演，只列出要改什么
python verify_scan.py --cp-restore --yes   # 执行
```

**界面入口**：侧栏新增「CP 参数组」页，一屏做完核对 / 导出 / 恢复。

| 控件 | 行为 |
|---|---|
| 只读核对 | 读两个 unit，显示当前哈希与出厂哈希，偏离时列出逐字节差异 |
| 导出当前值 | 存到 `_data/cp_backup/`，便于离线比对 |
| 恢复出厂值 | 二次确认后按修正表写回；`ALLOW_WRITE=False` 时按钮自动置灰 |

同一套功能在命令行是 `--cp-status` / `--cp-dump` / `--cp-restore`，
界面与命令行共用一个 exe。

**为什么需要**：某些第三方工具做过「恢复出厂外观」后，unit0 可能停在
**既不是出厂、也不是已安装**的第三种状态，之后所有功能安装都会被预检拒绝：

```
FL23 CP parameter content does not match a verified version
(parameter group 0, 8192 bytes)
```

实测该偏差为 **28 字节 / 6 段** —— 两组 16 字节定点系数（`0x1950` / `0x1990`）
被整体清零，属**原位改写**（长度不变、shift = 0），不是追加记录。

**不含厂商数据**：`res/cp/cp_units.json` 只有哈希与 28 字节修正表。
恢复流程是「读你自己设备的块 → 应用修正表 → 写回 → 回读校验」。
修正表之外的任何偏差都会让哈希校验失败 → **拒绝写入**。

写入走相机自己的 Backup 命令（`0x603/0x41`），**不写闪存扇区**。

---

## 二 · 写操作放行

回滚（写回 / 撤销）已在真机验证通过，命令行与界面均可用。

| 开关 | 位置 | 旧 | 本版 |
|---|---|---|---|
| `ALLOW_WRITE` | `_lib/channel.py` | `False` | **`True`** |
| `ROLLBACK_LOCKED` | `ui/app.py` | `True` | **`False`** |

界面「回滚与撤销」页不再显示锁定横幅，写回 / 撤销按钮可用。

**熔断仍然保留**：把 `_lib/channel.py` 的 `ALLOW_WRITE` 改回 `False` 即可，
写类载荷会被拦下、界面按钮自动变灰 —— 不需要改第二处。

写类载荷随包分发：

```
res/payloads/write_baseline.so    29,664 B
res/payloads/undo_baseline.so     29,664 B
```

---

## 三 · 修复：界面启动即崩

`ui/app.py` 从 `_lib` 里 import 了 `verify`，而 `_lib/verify.py` 依赖两个
**开发机绝对路径**（`D:\A6700-FB\...`、7M4 的 bootrom）以及 `paths.STOCK_APPFW` —
这两者在发行版里都不存在，导致：

```
AttributeError: module '_lib.paths' has no attribute 'STOCK_APPFW'
```

命令行（`--check` / `--cp-status`）不受影响，因为它们不 import `verify`；
但**从源码启动界面会立刻崩**。

处理：`verify` 在界面里实际未被使用，已从 `app.py` 的 import 中移除。
`_lib/verify.py` 作为开发工具保留，不参与发行运行。

---

## 四 · 安全约束（未放松）

放行不等于放开。以下全部保留：

| 措施 | 说明 |
|---|---|
| 三态核对 | 写入前先读当前状态，与预期 `before` / `after` 二分比对，不符**拒绝写入** |
| 掩码限制 | 只写字段掩码覆盖的字节，掩码外一律不动 |
| 原值备份 | 写前把目标扇区原内容存到 `_data/` |
| 逐条回读 | 每个扇区写完立即回读比对 |
| 失败回滚 | 任一步不符，按逆序把已写的块写回原值 |
| 显式确认 | 命令行需 `--yes`；界面需二次确认 |

---

## 五 · 与「只读」的关系

| 能力 | 性质 |
|---|---|
| 分区基线扫描 | **纯只读**（只读探针，无 `pwrite64`） |
| CP 参数组核对 | 只读 |
| CP 参数组恢复 | 写操作；写相机自管参数组，不写闪存扇区 |
| 回滚 / 撤销 | 写操作；三态核对 + 备份 + 回读 + 失败回滚 |

---

## 六 · 升级方式

替换整个目录即可，`_data/` 下已有扫描进度与 CP 备份不受影响。

```
verify_scan.py            新增 3 个 --cp-* 开关
_lib/cp.py                新增模块（无厂商数据）
_lib/__init__.py          版本 → 1.1.0
_lib/channel.py           ALLOW_WRITE = True
ui/app.py                 ROLLBACK_LOCKED = False；移除未使用的 verify import
res/cp/cp_units.json      新增（哈希 + 修正表）
res/payloads/             新增 write_baseline.so / undo_baseline.so
```

---

## 七 · 边界（与 v1.0.0 相同）

> 本工具帮助你**把状态看清楚、把偏离拉回出厂参数值**。
> 它**不改变、也不能改变**保修、售后与责任认定。
> 关于救砖：**方法与可能性，不是承诺。**
>
> 写入有风险。每一步仍要求你自己确认。
