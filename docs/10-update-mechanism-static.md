# 10 · 更新/版本/看门狗机制 —— 静态分析进展（2026-12-03）

> 数据来源：`_unpacked/nflasha15.img`（AP 根 ext2，642 MB）+ `appFw_stock.so` + 载荷 `相机只读引导.bin`
> 方法：ext2 直读 + 字符串定位 + 反汇编（capstone）

---

## 一、`/bin/up.sh`（6,572 B）—— 整套更新/模式机制

### 1.1 模式标志文件

全部位于 **`/setting/updater/`**（`/setting` = `nflasha2`，独立 vfat）：

| 文件 | 模式 | mode_num | 说明 |
|---|---|---:|---|
| `mode` | Updater / UFP | 4 | 基础更新模式 |
| `mode1` | — | — | 正常模式下同时创建 |
| `mode3` | **Service mode** | 3 | 服务模式 |
| `mode4` | Keepbackup | — | 保留备份 |
| `mode5` | MS Crypt | 5 | |
| **`mode6`** | **Version Skip** | 6 | **版本跳过** |
| `mode7` | File Crypt | 7 | |

### 1.2 模式如何生效

```sh
ud_send_lsi.elf $mode_num
```

**模式号通过 `ud_send_lsi.elf` 通知 LSI（启动侧）** ✓ —— 文件只是"下一次启动"的标记，真正执行在 bootloader 侧 ✓

### 1.3 版本号：`dat4` + `ud_datcnv.elf`

```sh
ud_datcnv.elf -d -i /setting/updater/dat4 -o /tmp_updater/upcurver -a   # 解码
echo "$_newver" > /tmp_updater/upnewver
ud_datcnv.elf -e -i /tmp_updater/upnewver -o /setting/updater/dat4 -a   # 编码回写
```

| 项 | 结论 |
|---|---|
| 版本存储 | **`/setting/updater/dat4`**（编码后） |
| 编解码工具 | **`ud_datcnv.elf`** |
| 格式校验 | 版本串必须 **4 字符**（`${#_newver} -eq 4`）✓ |
| 风险 | `-o` 直接覆盖写，**无原子性**（无临时文件+rename）✗ |

### 1.4 机型/区域

| 文件 | 字段 | 位置 |
|---|---|---|
| `dat2` | model | **`/dev/nflasha1` 的 vfat 根** |
| `dat3` | region | 同上 |

`func_modmod` / `func_modreg` 通过 `ud_datcnv.elf` 编解码后写回 ✓（8 字符值 ✓）

> **重要**：`dat2`/`dat3` 在 **nflasha1**（vfat 分区）✓ —— 这解释了为什么 nflasha1 是 fat 类型 ✓

---

## 二、`func_cons` —— 揭示了一个硬件调试通道 ⭐

```sh
mount -t vfat /dev/nflasha1 /tmp_updater/upmnt
sed -e 's/console=ttyAMA0,460800n8 amba2.console=1/console=ttynull/g' \
    /tmp_updater/upmnt/boot/kemco.txt > .../kemco_new.txt
```

**内核命令行支持：**

```
console=ttyAMA0,460800n8     ← 主串口控制台，460800 8N1
amba2.console=1              ← 第二个 console 使能
```

| 含义 | 说明 |
|---|---|
| **相机硬件上有 UART 控制台** | `ttyAMA0` = PL011 UART ✓ |
| 可用 `up.sh` 的 `debug`/`consoff` 标记切换 | `/setting/updater/debug` → 开；`consoff` → 关 |
| 对逆向的价值 | **如果接得出这根 UART，就能看到 bootloader/kernel 的完整启动日志** ⭐⭐⭐ |

> 这是本次静态分析里**最有价值的新线索**：我们一直在猜相机启动到哪一步，而它自己可能在 UART 上打印 ✗

---

## 三、版本读取代码在 appFw

在 `nflasha15.img` 里搜到：

```
/setting/updater/dat4
[UDTR0604] UD_GET_DEFINFO can not open version file : (ret = %d)
[UDTR0604] UD_GET_DEFINFO can not read
```

| 结论 | 依据 |
|---|---|
| 读 `dat4` 的函数是 **`UD_GET_DEFINFO`** | 日志标签 `UDTR0604` |
| 代码在 **`appFw.so`**（在 nflasha15 里） | 字符串位置 |
| 与 HANDOFF 附录 A 的"版本三元组"一致 | ②=dat4 ✓ |

---

## 四、`ud_datcnv.elf`（10,248 B）—— 无加密

