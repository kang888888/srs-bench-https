# WSL 网络监控指南

## 概述

在 WSL 中运行 `sb_http_load` 进行压测时，需要监控网络流量、连接数、带宽使用等指标。本文档介绍 WSL 环境下的网络监控方法。

## 1. 实时网络流量监控

### iftop（推荐）

**安装**：
```bash
sudo apt update
sudo apt install iftop
```

**使用**：
```bash
# 监控所有网络接口
sudo iftop

# 监控特定接口（通常是 eth0）
sudo iftop -i eth0

# 显示端口号
sudo iftop -P

# 组合使用
sudo iftop -i eth0 -P
```

**快捷键**：
- `P` - 显示/隐藏端口
- `S` - 显示/隐藏源端口
- `D` - 显示/隐藏目标端口
- `T` - 切换显示模式（单行/两行/三行）
- `s` - 按源排序
- `d` - 按目标排序
- `q` - 退出

### nload

**安装**：
```bash
sudo apt install nload
```

**使用**：
```bash
# 监控所有接口
nload

# 监控特定接口
nload eth0

# 刷新间隔（毫秒）
nload -t 200
```

### vnstat（流量统计）

**安装**：
```bash
sudo apt install vnstat
```

**使用**：
```bash
# 实时监控
vnstat -l -i eth0

# 查看统计
vnstat -d  # 按天
vnstat -h  # 按小时
vnstat -m  # 按月
```

## 2. 网络连接监控

### netstat

**查看所有连接**：
```bash
# 查看所有 TCP 连接
netstat -ant

# 查看所有 UDP 连接
netstat -anu

# 查看监听端口
netstat -tlnp

# 统计连接数
netstat -ant | grep ESTABLISHED | wc -l
```

**实时监控连接数**：
```bash
# 每秒刷新一次，显示 ESTABLISHED 连接数
watch -n 1 'netstat -ant | grep ESTABLISHED | wc -l'

# 显示连接详情
watch -n 1 'netstat -ant | grep ESTABLISHED'
```

### ss（推荐，比 netstat 更快）

**查看连接**：
```bash
# 查看所有 TCP 连接
ss -ant

# 查看 ESTABLISHED 连接
ss -ant | grep ESTABLISHED

# 统计连接数
ss -ant | grep ESTABLISHED | wc -l

# 按状态分组统计
ss -ant | awk '{print $1}' | sort | uniq -c

# 查看监听端口
ss -tlnp
```

**实时监控**：
```bash
# 每秒显示连接数
watch -n 1 'ss -ant | grep ESTABLISHED | wc -l'

# 显示连接详情和统计
watch -n 1 'ss -ant | grep ESTABLISHED && echo "---" && ss -ant | awk "{print \$1}" | sort | uniq -c'
```

### lsof（查看进程网络连接）

```bash
# 查看特定进程的网络连接
lsof -i -P -n | grep sb_http_load

# 查看特定端口的连接
lsof -i :80

# 统计连接数
lsof -i -P -n | grep sb_http_load | wc -l
```

## 3. 带宽使用监控

### iptraf-ng（交互式网络监控）

**安装**：
```bash
sudo apt install iptraf-ng
```

**使用**：
```bash
sudo iptraf-ng
```

菜单选项：
- `General interface statistics` - 接口统计
- `Detailed interface statistics` - 详细接口统计
- `Statistical breakdowns` - 统计分类
- `LAN station monitor` - LAN 站点监控

### bmon（带宽监控）

**安装**：
```bash
sudo apt install bmon
```

**使用**：
```bash
# 监控所有接口
bmon

# 监控特定接口
bmon -p eth0

# 文本模式
bmon -o format:fmt='$(element:name) $(attr:rxrate:bytes) $(attr:txrate:bytes)\n'
```

## 4. 系统资源监控

### htop（进程和资源监控）

**安装**：
```bash
sudo apt install htop
```

**使用**：
```bash
htop
```

可以查看：
- CPU 使用率
- 内存使用
- 进程列表
- 网络活动（需要配置）

### nethogs（按进程显示网络使用）

**安装**：
```bash
sudo apt install nethogs
```

**使用**：
```bash
# 监控所有接口
sudo nethogs

# 监控特定接口
sudo nethogs eth0

# 刷新间隔（秒）
sudo nethogs -d 1
```

**显示内容**：
- 进程名
- 发送速度（KB/s）
- 接收速度（KB/s）
- 总流量

## 5. 综合监控脚本

### 创建监控脚本

创建 `monitor_network.sh`：

```bash
#!/bin/bash

# 网络监控脚本
# 用法: ./monitor_network.sh [接口名，默认 eth0]

INTERFACE=${1:-eth0}
REFRESH=1

echo "=== 网络监控 - 接口: $INTERFACE ==="
echo "按 Ctrl+C 退出"
echo ""

while true; do
    clear
    echo "=== $(date) ==="
    echo ""
    
    # 连接数统计
    echo "--- TCP 连接统计 ---"
    ss -ant | awk '{print $1}' | sort | uniq -c | sort -rn
    ESTABLISHED=$(ss -ant | grep ESTABLISHED | wc -l)
    echo "ESTABLISHED 连接数: $ESTABLISHED"
    echo ""
    
    # 网络流量（需要安装 ifstat）
    if command -v ifstat &> /dev/null; then
        echo "--- 网络流量 (KB/s) ---"
        ifstat -i $INTERFACE -t 1 1 | tail -1
    fi
    echo ""
    
    # 接口统计
    echo "--- 接口统计 ---"
    cat /proc/net/dev | grep $INTERFACE
    echo ""
    
    # 进程网络连接
    if pgrep -x sb_http_load > /dev/null; then
        echo "--- sb_http_load 连接数 ---"
        PID=$(pgrep -x sb_http_load | head -1)
        lsof -p $PID 2>/dev/null | grep -i tcp | wc -l
    fi
    
    sleep $REFRESH
done
```

