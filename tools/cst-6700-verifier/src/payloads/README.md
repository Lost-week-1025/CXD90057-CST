# 探针载荷源码 / Probe Payload Sources

这些是 `res/payloads/` 和 `res/probes/` 里那些 `.so` 的**对应源码**。
公开它们是为了让任何人都能自行复现构建，而不是只能信任一个二进制。

## 文件

| 文件 | 作用 | 产物 |
|---|---|---|
| `probe_diff.c` | 差分位图：一次核查 ≤64 个扇区，回报位图 | `res/probes/probe_baseline_ref_*.so`、`res/payloads/probe_diff.so` |
| `probe_baseline.c` | 三态分类：逐扇区判 BEFORE / AFTER / OTHER | `res/payloads/probe_baseline.so` |
| `probe_diag.c` | 单扇区诊断：定位是哪几个 16 字节块变了 | （按需临时构建） |

配套的宿主侧生成脚本在 `../tools/`：

| 脚本 | 作用 |
|---|---|
| `make_baseline_ref_probe.py` | 从官方分区镜像算 CRC32，生成探针与 `res/baseline_ref_plan.json` |
| `gen_patch_headers.py` | 把扇区表与期望值生成为 C 头文件 |

## 构建

载荷是**位置无关、无 libc、无动态符号**的 aarch64 共享对象：

```bash
aarch64-none-linux-gnu-gcc -O2 \
  -fPIC -ffreestanding -fno-builtin -fno-stack-protector -fvisibility=hidden \
  -nostdlib -shared \
  -Wl,-init,_init -Wl,-z,defs -Wl,--no-undefined -Wl,--build-id=none \
  -Wl,-z,max-page-size=0x1000 -Wl,-z,common-page-size=0x1000 \
  -fno-asynchronous-unwind-tables -fno-unwind-tables -s \
  -I<生成的头文件目录> probe_diff.c -o probe_diff.so
```

要点：

- `-Wl,-init,_init` —— 相机服务加载 `.so` 后直接调用 `_init()`，不走构造函数表
- `-nostdlib` + 自实现 `memcpy`/`memset` —— 目标环境没有 libc
- 体积上限 **65,536 B**（服务通道 `0x4007` 单次投递上限）

## 只读性

三个载荷只调用 `openat / close / write / pread64 / fsync`，
**不含 `pwrite64`**。源码里 `O_RDWR` 与 `pwrite` 出现次数均为 0。

反汇编可复核：

```bash
aarch64-none-linux-gnu-objdump -d probe_diff.so | grep -o 'mov[[:space:]]*x8, *#0x[0-9a-f]*' | sort -u
# 期望输出只含 0x38(56) 0x39(57) 0x40(64) 0x43(67) 0x52(82)
```

## 结果通道

载荷把 16 字节摘要写到 `/tmp/jiritsu/tmmc.jit` 的 **8..23 字节**，
宿主通过服务命令 `0x4008(file 0)` 读回。载荷写出的记录固定 24 字节：
前 8 字节置零，后 16 字节为摘要。

## 许可

MIT，见仓库根 `LICENSE`。
