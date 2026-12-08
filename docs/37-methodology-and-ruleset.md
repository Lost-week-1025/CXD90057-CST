# 37 · 方法论与规则集（2026-12-05 归档版）

> **【2026-12-06 更新】本文已降为历史记录，权威版是 `docs/53-RULESET-archive-2026-12-06.md`。**
> 权威版新增：**§零 开工前资产盘点（强制五项）**、**P8–P10**（跨时序指针先查映射 / 复用脚本先确认是否 CLI-only / 避开 PowerShell 自动变量）、
> **A5**（`B`/`BL` 改写先算 ±128 MB 距离）、**I1–I6 代码岛规则**、**D6 索引不攒批**。
> 遗漏复盘见 `docs/64-omissions-and-process-fixes.md`。与本文冲突时**以 `docs/53` 为准**。

> 本文取代 docs/28 §4 的工具链部分，并补充本轮新增的约定。
> **新会话先读这份 + docs/32（坐标）+ docs/36（RID 解析）**。

---

## 一、铁律

1. **纯 RAM**：不持久化、不改 flash。任何写只发生在 `.bss` / 堆 / 可写段。
2. **写必须带三件套**：旧值守卫 + 回读校验 + 回滚载荷（或明确"断电即清"）。
3. **不写 `.text` / `.rodata` / `.data.rel.ro`**——这些是只读段，写入需要 mprotect，
   现行载荷约束禁止导入 `mprotect/pwrite/msync/system/exec*`。
   → 若某方案必须改只读段，**先停下来向用户确认边界**，不要自作主张。

   > ### ✅ 2026-12-05 夜：用户已书面授权放开
   >
   > **`mprotect` 与 `mmap` 解禁**，只读段（`.text`/`.rodata`/`.data.rel.ro`）**可写**。
   > 但**必须同时满足**以下全部条件（缺一不可，详见 `docs/42` §一）：
   >
   > 1. **旧值守卫**：写前 `memcmp` 原字节，不匹配即放弃并报错；
   > 2. **回读校验**：写后 `memcmp` 复读，不一致视为失败；
   > 3. **回滚载荷**：记录 `{地址, 原保护属性, 原字节, 新字节, 长度}`，可原样写回；
   > 4. **范围校验**：只写 appFw 段内、先查 `/proc/self/maps`、页对齐、不跨段；
   > 5. **`__builtin___clear_cache`**（ARM 自改代码必须）；
   > 6. **原子性**：单条指令用 4 字节对齐的单次 store；跨多条必须整段替换；
   > 7. **仍然不写 flash**、不碰 `/dev/nflasha*`（RAM-only 不变）。
   >
   > 参考实现（上游 Pilot，已实机验证）：
   > `patch\pilot_memory.c:116-125`、`modules\video_modes\video_mode_patches.c:71-81`
   > （后者额外带 journal 回滚）、`modules\video_modes\pilot_video_modes.c:315-332`
   > （`mmap(RW)` 造代码岛 → 写 → `clear_cache` → `mprotect(RX)`）。
4. **没有靶子不翻字节**。已实测最有依据的单元字节翻转无效（docs/31 §13），
   继续盲翻属于无靶射击，且每轮要一次 USB 插拔 + 目视确认。
5. **一个结论要么有地址，要么有证据编号**。不写"大概在附近"。

---

## 二、地址换算（**最容易出错，每次都查**）

| 用途 | 公式 |
|---|---|
| Ghidra 地址（本地工程） | **`ELF va + 0x100000`**（imageBase = 0x100000） |
| 运行时地址 | **`模块基址 + ELF va`** |

**文件偏移（读二进制时）——按段区分**：

| 段 | file offset |
|---|---|
| `.text` / `.rodata` | **`off == va`** |
| `.data` / `.data.rel.ro` / `.bss` | **`off = va − 0x10000`** |

- `.data.rel.ro` 段实测：`va 0x449A430`，`off 0x448A430`，size `0x9ABFC0`
- `.rodata` 段实测：`va 0x3632CD0`，size `0xE4D5FC`

> 这个坑本轮又踩了两次（表 B 的基址算错、`_kind.py` 读错位）。
> 建议一律用"按段查表"的函数，不要手算常量。

**运行时指针重定位**：`.data.rel.ro` / `.data` 里的指针在运行时是 `base + va`。
写载荷时必须兼容两种形式：