| 观察 | 结论 |
|---|---|
| 只链接 libc（fopen/fread/fwrite/getopt）| **不是加密算法** ✓ |
| 无 libcrypto/libssl | 是**简单混淆**（XOR/置换一类）✓ |
| 动态链接 AArch64 | 需 `ld-linux-aarch64.so.1` |

**下一步**：capstone 反汇编它（10 KB，很小），定位 `-d`/`-e` 两个分支的变换逻辑 ✓
拿到之后就能**离线解出 `dat4`**（需要一份真实样本 → 见 §六）

---

## 五、看门狗：AP 层没有，问题在别处

| 搜索 | 结果 |
|---|---|
| `nflasha15.img` 里 `watchdog` | 18 处，**全是 WiFi 的 `phy_watchdog`** ✗ |
| `/dev/watchdog` / `WDIOC_*` | **0 处** ✗ |
| `appFw_stock.so` 里 `watchdog` | 0 处 ✗ |

### 载荷反汇编（`相机只读引导.bin`，20,992 B）

```
FE020000  mrs  x0, mpidr_el1      多核：只有 core0 继续，其余 wfe
FE020008  cbz  x0, 0xFE020014
FE020014  ldr  x0, [FE020040]     ← 栈指针（数据表）
FE02001C  ldr  x0, [FE020048]     ← bss 起
FE020020  ldr  x1, [FE020050]     ← bss 止
FE02002C  str  xzr, [x0], #8      清 bss
FE020034  bl   0xFE020104         ← C 入口
FE020038  bl   0xFE023BC0
FE02003C  b    .                  死循环
```

- 共 5,248 条指令 ✓
- **没有直接写 SoC 寄存器窗口**（只有 3 处 `ldr` 取数据表）✗
- → USB / WDT 都是**通过指针访问**（基址在数据表里）✓

**因此**：4 分钟的限制**大概率来自 bootloader/SoC 的 WDT**（AP 层无痕迹）✗
"看门狗注入"要生效，得看**载荷能否喂/关 WDT** —— 这需要继续 RE 载荷的数据表 ✓

---

## 六、下一步（静态优先，按价值排）

| # | 目标 | 材料 | 产出 |
|---|---|---|---|
| **1** | 反汇编 `ud_datcnv.elf` | 已有 ✓ | `dat4` 编解码算法 ✓ |
| **2** | 反汇编载荷的数据表 | 已有 ✓ | USB 基址 / **WDT 基址** ✓ → 判断能否关看门狗 |
| 3 | `appFw.so` 里 `UDTR0604` 附近反汇编 | 已有 ✓ | 版本比较逻辑（识别阶段）✓ |
| **4** | **小窗口 fastboot 读取**：`nflasha2`（20 MiB）| **需相机** | `dat4`/`mode*`/`dat2`/`dat3` 真实样本 ✓ |
| 5 | 小窗口读取：`nflasha1` 头部 512 KB | 需相机 | `boot/kemco.txt`（确认 console 参数真实值）✓ |

> 4、5 两项都只要几秒（20 MiB ≈ 1.5 s），**必须在 4 分钟窗口内完成** ✓

---

## 七、一个战略判断

**UART 控制台（`ttyAMA0 @ 460800`）可能是比 fastboot 更重要的发现。**

理由：

| | fastboot | UART |
|---|---|---|
| 窗口 | ~4 分钟 ✗ | 全程 |
| 内容 | 只读分区（密文 ✗） | **bootloader/kernel 的完整日志** ✓ |
| 前提 | 注入成功 + USB 合成 | 找到测试点 + 焊线 |

如果相机在启动时打印"校验失败/进入某模式"的日志，**之前所有关于"识别阶段"的猜测都能直接证实或证伪** ✓

**建议把"找 UART 测试点"列为与"看门狗注入"同级的探索方向。**

---

## 八、反汇编成果（2026-12-04 补）

### 8.1 `ud_datcnv.elf` —— `dat4` 的编解码算法

| 项 | 值 |
|---|---|
| 代码规模 | `.text` **1,504 B / 376 条指令** ✓ 极小 |
| getopt 串 | `ahvedi:o:`（`-e` 编码 / `-d` 解码 / `-i` 输入 / `-o` 输出 / `-a` 参数） |
| 文件模式 | `"rb"` / `"w+"` |
| **加密库** | **无**（只链 libc）✓ |

**核心变换（0x400C38 起）**：

