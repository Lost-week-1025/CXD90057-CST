# 公开发行过滤清单 / Public Release Filter

本文件记录**哪些内容不进公开发行包**，以及理由。
用途：每次生成发行包时按此清单过滤，避免误带敏感细节。

对齐依据：上游 `sony-a6700-powerful-main`（2026-12-08 版）的收敛尺度。
其边界声明明确：**不提供任意全固件刷写**、**不上传固件/密钥/凭据**、
**不对未验证的全设备恢复作承诺**。

---

## 一 · 排除的文档

| 文档 | 内容 | 排除理由 |
|---|---|---|
| `docs/101-boot0-obtained-and-loader-decrypted.md` | boot0 读取流程、loader 解密所需的具体偏移（`0xB800` / `offset_table` / `scramble_pad`） | **等于给出解密配方**。上游只描述"能拿到"，不给偏移 |
| `docs/102-partition-key-found-emmc-fully-decryptable.md` | 分区密钥表的精确偏移（`0x243B0`）与派生方法 | **密钥推导**。上游明确"不要上传 keys" |
| `docs/103-complete-rollback-strategy.md` | 完整回滚策略与分级 | 含可执行路径，超出"研究记录"范围 |
| `docs/105-appfw-rollback-pipeline.md` | appFw 回滚流水线 | **写入流程**，不公开 |
| `docs/108-nflasha-structure-map.md` | 17 个分区精确扇区范围 | 精确布局对写操作太友好 |
| `docs/110-baseline-apply-runbook.md` | 基线应用操作手册（含写入步骤） | **写回操作手册**，不公开 |

## 二 · 保留但需注意措辞的文档

| 文档 | 处理 |
|---|---|
| `docs/106-RULESET` | 保留。描述的是 USB 服务协议时序，与上游公开的 `MSC-SESSION.md` 同级；但**不出现密钥表偏移**（生成时替换为 `[已省略]`） |
| `docs/114` `docs/117` | 保留。只说明"密钥已定位"这一事实，不展开方法 |

## 三 · 保留发布的文档

```
docs/00-MASTER-INDEX.md
docs/01 ~ 09            壳结构、加密、校验、救砖规划、两代对比、AP 机制
docs/100                失败路线复盘（无密钥）
docs/104                appFw 与 stock 的逐字节差异（无密钥）
docs/106                MSC 时序规则集（偏移已脱敏）
docs/107                基线比对结论
docs/109                三工具足迹（无密钥）
docs/111                字段模型与探测原语架构
docs/112                AP 校验与变更台账
docs/113                Wildcard 与 SHA 门禁
docs/114                第三方自助流程（只调脚本）
docs/115                模块化库与界面
docs/116                交付与基线验证
docs/117                进度总览与规划
docs/evidence/          真机照片
```

## 四 · 代码侧

| 内容 | 处理 |
|---|---|
| `src/*.py` / `src/*.c` | 保留。已确认**不含**密钥、表偏移、bootrom 引用 |
| `tools/*.py` | 保留（壳校验、解包、反汇编辅助） |
| `tools/cst-6700-verifier/` | 保留。**只读探针 + 其 C 源码**；写类载荷已移除 |
| Pico 固件 / 硬件文档 | 保留（与上游同级别：固件源码 + 接线图） |
| boot0 利用载荷源码（`boot0trap.c` / `boot0clear.c`） | **不纳入**，与上游一致（他们只给 `proof_ctor.c`） |
| 写类载荷（`write_baseline.so` / `undo_baseline.so` 及其 C 源） | **不纳入** |

## 五 · 从不上传

```
❌ BODYDATA.DAT / a6700_v201.DAT（任何固件本体）
❌ 分区镜像（.img）/ 整盘 dump（.bin）
❌ 密钥、bootrom 文件、esram dump
❌ 相机序列号、标定数据
❌ 完整全固件刷写工具
```

---

## 六 · 与上游的一致性核对

| 项 | POWERFUL 1208 | 本项目发行包 | 一致 |
|---|---|---|---|
| Pico 固件源码 | ✅ 公开 | ✅ 公开 | ✅ |
| 硬件接线与验证流程 | ✅ 公开 | ✅ 公开 | ✅ |
| 入口脚本 | ✅ 公开 | ✅ 公开 | ✅ |
| 写类载荷 | ❌ 不公开 | ❌ 不公开 | ✅ |
| boot0 利用细节 | ⚠️ 收敛 | ❌ 不公开 | ✅ 更保守 |
| 密钥推导脚本 | ❌ 不公开 | ❌ 不公开 | ✅ |
| 任意全固件刷写 | ❌ 明确不做 | ❌ 明确不做 | ✅ |
| 全设备恢复承诺 | ❌ 不作承诺 | ❌ 不作承诺 | ✅ |