```c
addr = (raw < 0x100000000ULL) ? base + raw : raw;
```

（`resolved_ords=0` / `groups=0` 两次故障都是这个原因。）

---

## 三、载荷规范

- 静态缓冲 **≤ 64 KB**；单次 `pread` **≤ 4 MB**（8 MB 会掉线）
- 导入符号白名单：`fopen/fread/fwrite/fseek/fflush/fclose/strstr/vsnprintf` 等 stdio 与 libc 基础函数
- **禁止**：`mprotect` / `pwrite` / `msync` / `system` / `exec*` / `mmap`
- 输出：`/tmp/jiritsu/tmmc.jit`，**先写 4 个零字节**，每行 `fflush`
- 入口：`__attribute__((constructor))`

**投递配方**（不照做会掉 MSC）：

```powershell
cd D:\A6700-FB\通道
python -m senser.legacy send-file "D:\A6700-FB\载荷\<x>.so" --file-id 2 --op set-file
Start-Sleep -Seconds 4
cd D:\A6700-FB ; python 读结果.py
```

成功标志 `status: 0x00000000 (OK)`。
`start/stop control transfer returned [Errno 32] Pipe error; continuing` 与 `[exit code: 1]` **是良性的**。

投递失败或模式切换后相机会掉出 MSC（`no Sony MSC device found`），
需人工在相机上重选 **Mass Storage**；注册表里的 `PID_0E76` 可能是残留。

---

## 四、反编译环境（本轮新建）

**REA 在本机不可用**（已确认，别再试）：

| provider | 拒绝理由 |
|---|---|
| ghidra | Windows Ghidra P0 只接受 native PE / raw 6502，**不收 ELF arm64** |
| hopper | 不支持 win32 |
| ida | 未配置 |

**可用路径**：本地 Ghidra 独立工程

```powershell
$env:GHIDRA_HEADLESS_MAXMEM="8G"
$gh="D:\Dev\Ghidra\ghidra_12.1.4_PUBLIC\support\analyzeHeadless.bat"
& $gh "D:\Dev\ghidra_proj" "a6700_v200" -process -noanalysis `
   -scriptPath "E:\Agent\CXDD90057-6700-FP\_ghidra_scripts" `
   -postScript DC.java <输出文件> <Ghidra地址>...
```

`DC.java`：参数化反编译，写 UTF-8 文件（`println` 多行会丢）；
函数体 < 8 字节时自动重建（对 init-array 1 字节桩**不总有效**）。

工程：`D:\Dev\ghidra_proj\a6700_v200`（`db.24.gbf` / `db.25.gbf` 各 572 MB，已分析）。

---

## 五、四条已验证的静态解析链

### 5.1 设置项链（目标项定位）

```
key(=ord) → B0 描述符（0xB0）：+0x14 = 所在屏幕, +0x20 = 选中打开的屏幕, +0x60 = visibility(=恒真)
          → A0 记录（0xA0）：+0x04 = RID（真实标签）
          → 值行 {slot(.bss), second}，真值在 slot+4
```

**建表要用扫描，不要假设基址**（本轮因此错过一次）：

```
扫描段 va 0x449A430 / off 0x448A430 / size 0x9ABFC0
{ u64 key, u64 ptr } 且 key ≤ 0x500、ptr 在段内：
   u32(ptr) == key          → A0 记录
   u32(ptr) ∈ 0x02000000..  → B0 描述符
```

实测：A0 记录 **1281** 个，B0 描述符 **1264** 个。

### 5.2 RID → 文字（**部分可用，见 §六**）

```
RID → 标签表 0x3662FF8 {u32 rid, u32 index} → index + 0x5C4C = 字符串 id
字符串记录在 nflasha15.img：{u16 id, 0x00, 0x1E, utf8, 0x00}
英文表区间 ≈ 0x2E20000..0x2F00000
```

### 5.3 菜单树

```
GOT 0x4EA32E0 → .bss 0x8394BE0（std::_Rb_tree）
节点 0x30：+0x10 left, +0x18 right, +0x20 key(u32), +0x28 描述符
查找原语：0x22E2FB8 / 0x284F4E4
填充：tree_insert 0x236C014，唯一调用者 init 0x17E11EC 区域
```

### 5.4 屏幕页表

```
va 0x44CA518，0x58 B/项 × 0x42C 项；entry(i).+0x20 == i（自证索引）
```

