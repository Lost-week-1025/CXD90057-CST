#!/bin/sh
# ram_patch.sh —— 相机端 RAM 补丁（busybox 兼容，无需编译）
#
# 通道：/proc/<pid>/mem（需要 root 或放宽 ptrace_scope）
# 语义：预检全部 → 写入 → 回读确认 → 失败回滚
#
# 用法：
#   ./ram_patch.sh <pid> <table.txt> check      只预检
#   ./ram_patch.sh <pid> <table.txt> apply      预检+写入+回读
#   ./ram_patch.sh <pid> <table.txt> rollback   回滚
#
# 表格式（每行：地址 before_hex after_hex，等长）：
#   # addr        before      after
#   0x039D8391    00          01
#
# 退出码：0 成功 / 1 用法或环境错误 / 2 预检不符 / 3 写入失败已回滚 / 4 状态不明

set -u
PID="${1:-}"
TABLE="${2:-}"
ACTION="${3:-}"

if [ -z "$PID" ] || [ -z "$TABLE" ] || [ -z "$ACTION" ]; then
    echo "用法: $0 <pid> <table.txt> check|apply|rollback" >&2
    exit 1
fi
MEM="/proc/$PID/mem"
[ -r "$MEM" ] || { echo "打不开 $MEM（需要 root？）" >&2; exit 1; }
[ -f "$TABLE" ] || { echo "表不存在: $TABLE" >&2; exit 1; }

# ---------- 基础 I/O ----------
rd_hex() {  # $1=addr $2=len  → 输出连续小写十六进制
    dd if="$MEM" bs=1 skip="$1" count="$2" 2>/dev/null \
        | od -An -tx1 2>/dev/null | tr -d ' \n'
}

# 十六进制串 → 八进制转义序列串（busybox printf 最可靠）
hex_to_oct() {
    _hex="$1"
    _out=""
    while [ -n "$_hex" ]; do
        _b=$(printf '%s' "$_hex" | cut -c1-2)
        _dec=$((0x$_b))
        _out="$_out\\$(printf '%03o' "$_dec")"
        _hex=$(printf '%s' "$_hex" | cut -c3-)
    done
    printf '%b' "$_out"
}

wr_hex() {  # $1=addr $2=hex
    hex_to_oct "$2" | dd of="$MEM" bs=1 seek="$1" conv=notrunc 2>/dev/null
}

# ---------- 装载表 ----------
ENTRIES=""
COUNT=0
while read -r A B C _rest; do
    case "$A" in
        ''|'#'*) continue ;;
    esac
    [ -n "${B:-}" ] && [ -n "${C:-}" ] || continue
    # 地址统一成十进制便于算术
    if [ "${A#0x}" != "$A" ]; then A_DEC=$((A)); else A_DEC=$A; fi
    # 等长校验
    LEN_B=$(( ${#B} / 2 ))
    LEN_C=$(( ${#C} / 2 ))
    if [ "$LEN_B" -ne "$LEN_C" ] || [ "$LEN_B" -eq 0 ]; then
        echo "表项格式错误: $A $B $C" >&2
        exit 1
    fi
    ENTRIES="$ENTRIES$A_DEC $B $C $LEN_B
"
    COUNT=$((COUNT+1))
done < "$TABLE"

[ "$COUNT" -gt 0 ] || { echo "表为空" >&2; exit 1; }

# ---------- 动作 ----------
do_check() {
    echo "预检: $COUNT 条"
    _bad=0
    _i=0
    while read -r A B C L; do
        [ -n "$A" ] || continue
        _i=$((_i+1))
        _cur=$(rd_hex "$A" "$L")
        if [ "$_cur" = "$B" ]; then
            echo "  [$_i] 0x$(printf '%x' "$A")  OK"
        else
            echo "  [$_i] 0x$(printf '%x' "$A")  不符  期望 $B  实际 $_cur"
            _bad=$((_bad+1))
        fi
    done <<EOF
$ENTRIES
EOF
    if [ "$_bad" -eq 0 ]; then
        echo "结果: $COUNT/$COUNT 通过"
        return 0
    fi
    echo "结果: $((COUNT-_bad))/$COUNT 通过"
    return 2
}

do_apply() {
    do_check || { echo "预检未通过，未写入任何字节"; return 2; }
    echo ""
    echo "写入:"
    _i=0
    _applied=""
    while read -r A B C L; do
        [ -n "$A" ] || continue
        _i=$((_i+1))
        wr_hex "$A" "$C"
        _back=$(rd_hex "$A" "$L")
        if [ "$_back" != "$C" ]; then
            echo "  [$_i] 0x$(printf '%x' "$A")  回读不符（$_back != $C）→ 回滚"
            do_rollback_list "$_applied"
            return 3
        fi
        echo "  [$_i] 0x$(printf '%x' "$A")  写入并确认 OK"
        _applied="$_applied$A $B $C $L
"
    done <<EOF
$ENTRIES
EOF
    echo ""
    echo "全部写入并校验通过（$COUNT 条）"
    return 0
}

do_rollback_list() {  # $1=已写入条目列表
    _n=0
    while read -r A B C L; do
        [ -n "$A" ] || continue
        wr_hex "$A" "$B"
        _back=$(rd_hex "$A" "$L")
        if [ "$_back" = "$B" ]; then
            echo "    回滚 0x$(printf '%x' "$A") OK"
            _n=$((_n+1))
        else
            echo "    回滚 0x$(printf '%x' "$A") 失败（$_back）"
        fi
    done <<EOF
$1
EOF
    echo "  已回滚 $_n 条"
}

do_rollback() {
    echo "回滚: $COUNT 条"
    _n=0
    while read -r A B C L; do
        [ -n "$A" ] || continue
        _cur=$(rd_hex "$A" "$L")
        if [ "$_cur" = "$C" ]; then
            wr_hex "$A" "$B"
            _back=$(rd_hex "$A" "$L")
            if [ "$_back" = "$B" ]; then
                echo "  [0x$(printf '%x' "$A")] 已还原"
                _n=$((_n+1))
            else
                echo "  [0x$(printf '%x' "$A")] 还原后回读不符"
            fi
        elif [ "$_cur" = "$B" ]; then
            echo "  [0x$(printf '%x' "$A")] 本来就是原值"
        else
            echo "  [0x$(printf '%x' "$A")] 内容异常，跳过"
        fi
    done <<EOF
$ENTRIES
EOF
    echo "回滚完成，已还原 $_n 条"
    return 0
}

case "$ACTION" in
    check)    do_check;    exit $? ;;
    apply)    do_apply;    exit $? ;;
    rollback) do_rollback; exit $? ;;
    *) echo "未知动作: $ACTION" >&2; exit 1 ;;
esac
