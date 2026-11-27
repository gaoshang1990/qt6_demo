# 极简 TCP Socket

单线程 + select 事件循环的 TCP 库。跨平台 (Windows / Linux)，C 接口。

## 设计取舍

早期版本仿照 Qt 做了抽象基类 + 虚函数表 + 7 个信号 + 事件循环，约 4000 行。实际使用下来问题很明显：

- 只有一个 TCP 实现，虚函数表和多态继承没有意义
- `UtilsTcpSocket` 和 `UtilsAbstractSocket` 之间要来回转换 (`to_abstract` / `from_abstract`)
- 两套回调结构 (`UtilsTcpClient_cbs` / `UtilsTcpAccepted_cbs`) 填完还要转成同一个结构
- 大量函数是空壳：`tcp_socket_flush()` 直接 `return true`，`wait_for_bytes_written()` 也一样
- 8 个状态枚举实际只用到 3 个
- 主机名解析单独包了 757 行，但 `getaddrinfo()` 本来就够用

现在砍到 2 个文件：

| 文件 | 行数 | 内容 |
| --- | --- | --- |
| `utils_socket.h` | ~330 | 全部公开 API |
| `utils_socket.c` | ~1000 | 实现 + 平台差异 |

## 核心概念

**只有一种对象。** 没有基类和派生类，没有类型转换。

```c
typedef struct UtilSocketImpl*        UtilSocket;
typedef struct UtilSocketServerImpl*  UtilSocketServer;
```

**只有 4 个回调。** 不需要的事件置 NULL：

| 回调 | 何时触发 |
| --- | --- |
| `on_connected` | 连接建立 (客户端) |
| `on_readable` | 有数据可读，需在回调内调 `socket_read()` |
| `on_disconnected` | 对端关闭或主动断开 |
| `on_error` | 出错，`err` 说明原因 |

服务器多两个：`on_new_connection`（新连接）、`on_closed`（服务器关闭）。

**服务器自动管所有连接。** `socket_server_process_events()` 一次调用处理新连接、读数据、断开三件事，不需要自己维护连接数组。用 `socket_server_set_client_callbacks()` 预设回调后，`on_new_connection` 里连 `socket_set_callbacks()` 都不用调。

## 快速上手

### 客户端

```c
#include "utils_socket.h"

static void on_readable(UtilSocket sock, void* ctx)
{
    char buf[1024];
    int  n = socket_read(sock, buf, sizeof(buf) - 1);
    if (n > 0) {
        buf[n] = '\0';
        printf("收到: %s\n", buf);
    }
}

int main(void)
{
    UtilSocket sock = socket_new();

    UtilSocketCallbacks cbs = {0};
    cbs.on_readable = on_readable;
    socket_set_callbacks(sock, &cbs);

    socket_connect(sock, "127.0.0.1", 8080);
    socket_wait_connected(sock, 3000);   /* 不想等就跳过, 由 on_connected 通知 */

    while (running) {
        socket_process_events(sock, 100);
    }

    socket_close(sock);
    socket_del(sock);
    return 0;
}
```

### 服务器

```c
#include "utils_socket.h"

static void on_new_connection(UtilSocketServer server, UtilSocket sock, void* ctx)
{
    printf("新连接\n");
    /* sock 不用保存, 服务器管着, 退出时自动销毁 */
}

static void on_readable(UtilSocket sock, void* ctx)
{
    char buf[1024];
    int  n = socket_read(sock, buf, sizeof(buf) - 1);
    /* ... */
}

int main(void)
{
    UtilSocketServer server = socket_server_start("0.0.0.0", 8080, 16);
    if (server == NULL)
        return -1;

    UtilSocketServerCallbacks scbs = {0};
    scbs.on_new_connection = on_new_connection;
    socket_server_set_callbacks(server, &scbs);

    /* 为所有新连接预设回调 */
    UtilSocketCallbacks ccbs = {0};
    ccbs.on_readable     = on_readable;
    ccbs.on_disconnected = on_disconnected;
    socket_server_set_client_callbacks(server, &ccbs);

    while (running) {
        socket_server_process_events(server, 100);
    }

    socket_server_del(server);   /* 自动断开所有客户端 */
    return 0;
}
```

端口传 `0` 让系统分配，测试时用 `socket_server_address()` 取回实际端口：

```c
char     addr[32];
uint16_t port;
socket_server_address(server, addr, sizeof(addr), &port);
```