**使用**：
```bash
chmod +x monitor_network.sh
./monitor_network.sh eth0
```

### 使用 ifstat（简单流量监控）

**安装**：
```bash
sudo apt install ifstat
```

**使用**：
```bash
# 监控所有接口
ifstat

# 监控特定接口，每秒刷新
ifstat -i eth0 -t 1

# 显示详细信息
ifstat -i eth0 -d 1
```

## 6. WSL 特定注意事项

### 查看 WSL 网络接口

```bash
# 查看所有网络接口
ip addr show

# 或
ifconfig -a

# WSL2 通常使用 eth0
ip link show
```

### WSL2 网络性能

WSL2 使用虚拟网络，性能可能略低于原生 Linux。监控时注意：
- 网络延迟可能略高
- 带宽可能受 Windows 主机限制
- 建议在 Windows 端也监控网络

### Windows 端监控

在 Windows PowerShell 中：

```powershell
# 查看网络统计
Get-NetTCPConnection | Measure-Object | Select-Object Count

# 查看网络流量（需要管理员权限）
Get-Counter "\Network Interface(*)\Bytes Total/sec"

# 使用资源监视器
resmon
```

## 7. 压测时的监控建议

### 同时运行多个监控工具

**终端 1 - 运行压测**：
```bash
./objs/sb_http_load -c 1000 -r "http://..." -t 0 -d 0.0 -m 30.0
```

**终端 2 - 监控连接数**：
```bash
watch -n 1 'ss -ant | grep ESTABLISHED | wc -l'
```

**终端 3 - 监控流量**：
```bash
sudo iftop -i eth0 -P
```

**终端 4 - 监控进程网络**：
```bash
sudo nethogs eth0
```

### 关键指标

1. **连接数**：
   ```bash
   ss -ant | grep ESTABLISHED | wc -l
   ```
   - 应该接近并发数（`-c` 参数值）

2. **带宽使用**：
   ```bash
   ifstat -i eth0 -t 1
   ```
   - 观察发送/接收速度

3. **错误连接**：
   ```bash
   ss -ant | grep -E 'TIME_WAIT|CLOSE_WAIT' | wc -l
   ```
   - 应该较少

4. **进程连接**：
   ```bash
   lsof -p $(pgrep -x sb_http_load) | grep -i tcp | wc -l
   ```
   - 查看压测进程的连接数

## 8. 快速监控命令集合

```bash
# 一键监控脚本
#!/bin/bash
echo "=== 网络监控 ==="
echo "连接数: $(ss -ant | grep ESTABLISHED | wc -l)"
echo "sb_http_load 进程数: $(pgrep -x sb_http_load | wc -l)"
if pgrep -x sb_http_load > /dev/null; then
    PID=$(pgrep -x sb_http_load | head -1)
    echo "进程 $PID 的连接数: $(lsof -p $PID 2>/dev/null | grep -i tcp | wc -l)"
fi
echo "网络接口统计:"
cat /proc/net/dev | grep -E "eth0|wlan0" | awk '{print $1, "RX:", $2/1024/1024 "MB", "TX:", $10/1024/1024 "MB"}'
```

保存为 `quick_monitor.sh`，使用：
```bash
chmod +x quick_monitor.sh
watch -n 1 ./quick_monitor.sh
```

## 9. 推荐工具组合

### 轻量级监控
- `ss` + `watch` - 连接数监控
- `ifstat` - 流量监控
- `htop` - 系统资源

### 详细监控
- `iftop` - 实时流量分析
- `nethogs` - 按进程监控
- `iptraf-ng` - 综合网络监控

### 专业监控
- `tcpdump` - 抓包分析
- `wireshark` - 深度分析（需要 X11）
- `iperf3` - 带宽测试

## 10. 故障排查

### 连接数过多
```bash
# 查看连接状态分布
ss -ant | awk '{print $1}' | sort | uniq -c

# 查看 TIME_WAIT 连接（可能表示连接未正常关闭）
ss -ant | grep TIME_WAIT | wc -l
```

### 带宽不足
```bash
# 查看接口带宽限制
ethtool eth0

# 查看实际使用
ifstat -i eth0 -t 1
```

### 进程连接异常
```bash
# 查看进程的所有连接
lsof -p $(pgrep -x sb_http_load) -i

# 查看连接详情
ss -antp | grep sb_http_load
```

## 总结

**推荐监控方案**：
1. **连接数**：`watch -n 1 'ss -ant | grep ESTABLISHED | wc -l'`
2. **流量**：`sudo iftop -i eth0 -P` 或 `ifstat -i eth0 -t 1`
3. **进程网络**：`sudo nethogs eth0`
4. **系统资源**：`htop`

**快速检查**：
```bash
# 一键查看关键指标
echo "连接数: $(ss -ant | grep ESTABLISHED | wc -l)" && \
echo "sb_http_load 进程: $(pgrep -x sb_http_load | wc -l)" && \
ifstat -i eth0 -t 1 1 | tail -1
```