---

## 六、判定纪律（本轮新增，非常重要）

1. **批量解析结果不可直接采信**。`index + 0x5C4C` 不是全局常量，
   有些区块正确、有些漂移。
   **采信条件**：同一 sid 在**多种语言表**里的语义互相对应（用 `_rt/_lang.py` 打印候选）。
2. **交叉验证过的结论才有资格当坐标**。本轮唯一完全坐实的是：
   `key 0x2CF → RID 0x021C605D → "Pixel Shift Multi Shooting..."`。
3. **跨机型只能比"有没有"，不能比"值"**（文字 id 与结构都随版本重编）。
4. **`visibility_ok = 0x2351858` 恒返回 1**，所以"可见性"不在这个谓词里，
   任何"找到可见性函数了"的说法都要先反编译确认。
5. **UI 层几乎全走虚表/函数指针**，用 `BL` 反查调用者大概率 0 命中
   （已在 `get719/set719`、`s_allocate_*`、分发器 `0x19453D4` 上各栽一次）。

---

## 七、已知陷阱清单

| # | 陷阱 | 后果 |
|---|---|---|
| 1 | `.data*`/`.bss` 用 `off == va` | 读到别的数据还"看着像结构" |
| 2 | 表内指针当裸 va | 范围检查全 false（`resolved_ords=0`/`groups=0`） |
| 3 | `ord = PID − 1`，而某些表**索引是 pid、键是 ord** | 整表错一行（docs/30 §3.2 就是这么错的） |
| 4 | 假设表基址而不扫描 | 跨段时全空 |
| 5 | 把 presenter props 当菜单行 | 那其实是**控件清单**（`No9_Background` 之类） |
| 6 | 把"自定义设置 12 槽"当菜单树 | 那是**自定义键可指派项**表 |
| 7 | 相信 `BL` 反查能找到 UI 调用者 | 虚表调用，0 命中 |
| 8 | 把批量 RID 解析当准 | 区块外会解出无关提示语 |
| 9 | 接 USB 时想看菜单 | 接 USB 会退出菜单，需先拔 |
| **10** | **反查虚表引用时用对象 vptr 地址** | **0 命中**。GOT 里存的是 `_ZTV` 基址，**对象 vptr = `_ZTV` + 0x10**（见 §九 规则 6） |
| **11** | **把 Ghidra 的函数边界当真** | 本项目工程里边界**大量错误**，vtable 槽会"落在无关函数中间"，据此反编译得出完全无关的代码（本轮 3 次） |
| **12** | **只反编译不查引用** | 反编译窗口里看到的字段访问，可能属于**另一个对象**；必须先确认"谁引用这个地址" |
| **13** | **以为 `_ZTS` 字符串从名字首字符开始** | 名字串带**长度前缀**（`32scr7146_…`），指针指向**前缀**，不是名字首字符 |
| **14** | **载荷跑太久** | 通道报**假协议错**：`Senser response sequence 0 does not match request 2` 或 `NotImplementedError` 交替出现。**不是驱动坏、不是载荷崩，是回包超时**。载荷单次必须 ≤ 数秒，重活拆包（docs/52 §五） |
| **15** | **把 `.data.rel.ro` 的文件字节当运行时值** | 动态链接器会用重定位改写它；实测 `0x04C1D8F2` 运行时读到 `98 76`（docs/46） |
| **16** | **用运行时补丁改"开机种子"数据** | 必然无效 —— `model availability` 这类 `.rodata` 初始值在启动时就已消费（docs/46） |

---

## 八、工具与资产索引