```asm
ldurb w1, [x26, #-1]      ; 取前一个字符
ubfiz w3, w1, #4, #4      ; (char & 0xF) << 4
ldrb  w1, [x26], #2       ; 取当前字符，指针 +2
and   w1, w1, #0xf        ; char & 0xF
add   w1, w1, w3          ; 拼成一个字节
strb  w1, [x0], #-1       ; 倒序写入
```

| 结论 | 说明 |
|---|---|
| 算法 | **两字符 → 一字节**（取各自低 4 位拼接） |
| 字节序 | **反转**（全程 `strb ..., [x0], #-1`） |
| 缓冲 | 栈上 16 字节（`sp+0x70`） |
| 性质 | **混淆，不是加密** ✓ 完全可逆 ✓ |

> 例：`"2.00"` → `'2'(0x32)`,`'.'(0x2E)` → `0x2E`；`'0'`,`'0'` → `0x00`；倒序 → `00 2E` ✓

**风险提示**：`up.sh` 用 `-o` 直接覆盖 `dat4`，**无原子性** ✗ —— 写入中途断电会留下损坏的版本记录。

### 8.2 载荷（`相机只读引导.bin`）—— 结构与隐藏命令

**入口与内存布局**（`0xFE020000`）：

```
0xFE020000  mrs x0, mpidr_el1      仅 core0 继续，其余 wfe
0xFE020014  ldr x0, [0xFE020040]   栈顶 = 0xFE0272A0
0xFE020048/4C  bss = 0xFE025200 .. 0xFE0252A0
0xFE020034  bl 0xFE020104          C 入口
0xFE020038  bl 0xFE023BC0
0xFE02003C  b .                    死循环（永不返回）
```

**全部字符串（关键部分）**：

| 地址 | 内容 |
|---|---|
| 0x4F48 | `AP-only read candidate: command unavailable` |
| 0x4F74 | `version` / `product` / `serialno` / `max-download-size` / `downloadsize` |
| 0x4FAC | `nflasha` |
| 0x4FB4 | `0123456789abcdef`（hex 表） |
| 0x4FD4 | `nflashaB0` / `nflashaB1` |
| 0x4FE8 | `A6700 AP-only read candidate: getvar, upload` |
| **0x5015** | `oem partition; oem partition dump nflasha[B0/B1] [off [size]];` **`oem dumpbrom`** |
| 0x5075 | `usage: oem partition dump <name> [<off> [<size>]]` |
| 0x50A7 | `nothing armed (try: oem partition dump <name>)` |
| **0x50D6** | `cetus upload stalled at` |
| **0x50F3** | `ep0 SETUP arm failed, depcmd` |
| **0x5110** | `ep0 init failed after bus reset, depcmd` |

**从这些字符串能确定的事**：

| # | 结论 | 依据 |
|---|---|---|
| 1 | USB 控制器是 **Synopsys DWC3** | `depcmd`（Device Endpoint Command）、`ep0 SETUP arm` |
| 2 | 控制器代号 **"cetus"** | 错误串 `cetus upload stalled at` |
| 3 | 还存在一个未公开命令 **`oem dumpbrom`** ⭐ | 0x5015 字符串 |
| 4 | 命令白名单：`getvar` / `upload` / `oem partition` / `oem partition dump` / `oem dumpbrom` | 上述字符串 |

**关于看门狗**：

| 观察 | 结论 |
|---|---|
| 全文件无 `watchdog`/`wdt` 字符串 | 载荷不主动喂狗 ✗ |
| 无页对齐的 SoC 外设地址（0xE0000000+） | 基址是**运行时构造**的 ✓ |
| 入口只清 bss 就跳 C 入口 | 无硬件预初始化 ✓ |

→ **载荷不碰看门狗** ✓ 因此 4 分钟限制来自**别的层**（bootloader 或 LSI 侧）✗
→ "看门狗注入"需要在**载荷里新增**喂狗代码，前提是先找到 WDT 基址（DWC3 基址的构造方式能给出线索 ✓）

### 8.3 `appFw.so` 里 `UDTR0604` 的定位策略（下一步）

`appFw.so` 89 MB，全量反汇编约需 5 分钟（capstone）。策略：

1. 取 `/setting/updater/dat4` 字符串在 `.rodata` 的 vaddr ✓
2. 反汇编 `.text`，收集所有 `adrp + add` 组合 ✓
3. 命中该 vaddr 的点就是引用者 ✓ → 反汇编其所属函数 ✓
4. 目标：确认 **`UD_GET_DEFINFO` 如何比较版本**（`strcmp`？数值？） ✓
