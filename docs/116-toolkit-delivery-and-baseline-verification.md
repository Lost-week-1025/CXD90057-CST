# 116 · 图形工具交付与基线正确性验证（2026-12-08）

> 本文归档 `CST-6700 Verifier` 的交付内容、打包踩坑清单，
> 以及**基线正确性的可复核验证**。

---

## 一 · 交付物

| 产物 | 路径 | 说明 |
|---|---|---|
| 发行版 | `dist\CST-6700-Toolkit.exe` | 48 MB，单文件，免装 Python |
| 库 | `_lib\{paths,channel,scan,ledger,verify}.py` | 纯逻辑，无 Qt 依赖 |
| 界面 | `ui\app.py` | PySide6，5 个页面 |
| 品牌 | `ui\assets\{app.ico, avatar.jpg}` | 线稿图标 + 作者照片 |
| 内嵌资源 | `res\{baseline_ref_plan.json, probes\, payloads\, vendor\}` | 只读，打进 exe |
| 可写数据 | `dist\_data\`, `dist\_logs\` | 扫描进度、报告、台账 |

**界面**：概览 / 基线扫描 / 回滚与撤销 / AP 体检 / 变更台账。

---

## 二 · 基线正确性验证（可复核）

### 2.1 来源链

```
官方 CDN 原包
  MD5 = 92cefb207c53e3ac3f00ee8b3bdb8bd2   ← 与 CST 记录的 ETag 一致
    ↓ 解包
a6700_fdat_plain.bin
    ↓ 取 0700_part_image/dev/nflasha15 | nflasha5
分区镜像（官方出厂内容）
    ↓ 用分区密钥加密（AES-XTS，tweak=绝对扇区号，与设备一致）
基线密文
    ↓ CRC32
探针内嵌参考表
```

### 2.2 覆盖完整性

| 分区 | 起始扇区 | 官方镜像大小 | 需覆盖到的偏移 | 覆盖扇区 | 跳过 |
|---|---|---:|---:|---:|---:|
| nflasha15 | `0x1BE000` | 673,741,824 B | 263,143,424 | 159 | **0** |
| nflasha5 | `0x041800` | 248,637,568 B | 240,961,536 | 154 | **0** |
| **合计** | | | | **313** | **0** |

**所有字段扇区都落在官方镜像范围内，无一跳过。**

### 2.3 实证反证

> 若基线错误（来源错 / 密钥错 / 偏移错），扫描会呈现**接近 100% 的不匹配**。

实际结果：

```
313 个字段扇区
  233 个与基线完全一致  ← 精确吻合
   80 个与基线不同      ← 真实差异
```

**233 个精确吻合**只有在基线完全正确时才可能出现。

### 2.4 80 个差异扇区的分布

| 分区 | 差异扇区 |
|---|---:|
| nflasha15（/usr） | 33 |
| nflasha5（/wbi） | 47 |

与字段模型里 `shutter`(62 字节) + `exposure`(125 字节) 的分布吻合，属功能安装残留。

---

## 三 · 打包踩坑清单（全部实际发生并修复）

| # | 现象 | 根因 | 修复 |
|---|---|---|---|
| 1 | 双击打不开 | `time` 未导入，`_clicked()` 在页面构造时即调用 | 补 import + 启动崩溃弹窗 + `crash.log` |
| 2 | 点按钮没反应 | `_scan_refresh()` 里的 `clear()` 抹掉了刚写的消息 | 改为追加，不清空 |
| 3 | 消息写了但看不到 | 日志区不自动滚动 | `textChanged` → 滚到底 |
| 4 | 认证失败 | 只打包了 `通道/senser/`，缺同级模块（`bundled`/`device_protocol`/…） | 整包内置 `a6700_unlock`（1.7 MB 裁剪版） |
| 5 | `Windows 应用运行配置损坏` | frozen 环境强制要求 `_MEIPASS/runtime.json` 且 `kind=="bundled"` | 内置无 BOM 的 `runtime.json` |
| 6 | `应用内置组件缺失或损坏` | `bundle-manifest.json` 声明路径相对 `_MEIPASS`，但文件在 `res/` 下 | manifest 路径改为 `res/vendor/...` |
| 7 | pyusb 找不到 libusb | exe 里 DLL 不在搜索路径 | `os.add_dll_directory()` + 预置 `usb.backend.libusb1._backend` |
| 8 | `authcheck` 挂 90 秒 | 无设备时 `run_authentication` 默认等 180 s | 先判设备，超时改 15 s |

### 3.1 最坑的一个（值得记住）

**用 PowerShell 的 `'''` 当三引号** —— PowerShell 会把它解析成「空字符串 + 单引号」，
于是替换进 Python 文件的内容开头多一个 `'`，导致 `SyntaxError: unterminated string literal`。
本次前后踩了 **6 次**。

**正确做法**：改用编辑工具做精确替换，或 PowerShell 用 `@'...'@` 单引号 here-string（且绝不用 `'''`）。

---

## 四 · 验证手段（可复用）

| 手段 | 用途 |
|---|---|
| `Toolkit.exe --selftest` | 无界面自检：路径、资源、扫描状态、设备、SDK 导入 |
| `Toolkit.exe --authcheck` | 在 exe 内验证认证链路，失败时输出 `auth_error` |
| `Toolkit.exe --uitest` | 在 exe 内**模拟点击**并把界面日志导出 —— 验 GUI 真行为 |
| `trace.log` | 每次点击/载荷启动/完成的时戳记录 |
| 窗口截图 | 用 `EnumWindows` + `CopyFromScreen` 抓真实画面（`PrintWindow` 对 Qt 返回空白） |

> 教训：**只测库不算验证**。必须测打包后的 exe。

---

## 五 · 只读性证据

| 载荷 | 系统调用号 | `pwrite64(68)` |
|---|---|---|
| `probe_baseline_ref_*.so`（扫描） | 56,57,64,67,82 | **无** |
| `probe_baseline.so`（三态核对） | 56,57,64,67,82 | **无** |
| `write_baseline.so`（写回） | 56,57,64,67,**68**,82 | 有 |

扫描全程 `O_RDONLY` + `pread64`，不写闪存。
会话内对 `file 0/2` 的 SET/exec 是相机服务层内存缓冲区，结束即还原并回读校验。

---

## 六 · 尚未完成

| 项 | 说明 |
|---|---|
| 80 扇区的回滚补丁 | 需按扫描清单逐扇区生成，而非原来的 22 扇区固定表 |
| 连续会话 | `wait_normal_mode()` 已实现两段式等待，但未在真机验证"不拔插连跑" |
| assets 清理 | `hero.png` / `avatar_192.png` / `avatar_256.png` / `icon_master.png` 已不被引用 |