| 类别 | 位置 |
|---|---|
| 载荷源码 | `CXD90057-CST_2026-11-17\src\` |
| 载荷产物 | `D:\A6700-FB\载荷\` |
| 分析脚本 | `E:\Agent\CXDD90057-6700-FP\_rt\` |
| Ghidra 脚本 | `E:\Agent\CXDD90057-6700-FP\_ghidra_scripts\`（`DC.java` 通用反编译） |
| 固件 | `_unpacked\appFw_stock.so`、`_unpacked\nflasha15.img`（含语言表） |
| 新方法参考 | `FireHydrant-mainNEW\`、`_repos\Pilot\Pilot-main\modules\menu_ui\` |
| 文档 | `docs\32`（坐标）/ `33`（菜单结构）/ `34`（反编译+描述符）/ `35`（树）/ `36`（RID）/ 本文 |

---

## 九 · 2026-12-05 夜补充规则（波形图轮，**新会话必读**）

> 这一节是**从"读不到符号的 stripped 二进制"里做逆向**的通用方法，
> 比前八节更底层。前八节讲"菜单/设置怎么找"，本节讲"**代码/类/字段怎么找**"。

### 规则 6 · 虚表指针的地址约定（**最容易错**）

```
GOT / .data.rel.ro 里存的是 _ZTV 基址
对象 vptr = _ZTV + 0x10          ← 跳过 {offset_to_top, typeinfo}
vtable[-1]（即 _ZTV+8） = &typeinfo
vtable[-2]（即 _ZTV+0） = offset_to_top（单继承恒 0）