## API 速查

### 客户端

| 函数 | 说明 |
| --- | --- |
| `socket_new()` / `socket_del()` | 创建 / 销毁 |
| `socket_set_callbacks()` | 设置回调，必须在 connect 前 |
| `socket_connect()` | 发起非阻塞连接，内部用 getaddrinfo |
| `socket_wait_connected(sock, ms)` | 等待连接建立 |
| `socket_wait_readable(sock, ms)` | 等待数据可读 |
| `socket_process_events(sock, ms)` | 驱动事件，主循环反复调 |
| `socket_read(sock, buf, size)` | 读，返回字节数 |
| `socket_read_line(sock, buf, size)` | 读一行（低频便捷接口） |
| `socket_write(sock, data, size)` | 写，可能发不完 |
| `socket_write_string(sock, str)` | 写字符串 |
| `socket_close(sock)` | 主动关闭 |
| `socket_state()` / `socket_is_connected()` | 查状态 |
| `socket_peer_address()` / `socket_local_address()` | 查地址 |
| `socket_strerror(err)` | 错误码转字符串 |

### 服务器

| 函数 | 说明 |
| --- | --- |
| `socket_server_new()` / `socket_server_del()` | 创建 / 销毁 |
| `socket_server_start(ip, port, backlog)` | 创建并监听 |
| `socket_server_set_callbacks()` | 设置服务器回调 |
| `socket_server_set_client_callbacks()` | 为所有新连接预设回调 |
| `socket_server_listen(server, backlog)` | 开始监听 |
| `socket_server_process_events(server, ms)` | 驱动事件 |
| `socket_server_disconnect(server, sock)` | 主动踢掉某个客户端 |
| `socket_server_close()` | 关闭服务器 |
| `socket_server_client_count()` | 当前连接数 |
| `socket_server_address()` | 查监听地址 |

## 返回值约定

**读**返回字节数，非阻塞语义：

| 返回值 | 含义 |
| --- | --- |
| `> 0` | 读到的字节数 |
| `UTIL_SOCKET_ERR_WOULDBLOCK` (-7) | 暂时没数据 |
| `UTIL_SOCKET_ERR_CLOSED` (-6) | 对端已关闭 |
| 其它负值 | 见 `socket_strerror()` |

**写**返回实际发送字节数，**可能小于请求数** —— TCP 不保证一次发完，发送缓冲区满时返回 0 而非错误：

```c
int sent = socket_write(sock, data, len);
while (sent < len) {
    int n = socket_write(sock, (char*)data + sent, len - sent);
    if (n <= 0)
        break;  /* 等可写或处理错误 */
    sent += n;
}
```

## 平台差异

所有 `#ifdef _WIN32` 都集中在 `utils_socket.c` 顶部一小块里：

```c
#ifdef _WIN32
typedef SOCKET sock_t;
#  define SOCK_INVALID INVALID_SOCKET
#else
typedef int    sock_t;
#  define SOCK_INVALID (-1)
#endif
```

上层代码全部是平台无关的写法。Windows 下首次调用会自动 `WSAStartup`，无需手动初始化，也不需要 `WSACleanup`（进程退出时系统回收）。

## 线程安全

**不是线程安全的。** 所有对象必须在单线程内使用，不要跨线程共享句柄。多线程场景请为每个线程创建独立实例，或在外部加锁。

## 已知限制

- **IPv4 / IPv6 都支持**，但服务器绑定时 `getaddrinfo` 返回多个候选地址，只绑第一个成功的
- **没有 UDP**。需要的话直接用裸 socket，本库不打算扩
- **`socket_read_line()` 逐字节读**，慢。它是便捷接口，高频场景请用 `socket_read()` + 自己的缓冲
- **DNS 解析是阻塞的**。`socket_connect()` 里的 `getaddrinfo` 会等 DNS 返回，需要真正的非阻塞解析得引线程或 c-ares
- **不处理分包/粘包**。TCP 是字节流，长度前缀或分隔符协议要自己实现

## 测试

```powershell
cmake --preset win32 -DCMAKE_PREFIX_PATH=D:/dev/lib/vcpkg/installed/x64-windows-static
cmake --build build/win32 --config Debug
ctest --test-dir build/win32 -C Debug --output-on-failure
```

27 个用例，覆盖参数校验、生命周期、错误码、连接/断开、数据收发、多客户端并发。测试全部用端口 `0` 让系统分配，可并行运行不冲突。