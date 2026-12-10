# 文档索引

本仓库的文档分三层：**机制**（壳怎么工作）、**结论**（我们验证了什么）、**工具**（怎么用）。

> 内部完整索引见 `00-MASTER-INDEX.md`（119 篇全量）。

## 一、壳结构与校验机制

| 文档 | 内容 |
|---|---|
| [01-container.md](01-container.md) | UFU 容器与记录链 |
| [02-crypto.md](02-crypto.md) | 第四代 `AesCbcCrypter` |
| [03-integrity.md](03-integrity.md) | 三层校验 L1 / L2 / L3 |
| [10-update-mechanism-static.md](10-update-mechanism-static.md) | 更新机制静态分析 |
| [71-v201-shell-build-and-verify.md](71-v201-shell-build-and-verify.md) | **v2.01 外壳重打包实测：识别层不验签的现场记录** |
| [73-led-code-5-6-diagnosis.md](73-led-code-5-6-diagnosis.md) | **升级器拒绝的现场信号：慢5快6 与签名失败的判定** |
| [74-led-5-6-elimination-and-control.md](74-led-5-6-elimination-and-control.md) | 慢5快6 的逐项排除与控制 |
| [48-emmc-dump-is-ciphertext.md](48-emmc-dump-is-ciphertext.md) | 为什么直接 dump 是密文 |

## 二、平台对照

| 文档 | 内容 |
|---|---|
| [05-cxd90045-vs-cxd90057.md](05-cxd90045-vs-cxd90057.md) | 两代机制演进 |
| [07-platform-crossvalidation.md](07-platform-crossvalidation.md) | 三平台交叉验证 |
| [09-ap-mechanism.md](09-ap-mechanism.md) | AP 机制、文件偏移 vs ELF VA |

## 三、救砖与回滚

| 文档 | 内容 |
|---|---|
| [04-rescue-plan.md](04-rescue-plan.md) | 救砖分级 R0–R4 |
| [06-rescue-and-ei.md](06-rescue-and-ei.md) | fastboot 回滚思路、CineEI 补丁表 |
| [08-rollback-and-ei-rampatch.md](08-rollback-and-ei-rampatch.md) | 回滚阶梯、EI 的 RAM 补丁路径 |
| [100-route-a-failed-ram-overlay.md](100-route-a-failed-ram-overlay.md) | Route A 失败复盘 |
| [117-roadmap-fastboot-and-flash.md](117-roadmap-fastboot-and-flash.md) | **进度总览与 fastboot/flash 规划** |

## 四、方法论

| 文档 | 内容 |
|---|---|
| [37-methodology-and-ruleset.md](37-methodology-and-ruleset.md) | 方法论与规则集 |
| [106-RULESET-2026-12-08.md](106-RULESET-2026-12-08.md) | **MSC 时序规则集 M1–M17** |
| [52-recon-mounts-and-setting.md](52-recon-mounts-and-setting.md) | 挂载点与 `/setting` 侦查 |

## 五、设备状态与基线

| 文档 | 内容 |
|---|---|
| [104-appfw-emmc-vs-stock-diff.md](104-appfw-emmc-vs-stock-diff.md) | 设备 appFw 与官方 stock 差异 |
| [107-baseline-comparison-what-else-to-rollback.md](107-baseline-comparison-what-else-to-rollback.md) | 基线比对结论 |
| [109-powerful-firehydrant-footprint.md](109-powerful-firehydrant-footprint.md) | 三工具持久足迹 |
| [113-project-wildcard-and-the-sha-gate.md](113-project-wildcard-and-the-sha-gate.md) | Project-Wildcard 与 SHA 门禁 |
| [70-powerful-054-mechanism-and-english.md](70-powerful-054-mechanism-and-english.md) | POWERFUL 0.5.4 机制对照 |

## 六、校验器与工具

| 文档 | 内容 |
|---|---|
| [111-comparison-based-modification-architecture.md](111-comparison-based-modification-architecture.md) | 字段模型与探测原语 |
| [112-ap-verification-and-change-ledger.md](112-ap-verification-and-change-ledger.md) | AP 校验与变更台账 |
| [114-self-service-baseline-restore.md](114-self-service-baseline-restore.md) | 第三方自助流程 |
| [115-modular-library-and-ui.md](115-modular-library-and-ui.md) | 模块化库与界面 |
| [116-toolkit-delivery-and-baseline-verification.md](116-toolkit-delivery-and-baseline-verification.md) | **校验器交付与基线验证** |
| [tools/cst-6700-verifier/](../tools/cst-6700-verifier/) | 校验器本体（基线扫描 + **CP 参数组核对/恢复**） |

## 七、功能研究

| 文档 | 内容 |
|---|---|
| [45-ei-vs-pixelshift.md](45-ei-vs-pixelshift.md) | CineEI 与像素偏移路径对比 |

## 八、证据

| 目录 | 内容 |
|---|---|
| [evidence/](evidence/) | 真机验证照片与说明 |