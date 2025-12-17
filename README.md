# 高级计算机网络技术 - 实验二（Socket 编程）README

本目录包含实验二的 TCP / UDP / Ping / Traceroute 示例程序，以及对应的运行截图压缩包。

---

## 1. 目录结构（示例）

> 你在 VS Code 中的目录大致如下（实际以你的文件为准）：

- `TCP/`
  - `tcp_server.c`：TCP 服务器（监听、accept、收发回显）
  - `tcp_client.c`：TCP 客户端（connect、发送、接收回显）
- `UDP/`
  - `udp_server.c`：UDP 服务器（recvfrom/sendto 回显）
  - `udp_client.c`：UDP 客户端（sendto/recvfrom 回显）
- `Ping/`
  - `ping.c`：基于 Raw Socket 的 ICMP Ping（需要管理员权限）
- `Traceroute/`
  - `Traceroute.c`：UDP 探测 + Raw ICMP 接收的 Traceroute（兼容 macOS/BSD 的“可能不带外层 IP 头”情况）
- `network_lab2_screenshots_renamed.zip`：运行截图（已重命名）

---

## 2. 各实验文件说明

### 2.1 TCP：`tcp_server.c` / `tcp_client.c`
- **目标**：验证 TCP 是**面向连接**协议，掌握典型流程：
  - Client：`socket()` → `connect()`（三次握手）→ `send()/recv()`
  - Server：`socket()` → `bind()` → `listen()` → `accept()` → `recv()/send()`
- **功能**：简单 **Echo**（客户端发一行，服务端回显同一行）

### 2.2 UDP：`udp_server.c` / `udp_client.c`
- **目标**：掌握 UDP 的无连接收发：
  - Server：`socket()` → `bind()` → `recvfrom()/sendto()`
  - Client：`socket()` → `sendto()/recvfrom()`
- **功能**：简单 **Echo**（客户端发一行，服务端回显同一行）

### 2.3 Ping：`ping.c`
- **目标**：理解 ICMP Echo Request/Reply 的构造与接收，掌握 Raw Socket：
  - `socket(AF_INET, SOCK_RAW, IPPROTO_ICMP)`
  - 组装 ICMP 报文、计算 checksum、发送、接收并解析回包
- **功能**：输出每次回包的 `icmp_seq / ttl / rtt(ms)`。
- **注意**：Raw Socket 通常需要管理员权限（`sudo`）。

### 2.4 Traceroute：`Traceroute.c`
- **目标**：理解 Traceroute 原理：
  - 逐 hop 增大 TTL（`setsockopt(IP_TTL)`）
  - 每 hop 发送 UDP 探测包（目的端口从 33434 起）
  - 用 Raw Socket 接收 ICMP：
    - `Time Exceeded`：还未到终点
    - `Destination Unreachable (Port Unreachable)`：到达终点
- **兼容性修复点**：在 macOS/BSD 上 raw ICMP `recvfrom()` 返回的数据**可能不包含外层 IP 头**，代码对两种格式做了兼容处理。
- **注意**：Raw Socket 同样需要管理员权限（`sudo`）。

---

## 3. 如何编译与运行

下面以 macOS / Linux 终端为例（`gcc` 可替换为 `clang`）。

> **编译参数建议**：`-O2 -Wall`（注意是大写字母 O，不是数字 0）

### 3.1 TCP 编译与运行
进入 `TCP/` 目录后：

```bash
gcc -O2 -Wall tcp_server.c -o tcp_server
gcc -O2 -Wall tcp_client.c -o tcp_client
```

**终端 1（启动服务端）**：
```bash
./tcp_server 9000
```

**终端 2（启动客户端）**：
```bash
./tcp_client 127.0.0.1 9000
```

在客户端输入一行文字回车，应该看到 `echo:` 回显；服务端应打印 `recv:` 内容。

---

### 3.2 UDP 编译与运行
进入 `UDP/` 目录后：

```bash
gcc -O2 -Wall udp_server.c -o udp_server
gcc -O2 -Wall udp_client.c -o udp_client
```

**终端 1（启动服务端）**：
```bash
./udp_server 9000
```

**终端 2（启动客户端）**：
```bash
./udp_client 127.0.0.1 9000
```

输入一行文字回车，客户端应看到 `echo:`，服务端应显示来源 IP/端口和收到的文本。

---

### 3.3 Ping 编译与运行
进入 `Ping/` 目录后：

```bash
gcc -O2 -Wall ping.c -o ping
```

运行（需要管理员权限）：
```bash
sudo ./ping -c 4 -i 1 -s 56 8.8.8.8
```

输出示例（每行一条回包）：
- `icmp_seq=...`
- `ttl=...`
- `time=... ms`

---

### 3.4 Traceroute 编译与运行
进入 `Traceroute/` 目录后：

```bash
gcc -O2 -Wall Traceroute.c -o Traceroute
```

运行（需要管理员权限）：
```bash
sudo ./Traceroute -n 8.8.8.8
```

参数说明：
- `-n`：只显示数字 IP（不做反向解析，速度更快更稳定）
- `-m <max_hops>`：最大跳数（默认 30）
- `-q <probes>`：每跳探测次数（默认 3）
- `-w <sec>`：每次等待超时秒数（默认 2）
- `-p <base_port>`：起始目的端口（默认 33434）

---

## 4. 运行截图压缩包说明

压缩包：`network_lab2_screenshots_renamed.zip`

其中图片命名与内容对应关系如下：

- `01_TCP_Client_Echo.png`：TCP 客户端连接与回显输出
- `02_TCP_Server_Recv.png`：TCP 服务端监听、accept 以及收到数据输出
- `03_UDP_Server_Recvfrom.png`：UDP 服务端 `recvfrom` 收到客户端数据
- `04_UDP_Client_Echo.png`：UDP 客户端发送并收到 `echo` 回显
- `05_Ping_ICMP_Output.png`：Ping 程序对 `8.8.8.8` 的回包输出（含 RTT）
- `06_Traceroute_UDP_Timeout.png`：Traceroute 运行时出现 `* * *` 超时的情况（用于展示问题现象/对比）
- `07_System_Traceroute_ICMP.png`：系统自带 `traceroute -I` 的运行结果（用于对比验证网络可达）

> 如果你的报告需要“问题与修复”章节：可以用 `06` 作为“未修复/环境限制”的现象截图，用 `07` 作为对照，再补充你修复后程序的成功运行截图（建议另外再截一张）。

---

## 5. 常见问题（FAQ）

1) **为什么编译命令里是 `-O2` 而不是 `-02`？**  
`-O2` 的 `O` 是字母，表示优化等级；`-02` 会被当成未知参数。

2) **为什么 Ping / Traceroute 需要 sudo？**  
因为使用了 Raw Socket（`SOCK_RAW`），多数系统要求管理员权限。

3) **Traceroute 显示 `* * *` 超时怎么办？**  
可能是网络/防火墙丢弃 ICMP 回包；也可能是系统返回的 raw ICMP 数据格式差异导致解析失败。修复版 `Traceroute.c` 已对 macOS/BSD 常见格式做兼容处理。

---

如需生成实验报告模板（目的/原理/关键代码/运行结果/问题分析），可以继续告诉我你老师的报告格式要求。
