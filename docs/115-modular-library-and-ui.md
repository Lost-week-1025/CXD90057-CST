# 115 · 模块化工具库与图形界面（2026-12-08）

> 把之前散落的脚本收成 `_lib/` 库，并加了一层 PySide6 界面。
> UI 只调库，库不依赖 UI —— 后续换壳（Web/CLI）不用重写逻辑。

---

## 一 · 目录

```
_lib\
  __init__.py   版本与模块清单
  paths.py      全项目路径与常量的唯一来源
  channel.py    相机通道（认证 / mount / 读写 / 自动备份还原）
  scan.py       基线扫描（分批、可续跑、出报告）
  ledger.py     变更台账（自校验、可导出）
  verify.py     AP 校验（字节级 + 字段级归属）

ui\
  app.py        PySide6 主窗口（5 个页面）

启动 CST-6700 Verifier.bat
```

---

## 二 · 库的设计约定

| 约定 | 说明 |
|---|---|
| **纯逻辑** | `_lib` 里没有 Qt，可在无界面环境 import 与测试 |
| **单一路径源** | 所有路径只从 `paths.py` 取，不散落 |
| **会话即上下文** | `channel.session()` 一次搞定 认证→mount→用→还原 |
| **失败即恢复** | `session` 的 `finally` 保证服务文件还原，不依赖调用方 |
| **状态落盘** | 扫描进度在 `_data/scan_state.json`，随时可续 |
| **不改历史** | 台账只追加，每条带 seal |

核心 API：

```python
from _lib import channel, scan, ledger, verify

channel.device_status()          # {"devices":[...], "msc_ready": bool}
channel.run_payload(path)        # 投递载荷，返回 16 字节摘要
scan.status() / scan.run_next() / scan.report() / scan.reset()
ledger.Ledger().begin(...) / .finish(...)
```

---

## 三 · 界面

启动：双击 `启动 CST-6700 Verifier.bat`

| 页面 | 功能 |
|---|---|
| **概览** | 设备状态、扫描进度、字段模型统计（三张卡片） |
| **基线扫描** | 进度条 + 逐批状态；**「跑下一批」**按 M13 一次插拔一条命令；生成报告 / 重置 |
| **回滚与撤销** | ① 只读核对 → ② 写回基线（二次确认） → 撤销回滚 |
| **AP 体检** | 一键跑 `verify_appfw`，列出改动归属与"来历不明"项 |
| **变更台账** | 最近记录 + 导出问题包 |

视觉：深色主题、左侧渐变头像（程序化生成，无外部图片依赖）、卡片式概览。

**依赖**：`PySide6-Essentials`（已装入 `D:\A6700-FB\.venv`，版本 6.12.1，LGPLv3 可闭源分发）。

---

## 四 · 与规则集的对应

| 规则 | 在库里的落点 |
|---|---|
| M1 认证一次性 | `channel.Channel.open()` 重试 3 次后明确要求拔插 |
| M2 必先 mount | `channel.session()` 内自动 `0x4002` |
| M4/M5/M7 服务文件 | `snapshot()` / `restore()` 自动处理不对称与 0x4007 |
| M11 前后校验 | `snapshot` 读两次要求稳定；`restore` 回读比对 |
| M13 一次插拔一条 | `scan.run_next()` 只跑一批；UI 每批提示拔插 |
| M15 写前自证 | 写入载荷内置（混合三态：原状/基线/未知） |

---

## 五 · 当前状态

| 项 | 状态 |
|---|---|
| `_lib` 六个模块 | ✅ 语法通过，路径已统一 |
| UI 五个页面 | ✅ 构建通过（`pages=5`），概览可读真实状态 |
| 扫描进度 | **1 / 5 批**（第 1 批 5 个扇区不一致） |
| PySide6 | ✅ 6.12.1 |

**下一步**：拔插 USB → 在 UI 里点「跑下一批」，重复 4 次完成扫描。