反查"谁引用了这张虚表" → 必须查 (_ZTV)，不是查 vptr
```

实测（`_rt/wf_gotchk.py`）：
```
析构体 0x237c374:  adrp x1,0x4e78000 ; ldr x1,[x1,#2920] ; add x1,x1,#0x10 ; str x1,[x0]
GOT 槽 0x4e78b68 = 0x4c718e0   （_ZTV）
对象 vptr        = 0x4c718f0   （_ZTV + 0x10）
```
用 vptr 反查会**全零命中**，从而误判"虚表没人用"。

### 规则 7 · 指针值的唯一真相

`.data.rel.ro` / `.got` 的指针槽**文件内容与 `.rela.dyn` 的 addend 相等**
（实测 `0x48B4950` → `0x8D36D64`✓、`0x49fece0` → `0x19718C0`✓）。
所以**两种读法都对**，不必改老脚本；但**新脚本一律走 relocation**，因为：
- `.got.plt` 的桩表内容不等于最终值；
- 只有 relocation 表能告诉你"这个槽**有没有**被初始化"。

### 规则 8 · Ghidra 工程 ≠ 真相

`D:\Dev\ghidra_proj\a6700_v200` 的函数边界**不可信**：
vtable 槽指向的地址会被 `getFunctionContaining` 解析到**无关函数**（本轮 3 次，
其中一次把 histogram presenter 的槽解成了"Send to Smartphone Transfer"）。

**处置顺序：**
1. 先用 `_rt/wf_callers.py` / `_rt/wf_xref.py` / `_rt/wf_vtref.py` **在 ELF 上独立定位**；
2. 用 `aarch64-none-linux-gnu-objdump -d --start-address/--stop-address` **看真实指令**；
3. 只有需要 C 语义时才上 Ghidra，并且用 `_ghidra_scripts/DC2.java`（地址无函数时先
   `disassemble` 再 `createFunction`，并把前 40 条汇编一起写进输出便于核对）。
4. **凡结论以 objdump 为准，Ghidra 输出只作参考。**

### 规则 9 · stripped 也能拿到"符号"，有三个来源

| 来源 | 得到什么 |
|---|---|
| `.rodata` 的 `_ZTS`（`<len><name>` 或 `N…E`） | **类名**，进而走 RTTI 链拿到虚表 |
| `.rodata` 的 `_ZTS` 邻居区（`0x42e9xxx`） | 同一编译单元里**大量相关类名**，可判断家族归属 |
| `.dynsym` / `.plt` | **导入符号全名**（如 `_ZN2ux6gfxeng6Sprite10setRectPosEtRKNS_4core7Vector2E`）→ 调用点的语义直接可读 |

**别只看小写子串**（老规则 5）：类名是 `N5model…` / `32scr7146_…` 形式，
按 `view_waveform` 这类小写子串搜会漏。**符号表里 `histogram` 出现 0 次**，但类其实全在。

### 规则 10 · "先找引用，再反编译"

反编译一个未知函数，看到的字段偏移**可能属于另一个对象**（本轮 §12 陷阱）。
正确顺序：

```
先问：这个地址被谁引用？
      ├─ 虚表槽 → 查该虚表的全部槽位，按槽位语义分组（析构对/访问器/thunk/真方法）
      ├─ 字符串  → 查 ADRP+ADD，命中点通常就是"用这个名字做日志"的函数本体
      └─ 类型信息 → 查 ADRP+LDR，命中点是 dynamic_cast / 类型化数值构造
再反编译，最后用 objdump 复核关键几条
```

### 规则 11 · 渲染类代码用"字段指纹"定位，不要靠类名

Sony 的屏幕控件**绘制不是虚函数**（虚表只有析构对），所以：
- **不要**指望"vtable → 绘制方法"；
- 用**字段偏移 + 立即数**做指纹。例如直方图的指纹是
  `cmp x,#0x40`（64 柱）+ `ldrh/ldrh/add`（u16 相加）+ `Sprite::setRectPos/setRectSize`。
- 具体定位手段：`_rt/wf_imm.py`（**按 imm12 扫全 `.text` 的 LDR/STR/LDRH/STRH**），
  用来找"谁写 `+0x304`"这种问题，比反编译有效得多。

### 规则 12 · 控件是 arena 分配的，size 写在分配器里

`i_view_widget* s_allocate_<X>(char* base, u32& cursor, …)` 的模式恒定为：

```
x22 = base + *cursor
<ctor>(x22, &param)
*cursor += SIZE           ← 这里就是该类的大小
```

例：`s_allocate_histogram`（`0x194b4dc`）里 `add w0,w0,#0x968` → `view_histogram` 大小 **0x968**。
分配器**没有 `BL` 调用者**，它登记在 `.data.rel.ro` 的函数指针表里
（`s_allocate_histogram` 的登记槽 = `0x449a5c8`）→ 找它用 `_rt/wf_ptr.py`，不要用调用者扫描。

### 新增工具（全部在 `_rt/`，均为本轮新写）

| 脚本 | 用途 |
|---|---|
| `wf_sym.py` | 段表 + 符号扫描（含 .dynsym） |
| `wf_find.py` | **按子串找字符串的真实起点 va**（自动回溯长度前缀） |
| `wf_chain.py` | 名字串 → typeinfo → `_ZTV` → 虚函数列表 |
| `wf_ti_index.py` | 建全库 RTTI 索引 `rtti_index.json`（40146 typeinfo / 3144 虚表） |
| `wf_q.py` | 索引查询：`name` / `ti` / `fn`（某函数出现在哪些类虚表）/ `slot` |
| `wf_xref.py` | 全 `.text` ADRP 交叉引用（缓存 `adrp_cache.bin`，352549 站点，~2 秒/次） |
| `wf_vtref.py` | 目标地址的引用者（含经 GOT 中转） |
| `wf_ptr.py` | 谁指向某地址 + 前后窗口 dump |
| `wf_ptrraw.py` | 裸值 vs relocation 对照（校验"是否被初始化"） |
| `wf_callers.py` | B/BL 直接调用者 |
| `wf_gotchk.py` | GOT 槽内容核对（验证 `_ZTV` 约定） |
| `wf_imm.py` | **按 imm12 偏移扫 LDR/STR/LDRH/STRH/LDRB/STRB**（字段写者定位） |
| `DC2.java` | Ghidra 强制建函数 + 反编译 + 汇编头 |

### 反编译环境（补充）

```powershell
# 真实指令（下结论用这个）
$od="D:\toolchains\arm-gnu-toolchain-13.3.rel1-mingw-w64-i686-aarch64-none-linux-gnu\bin\aarch64-none-linux-gnu-objdump.exe"
& $od -d --start-address=0x1971480 --stop-address=0x19719c0 `
      "E:\Agent\CXDD90057-6700-FP\_unpacked\appFw_stock.so"

# Ghidra（只作参考）
$env:GHIDRA_HEADLESS_MAXMEM="8G"
& "D:\Dev\Ghidra\ghidra_12.1.4_PUBLIC\support\analyzeHeadless.bat" `
   "D:\Dev\ghidra_proj" "a6700_v200" -process "appFw_stock.so" -noanalysis `
   -scriptPath "E:\Agent\CXDD90057-6700-FP\_ghidra_scripts" `
   -postScript DC2.java <out> <Ghidra地址 = ELF va + 0x100000>...
```

### 文档链更新

| 文档 | 内容 |
|---|---|
| `docs/36` | RID→文字、CineEI 校准 |
| `docs/37` | 本文：方法论 + 规则集 + 陷阱 |
| `docs/38` | 交接（§4.5 已被 docs/39 取代） |
| **`docs/39`** | **直方图渲染路径实测：1 维 64 柱、无列轴；新工具链与坐标** |
| **`docs/00`** | **★★总索引与工作记录整合：48 篇文档总表 + 密钥/公钥清单 + 硬坐标速查 + 工具清单 + 下一步。新会话从这篇开始** |
| **`docs/40`** | **任务 1/2/3 结果：引擎直方图 = 4 通道×128 bin；`i_view_widget` 7 槽接口** |
| **`docs/41`** | A 方案精度对比（订正 26~32 列）+ B 风险量化 |
| **`docs/42`** | **规则变更（mprotect/mmap 解禁）+ Powerful6700 冲突枚举：零重叠** |
| **`docs/43`** | `.uxc` 格式定位：解析器在 `libObj.so`，classId 是 32 位常量 |
| **`docs/44`** | **★阶段性总结（先读这个）：BODYDATA 全图 + nflasha5 已找到 + 全局踩坑清单 + 下一步** |
| **`docs/45`** | **Cine EI vs 像素位移对比：12 处门禁（3 appFw + 9 WBI2）已全部验证；EI 的 7 步写入流程可直接借用** |
| **`docs/46`** | **路线 A 实机结果：写入 APPLY_OK 但菜单不出现 —— 因为改的是"开机种子"，不是运行时结构。含新陷阱：`.data.rel.ro` 运行时≠文件** |
| **`docs/47`** | Fastboot 现状 + FL23 写入计划解剖 + `/setting` 定位（nflasha7 放不下） |
| **`docs/48`** | **整盘 dump 是密文**：fastboot 视角 ≠ OS 视角，`nflasha4` 全零 |
| **`docs/52`** | **★实机勘察：`/setting` = `/dev/nflasha2`(vfat,剩6.89MB)；OS 读 `/dev/nflasha5` 即 `WBI2` 明文；完整挂载图；新坑「载荷必须快」** |

### 规则 13 · 虚表的"继承槽位"往往带符号名，先把它读出来

`_ZTV` 里**派生类没有覆盖**的槽位，是对**共享库未定义符号**的重定位，
符号名（Itanium mangling）直接给出**方法语义**：

```
_ZN2ux6wgtsys6Widget7setSizeEff                    → Widget::setSize(float,float)
_ZN2ux6wgtsys10WidgetBase7onTimerERKNS_4core2IDEm  → WidgetBase::onTimer(ID const&, unsigned long)
```

用 `_rt/wf_dump.py <_ZTV地址> <字数>` 一次读出，就得到**整张槽位名表**；
之后代码里任何 `blr [x0+off]` 都能直接翻译成方法名，不用猜。

实测 `ux::wgtsys::Widget` 槽位表见 docs/40 §1.1：槽 0–39 是 Widget/WidgetBase，
**槽 40–46 是 `i_view_widget` 的 7 个私有接口**（在基类里是 `__cxa_pure_virtual`）。

### 规则 14 · "BL 调用者 0 命中"先怀疑虚槽，再怀疑死代码

`view_histogram` 的 `update`（`0x1971a30`）BL 命中为 0 —— 因为它挂在**虚槽 42**上由框架分发。
处置顺序：
1. dump 该类的 `_ZTV`，看这个函数在**第几槽**；
2. 按规则 13 确认该槽在基类里的**名字**；
3. 两者都不成立，才考虑"没被调用"。

**不要**因为调用者扫描为 0 就下"死代码"结论。

### 规则 15 · 找字段写者用 imm12 扫描；"没有写者"也是结论

`_rt/wf_imm.py <off>` 列出全 `.text` 里所有 `LDR/STR/LDRH/STRH/LDRB/STRB` 带该 imm12 的站点。
**"某字段没有任何写入者"本身是有价值的结论**
（例：`view_histogram+0x304` 在控件层无人写 ⇒ 滚动逻辑恒为空操作）。
**局限**：不覆盖寄存器偏移形式（`strb wX,[xN,xM]`），写结论时必须声明这个边界。

### 规则 16 · 用"size 立即数"当跨模块接口的锚点

`0x32260b8: mov x2,#0x404` 紧接在调用前 → 直接给出 `out_t` = **1028 字节**；
配合随后 4 次 `memcpy(...,0x100)`，立刻还原出 `u32 status + 4×u16[128]`。

**看到 `memset / memcpy / operator new / malloc` 的立即数，一律记下来** —— 那是结构大小的硬证据，
比反编译猜字段可靠得多。
