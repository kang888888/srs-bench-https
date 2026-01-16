#!/bin/bash

# =================================================================
# 系统实时监控脚本 - 每秒一行输出版
# 功能：实时网速、累计流量、CPU使用率、内存占用
# =================================================================

# --- 颜色定义 ---
G='\033[0;32m' # 绿色 (下行)
B='\033[0;34m' # 蓝色 (上行)
Y='\033[1;33m' # 黄色 (表头)
C='\033[0;36m' # 青色 (信息)
R='\033[0;31m' # 红色 (高负载)
NC='\033[0m'    # 重置颜色

# --- 自动获取默认网卡 ---
INTERFACE=${1:-$(ip route | grep default | awk '{print $5}' | head -n1)}

# 检查网卡有效性
if [ ! -f "/sys/class/net/$INTERFACE/statistics/rx_bytes" ]; then
    echo -e "${R}错误: 找不到网卡 $INTERFACE ${NC}"
    exit 1
fi

# --- 格式化单位函数 ---
format_unit() {
    local val=$1
    local type=$2 # "speed" 或 "size"
    local suffix=""
    [[ "$type" == "speed" ]] && suffix="/s"

    awk -v n="$val" -v s="$suffix" 'BEGIN {
        if (n >= 1073741824) printf "%.2fGB%s", n/1073741824, s;
        else if (n >= 1048576) printf "%.2fMB%s", n/1048576, s;
        else if (n >= 1024) printf "%.2fKB%s", n/1024, s;
        else printf "%dB%s", n, s;
    }'
}

# --- 获取实时 CPU 使用率 ---
get_cpu_usage() {
    local stat_line=($(head -n1 /proc/stat))
    local idle=${stat_line[4]}
    local total=0
    for i in "${stat_line[@]:1}"; do total=$((total + i)); done

    if [[ -n $prev_total ]]; then
        local diff_idle=$((idle - prev_idle))
        local diff_total=$((total - prev_total))
        # 避免除以零
        [[ $diff_total -eq 0 ]] && echo "0.0" || awk -v t=$diff_total -v i=$diff_idle 'BEGIN {printf "%.1f", 100 * (1 - i/t)}'
    else
        echo "0.0"
    fi

    prev_idle=$idle
    prev_total=$total
}

# --- 脚本初始化显示 ---
echo -e "${C}>>> 正在监控网卡: ${Y}$INTERFACE${NC}"
echo -e "${C}>>> 提示: 每秒更新一次, Ctrl+C 退出监控${NC}"
echo ""
printf "${Y}%-10s │ %-12s │ %-12s │ %-12s │ %-12s │ %-6s │ %-6s${NC}\n" \
       "当前时间" "下行速度" "上行速度" "累计下载" "累计上传" "CPU" "MEM"
echo "────────────────────────────────────────────────────────────────────────────────────────"

# --- 流量统计基准 ---
BASE_RX=$(cat /sys/class/net/$INTERFACE/statistics/rx_bytes)
BASE_TX=$(cat /sys/class/net/$INTERFACE/statistics/tx_bytes)
LAST_RX=$BASE_RX
LAST_TX=$BASE_TX
LAST_TIME=$(date +%s.%N)

# --- 主循环 ---
while true; do
    # 精确等待 1 秒
    sleep 1

    # 获取当前原始数据
    CURR_RX=$(cat /sys/class/net/$INTERFACE/statistics/rx_bytes)
    CURR_TX=$(cat /sys/class/net/$INTERFACE/statistics/tx_bytes)
    CURR_TIME=$(date +%s.%N)

    # 计算时间差和速度
    # 使用 awk 处理浮点运算，防止语法错误
    TIME_DIFF=$(awk -v c=$CURR_TIME -v l=$LAST_TIME 'BEGIN {d=c-l; print (d<0.001?1:d)}')
    RX_SPEED=$(awk -v c=$CURR_RX -v l=$LAST_RX -v t=$TIME_DIFF 'BEGIN {print (c-l)/t}')
    TX_SPEED=$(awk -v c=$CURR_TX -v l=$LAST_TX -v t=$TIME_DIFF 'BEGIN {print (c-l)/t}')

    # 计算累计量
    TOTAL_RX=$((CURR_RX - BASE_RX))
    TOTAL_TX=$((CURR_TX - BASE_TX))

    # 获取系统负载
    CPU_VAL=$(get_cpu_usage)
    MEM_VAL=$(free | awk '/Mem:/ {printf "%.1f", $3/$2 * 100}')

    # 格式化字符串输出
    STR_TIME=$(date +%H:%M:%S)
    STR_RX_S=$(format_unit "$RX_SPEED" "speed")
    STR_TX_S=$(format_unit "$TX_SPEED" "speed")
    STR_RX_T=$(format_unit "$TOTAL_RX" "size")
    STR_TX_T=$(format_unit "$TOTAL_TX" "size")

    # 颜色警报 (CPU > 80% 或 MEM > 90% 变红)
    C_COLOR=$NC; [[ $(awk -v n="$CPU_VAL" 'BEGIN{print (n>80?1:0)}') -eq 1 ]] && C_COLOR=$R
    M_COLOR=$NC; [[ $(awk -v n="$MEM_VAL" 'BEGIN{print (n>90?1:0)}') -eq 1 ]] && M_COLOR=$R

    # --- 用心的一行展示 ---
    printf "%-10s │ ${G}%12s${NC} │ ${B}%12s${NC} │ %12s │ %12s │ ${C_COLOR}%5s%%${NC} │ ${M_COLOR}%5s%%${NC}\n" \
           "$STR_TIME" "$STR_RX_S" "$STR_TX_S" "$STR_RX_T" "$STR_TX_T" "$CPU_VAL" "$MEM_VAL"

    # 更新旧值
    LAST_RX=$CURR_RX
    LAST_TX=$CURR_TX
    LAST_TIME=$CURR_TIME
done