#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "utils_socket.h"
#include "utils_time.h"

/* ===== Platform Abstraction =====
 *
 * 这一段是整个文件里唯一处理平台差异的地方, 其余代码全部用平台无关的写法。
 */

#ifdef _WIN32
#  include <winsock2.h>
#  include <ws2tcpip.h>
typedef SOCKET              sock_t;
#  define SOCK_INVALID       INVALID_SOCKET
#  define SOCK_ERR           WSAGetLastError()
#  define SOCK_EWOULDBLOCK   WSAEWOULDBLOCK
#  define SOCK_ECONNREFUSED  WSAECONNREFUSED
#  define SOCK_EINPROGRESS   WSAEWOULDBLOCK
#  define sock_close(fd)     closesocket(fd)
#else
#  include <arpa/inet.h>
#  include <errno.h>
#  include <fcntl.h>
#  include <netdb.h>
#  include <netinet/in.h>
#  include <netinet/tcp.h>
#  include <sys/ioctl.h>   /* ioctl / FIONREAD, 见 _pending_bytes() */
#  include <sys/select.h>
#  include <sys/socket.h>
#  include <unistd.h>
typedef int                 sock_t;
#  define SOCK_INVALID       (-1)
#  define SOCK_ERR           errno
#  define SOCK_EWOULDBLOCK   EAGAIN
#  define SOCK_ECONNREFUSED  ECONNREFUSED
#  define SOCK_EINPROGRESS   EINPROGRESS
#  define sock_close(fd)     close(fd)
#endif


/* ===== Structures =====
 *
 * 客户端和服务器共用一个结构体。服务器持有的连接由服务器负责销毁。
 */

struct UtilSocketImpl {
    sock_t          fd;
    UtilSocketState state;
    UtilSocketError  last_error;
    UtilSocketCallbacks callbacks;

    char        peer_addr[64];
    uint16_t    peer_port;
    char        local_addr[64];
    uint16_t    local_port;
};

struct UtilSocketServerImpl {
    sock_t                      fd;
    bool                        listening;
    UtilSocketServerCallbacks  callbacks;
    UtilSocketCallbacks        client_callbacks;

    struct UtilSocketImpl**    clients; /* 动态数组 */
    int                         client_count;
    int                         client_cap;
};


/* ===== Forward Declarations ===== */

static void _server_remove_client(UtilSocketServer server, UtilSocket sock);
static void _server_free_clients(UtilSocketServer server);


/* ===== Internal Helpers ===== */

/**
 * @brief   首次使用时初始化网络栈 (Windows 需要 WSAStartup)
 * @return  true 表示可用
 * @note    Windows 下不调用 WSAStartup 的话, 后续所有 socket 调用都会失败。
 *          Linux/macOS 下是空操作。
 */
static bool _ensure_init(void)
{
    static bool initialized = false;

    if (initialized)
        return true;

#ifdef _WIN32
    WSADATA wsa_data;

    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0)
        return false;
#endif

    initialized = true;

    return true;
}

/**
 * @brief   设置 socket 为非阻塞模式
 */
static bool _set_nonblocking(sock_t fd)
{
#ifdef _WIN32
    u_long mode = 1;
    return ioctlsocket(fd, FIONBIO, &mode) == 0;
#else
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags == -1)
        return false;

    return fcntl(fd, F_SETFL, flags | O_NONBLOCK) != -1;
#endif
}

/**
 * @brief   把平台 errno 映射到本库的通用错误码
 */
static UtilSocketError _map_error(int platform_err)
{
    if (platform_err == SOCK_ECONNREFUSED)
        return UTIL_SOCKET_ERR_REFUSED;

    if (platform_err == SOCK_EWOULDBLOCK)
        return UTIL_SOCKET_ERR_WOULDBLOCK;

    return UTIL_SOCKET_ERR_NETWORK;
}

/**
 * @brief   把格式化后的地址写入缓存并触发回调
 */
static void _fill_addr(char* buf, int size, const struct sockaddr* sa, uint16_t* port_out)
{
    if (size <= 0)
        return;

    buf[0] = '\0';

    if (sa == NULL) {
        if (port_out)
            *port_out = 0;
        return;
    }

    uint16_t port = 0;

    if (sa->sa_family == AF_INET) {
        const struct sockaddr_in* v4 = (const struct sockaddr_in*)sa;
        inet_ntop(AF_INET, &v4->sin_addr, buf, size);
        port = ntohs(v4->sin_port);
    }
#ifdef AF_INET6
    else if (sa->sa_family == AF_INET6) {
        const struct sockaddr_in6* v6 = (const struct sockaddr_in6*)sa;
        inet_ntop(AF_INET6, &v6->sin6_addr, buf, size);
        port = ntohs(v6->sin6_port);
    }
#endif

    if (port_out)
        *port_out = port;
}

/**
 * @brief   读取 socket 的本地地址
 */
static void _refresh_local_addr(UtilSocket sock)
{
    struct sockaddr_storage ss;
    socklen_t               len = sizeof(ss);

    memset(&ss, 0, sizeof(ss));

    if (getsockname(sock->fd, (struct sockaddr*)&ss, &len) != 0)
        return;

    _fill_addr(sock->local_addr, sizeof(sock->local_addr), (struct sockaddr*)&ss, &sock->local_port);
}

/**
 * @brief   select 封装, 等待单个 fd 就绪
 * @param   for_write true 等待可写, false 等待可读
 * @return  1 就绪, 0 超时, -1 出错
 */
static int _wait_ready(sock_t fd, bool for_write, int timeout_ms)
{
    fd_set         fds;
    struct timeval tv;
    int            result;

    FD_ZERO(&fds);
    FD_SET(fd, &fds);

    tv.tv_sec  = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;

#ifdef _WIN32
    result = select(0, for_write ? NULL : &fds, for_write ? &fds : NULL, NULL, &tv);
#else
    result = select((int)fd + 1, for_write ? NULL : &fds, for_write ? &fds : NULL, NULL, &tv);
#endif

    if (result > 0)
        return 1;

    return (result == 0) ? 0 : -1;
}

/**
 * @brief   等待一组 fd 就绪, 就绪的槽位置为 SOCK_INVALID
 * @param   fds      fd 数组 (SOCK_INVALID 表示该槽位跳过)
 * @param   count    数组长度
 * @param   timeout_ms 超时毫秒数
 * @return  1 有就绪, 0 超时, -1 出错
 * @note    返回后 fd[i] 变成 SOCK_INVALID 就表示第 i 个 fd 已就绪。
 */
static int _select_readable(sock_t* fds, int count, int timeout_ms)
{
    fd_set         rset;
    struct timeval tv;
    sock_t         nfds = 0; /* 与 fds[] 同类型: SOCKET 在 Win64 上是 64 位无符号, 用 int 存会截断 */
    int            result;

    FD_ZERO(&rset);

    for (int i = 0; i < count; i++) {
        if (fds[i] == SOCK_INVALID)
            continue;

        FD_SET(fds[i], &rset);
        if (fds[i] > nfds)
            nfds = fds[i];
    }

    tv.tv_sec  = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;

#ifdef _WIN32
    result = select(0, &rset, NULL, NULL, &tv);
#else
    result = select((int)nfds + 1, &rset, NULL, NULL, &tv);
#endif

    if (result <= 0)
        return (result == 0) ? 0 : -1;

    for (int i = 0; i < count; i++) {
        if (fds[i] != SOCK_INVALID && FD_ISSET(fds[i], &rset))
            fds[i] = SOCK_INVALID; /* 标记为已就绪 */
    }

    return 1;
}

/**
 * @brief   查询接收缓冲区里已到达的字节数
 * @return  字节数, 出错返回 -1
 */
static int _pending_bytes(sock_t fd)
{
#ifdef _WIN32
    u_long count = 0;

    if (ioctlsocket(fd, FIONREAD, &count) != 0)
        return -1;

    return (int)count;
#else
    int count = 0;

    if (ioctl(fd, FIONREAD, &count) != 0)
        return -1;

    return count;
#endif
}

/**
 * @brief   触发错误回调
 */
static void _emit_error(UtilSocket sock, UtilSocketError err)
{
    sock->last_error = err;
    sock->state      = UTIL_SOCKET_STATE_CLOSED;

    if (sock->callbacks.on_error) {
        sock->callbacks.on_error(sock, err, sock->callbacks.context);
    }
}

/**
 * @brief   检查 connect() 是否已完成, 是则触发 on_connected
 * @return  true 表示连接成功
 */
static bool _check_connected(UtilSocket sock)
{
    int         err  = 0;
    socklen_t   len  = sizeof(err);
    UtilSocketError result;

    if (getsockopt(sock->fd, SOL_SOCKET, SO_ERROR, (char*)&err, &len) != 0) {
        _emit_error(sock, _map_error(SOCK_ERR));
        return false;
    }

    if (err != 0) {
        result = _map_error(err);
        _emit_error(sock, result);
        return false;
    }

    sock->state = UTIL_SOCKET_STATE_CONNECTED;
    _refresh_local_addr(sock);

    if (sock->callbacks.on_connected) {
        sock->callbacks.on_connected(sock, sock->callbacks.context);
    }

    return true;
}


/* ------------------------------------------------------------------ */
/* ----------------------------- 客户端 ----------------------------- */
/* ------------------------------------------------------------------ */

UtilSocket socket_new(void)
{
    UtilSocket sock;

    if (!_ensure_init())
        return NULL;

    sock = (UtilSocket)calloc(1, sizeof(struct UtilSocketImpl));
    if (sock == NULL)
        return NULL;

    sock->fd    = SOCK_INVALID;
    sock->state = UTIL_SOCKET_STATE_IDLE;

    return sock;
}

UtilSocketError socket_set_callbacks(UtilSocket sock, const UtilSocketCallbacks* callbacks)
{
    if (sock == NULL || callbacks == NULL)
        return UTIL_SOCKET_ERR_PARAM;

    sock->callbacks = *callbacks;

    return UTIL_SOCKET_OK;
}

UtilSocketError socket_connect(UtilSocket sock, const char* host, uint16_t port)
{
    struct addrinfo  hints;
    struct addrinfo* result = NULL;
    char             service[8];
    int              status;

    if (sock == NULL || host == NULL || port == 0)
        return UTIL_SOCKET_ERR_PARAM;

    if (sock->state == UTIL_SOCKET_STATE_CONNECTING || sock->state == UTIL_SOCKET_STATE_CONNECTED)
        return UTIL_SOCKET_ERR_PARAM;

    sock->fd = SOCK_INVALID;

    /* 解析域名。getaddrinfo 是阻塞调用, 这里不做异步处理。 */
    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    snprintf(service, sizeof(service), "%u", (unsigned)port);

    status = getaddrinfo(host, service, &hints, &result);
    if (status != 0 || result == NULL) {
        _emit_error(sock, UTIL_SOCKET_ERR_HOST);
        return UTIL_SOCKET_ERR_HOST;
    }

    /* 逐个尝试候选地址, 直到有一个 socket 创建成功 */
    for (struct addrinfo* ai = result; ai != NULL; ai = ai->ai_next) {
        sock->fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (sock->fd == SOCK_INVALID)
            continue;

        if (!_set_nonblocking(sock->fd)) {
            sock_close(sock->fd);
            sock->fd = SOCK_INVALID;
            continue;
        }

        /* 记录对端地址 */
        _fill_addr(sock->peer_addr, sizeof(sock->peer_addr), ai->ai_addr, &sock->peer_port);

        if (connect(sock->fd, ai->ai_addr, (socklen_t)ai->ai_addrlen) == 0) {
            sock->state = UTIL_SOCKET_STATE_CONNECTED;
            _refresh_local_addr(sock);
            freeaddrinfo(result);
            return UTIL_SOCKET_OK;
        }

        if (SOCK_ERR == SOCK_EINPROGRESS || SOCK_ERR == SOCK_EWOULDBLOCK) {
            sock->state = UTIL_SOCKET_STATE_CONNECTING;
            freeaddrinfo(result);
            return UTIL_SOCKET_OK;
        }

        /* 这个地址连不上, 试下一个 */
        sock_close(sock->fd);
        sock->fd = SOCK_INVALID;
    }

    freeaddrinfo(result);

    const UtilSocketError err = _map_error(SOCK_ERR);
    _emit_error(sock, err);

    return err;
}

int socket_read(UtilSocket sock, void* buf, int size)
{
    int count;

    if (sock == NULL || buf == NULL || size <= 0)
        return UTIL_SOCKET_ERR_PARAM;

    if (sock->state != UTIL_SOCKET_STATE_CONNECTED)
        return UTIL_SOCKET_ERR_CLOSED;

    count = (int)recv(sock->fd, buf, (size_t)size, 0);

    if (count > 0)
        return count;

    if (count == 0) {
        /* 对端正常关闭 */
        return UTIL_SOCKET_ERR_CLOSED;
    }

    if (SOCK_ERR == SOCK_EWOULDBLOCK)
        return UTIL_SOCKET_ERR_WOULDBLOCK;

    return UTIL_SOCKET_ERR_NETWORK;
}

int socket_read_line(UtilSocket sock, char* buf, int size)
{
    int count = 0;

    if (sock == NULL || buf == NULL || size <= 1)
        return UTIL_SOCKET_ERR_PARAM;

    /* 逐字节读到 \n 为止。socket_read_line 属于低频便捷接口,
     * 追求效率的场景应该用 socket_read() + 自己做缓冲。 */
    while (count < size - 1) {
        int n = socket_read(sock, buf + count, 1);

        if (n < 0) {
            if (n == UTIL_SOCKET_ERR_WOULDBLOCK && count > 0) {
                /* 已经读到一部分, 但整行还没到。保守处理: 丢弃本次结果 */
                return UTIL_SOCKET_ERR_WOULDBLOCK;
            }
            return n;
        }

        if (buf[count] == '\n') {
            buf[count] = '\0';
            return count;
        }

        count++;
    }

    buf[count] = '\0';

    return count;
}

int socket_write(UtilSocket sock, const void* data, int size)
{
    int count;

    if (sock == NULL || data == NULL || size <= 0)
        return UTIL_SOCKET_ERR_PARAM;

    if (sock->state != UTIL_SOCKET_STATE_CONNECTED)
        return UTIL_SOCKET_ERR_CLOSED;

#ifdef MSG_NOSIGNAL
    /* 避免对端异常关闭时触发 SIGPIPE */
    count = (int)send(sock->fd, data, (size_t)size, MSG_NOSIGNAL);
#else
    count = (int)send(sock->fd, data, (size_t)size, 0);
#endif

    if (count > 0)
        return count;

    if (SOCK_ERR == SOCK_EWOULDBLOCK)
        return 0; /* 发送缓冲区满, 调用方需要重试 */

    return UTIL_SOCKET_ERR_NETWORK;
}

int socket_write_string(UtilSocket sock, const char* str)
{
    if (str == NULL)
        return UTIL_SOCKET_ERR_PARAM;

    return socket_write(sock, str, (int)strlen(str));
}

bool socket_wait_connected(UtilSocket sock, int timeout_ms)
{
    uint64_t start;

    if (sock == NULL)
        return false;

    if (sock->state == UTIL_SOCKET_STATE_CONNECTED)
        return true;

    if (sock->state != UTIL_SOCKET_STATE_CONNECTING)
        return false;

    start = time_ms();

    while (1) {
        int remaining = timeout_ms;
        int ready;

        if (timeout_ms > 0) {
            uint64_t elapsed = time_ms() - start;

            if (elapsed >= (uint64_t)timeout_ms)
                return false;

            remaining = timeout_ms - (int)elapsed;
        }

        /* 连接完成时 fd 变为可写 */
        ready = _wait_ready(sock->fd, true, remaining);
        if (ready < 0) {
            _emit_error(sock, UTIL_SOCKET_ERR_NETWORK);
            return false;
        }

        if (ready > 0)
            return _check_connected(sock);
    }
}

bool socket_wait_readable(UtilSocket sock, int timeout_ms)
{
    if (sock == NULL || sock->state != UTIL_SOCKET_STATE_CONNECTED)
        return false;

    return _wait_ready(sock->fd, false, timeout_ms) > 0;
}

UtilSocketError socket_process_events(UtilSocket sock, int timeout_ms)
{
    int ready;

    if (sock == NULL)
        return UTIL_SOCKET_ERR_PARAM;

    /* 连接中: 等待可写 (连接完成), 然后检查结果 */
    if (sock->state == UTIL_SOCKET_STATE_CONNECTING) {
        ready = _wait_ready(sock->fd, true, timeout_ms);
        if (ready < 0) {
            _emit_error(sock, UTIL_SOCKET_ERR_NETWORK);
        }
        else if (ready > 0) {
            _check_connected(sock);
        }

        return UTIL_SOCKET_OK;
    }

    if (sock->state != UTIL_SOCKET_STATE_CONNECTED)
        return UTIL_SOCKET_OK;

    ready = _wait_ready(sock->fd, false, timeout_ms);
    if (ready < 0) {
        _emit_error(sock, UTIL_SOCKET_ERR_NETWORK);
        return UTIL_SOCKET_OK;
    }

    if (ready == 0)
        return UTIL_SOCKET_OK;

    /* select 报告可读, 但缓冲区内一字节都没有, 说明对端已正常关闭 */
    if (_pending_bytes(sock->fd) <= 0) {
        sock->state = UTIL_SOCKET_STATE_CLOSED;

        if (sock->callbacks.on_disconnected) {
            sock->callbacks.on_disconnected(sock, sock->callbacks.context);
        }

        return UTIL_SOCKET_OK;
    }

    if (sock->callbacks.on_readable) {
        sock->callbacks.on_readable(sock, sock->callbacks.context);
    }

    return UTIL_SOCKET_OK;
}

void socket_close(UtilSocket sock)
{
    if (sock == NULL)
        return;

    if (sock->fd != SOCK_INVALID) {
        sock_close(sock->fd);
        sock->fd = SOCK_INVALID;
    }

    if (sock->state == UTIL_SOCKET_STATE_CLOSED)
        return; /* 已经关闭过, 不重复触发回调 */

    sock->state = UTIL_SOCKET_STATE_CLOSED;

    if (sock->callbacks.on_disconnected) {
        sock->callbacks.on_disconnected(sock, sock->callbacks.context);
    }
}

void socket_del(UtilSocket sock)
{
    if (sock == NULL)
        return;

    if (sock->fd != SOCK_INVALID) {
        sock_close(sock->fd);
        sock->fd = SOCK_INVALID;
    }

    free(sock);
}

UtilSocketState socket_state(UtilSocket sock)
{
    return (sock == NULL) ? UTIL_SOCKET_STATE_CLOSED : sock->state;
}

UtilSocketError socket_last_error(UtilSocket sock)
{
    return (sock == NULL) ? UTIL_SOCKET_ERR_PARAM : sock->last_error;
}

bool socket_is_connected(UtilSocket sock)
{
    return (sock != NULL) && (sock->state == UTIL_SOCKET_STATE_CONNECTED);
}

UtilSocketError socket_peer_address(UtilSocket sock, char* buf, int size, uint16_t* port)
{
    if (sock == NULL || buf == NULL || size <= 0)
        return UTIL_SOCKET_ERR_PARAM;

    strncpy(buf, sock->peer_addr, size - 1);
    buf[size - 1] = '\0';

    if (port)
        *port = sock->peer_port;

    return (sock->peer_addr[0] == '\0') ? UTIL_SOCKET_ERR_PARAM : UTIL_SOCKET_OK;
}

UtilSocketError socket_local_address(UtilSocket sock, char* buf, int size, uint16_t* port)
{
    if (sock == NULL || buf == NULL || size <= 0)
        return UTIL_SOCKET_ERR_PARAM;

    if (sock->state == UTIL_SOCKET_STATE_CONNECTED)
        _refresh_local_addr(sock);

    strncpy(buf, sock->local_addr, size - 1);
    buf[size - 1] = '\0';

    if (port)
        *port = sock->local_port;

    return (sock->local_addr[0] == '\0') ? UTIL_SOCKET_ERR_PARAM : UTIL_SOCKET_OK;
}

const char* socket_strerror(UtilSocketError err)
{
    switch (err) {
        case UTIL_SOCKET_OK:             return "success";
        case UTIL_SOCKET_ERR_PARAM:      return "invalid parameter";
        case UTIL_SOCKET_ERR_NETWORK:    return "network error";
        case UTIL_SOCKET_ERR_TIMEOUT:    return "timeout";
        case UTIL_SOCKET_ERR_REFUSED:    return "connection refused";
        case UTIL_SOCKET_ERR_HOST:       return "host not found";
        case UTIL_SOCKET_ERR_CLOSED:     return "connection closed";
        case UTIL_SOCKET_ERR_WOULDBLOCK: return "would block";
        case UTIL_SOCKET_ERR_RESOURCE:   return "resource exhausted";
        default:                          return "unknown error";
    }
}


/* ------------------------------------------------------------------ */
/* ------------------------------ 服务器 ----------------------------- */
/* ------------------------------------------------------------------ */

/**
 * @brief   把客户端加入服务器的连接列表
 */
static bool _server_add_client(UtilSocketServer server, UtilSocket sock)
{
    if (server->client_count >= server->client_cap) {
        int new_cap = (server->client_cap == 0) ? 8 : server->client_cap * 2;
        void** new_clients = (void**)realloc(server->clients, sizeof(void*) * new_cap);

        if (new_clients == NULL)
            return false;

        server->clients     = (struct UtilSocketImpl**)new_clients;
        server->client_cap = new_cap;
    }

    server->clients[server->client_count++] = sock;

    return true;
}

/**
 * @brief   从连接列表移除并销毁
 */
static void _server_remove_client(UtilSocketServer server, UtilSocket sock)
{
    for (int i = 0; i < server->client_count; i++) {
        if (server->clients[i] != sock)
            continue;

        /* 用末尾元素填补空位 */
        server->clients[i] = server->clients[server->client_count - 1];
        server->client_count--;

        socket_del(sock);
        return;
    }
}

static void _server_free_clients(UtilSocketServer server)
{
    for (int i = 0; i < server->client_count; i++) {
        socket_del(server->clients[i]);
    }

    free(server->clients);

    server->clients     = NULL;
    server->client_count = 0;
    server->client_cap  = 0;
}

UtilSocketServer socket_server_new(const char* ip, uint16_t port)
{
    UtilSocketServer server;
    struct addrinfo   hints;
    struct addrinfo*  result = NULL;
    struct addrinfo*  bound  = NULL;
    char              service[8];
    int               status;
    bool              reuse   = true;

    if (!_ensure_init())
        return NULL;

    server = (UtilSocketServer)calloc(1, sizeof(struct UtilSocketServerImpl));
    if (server == NULL)
        return NULL;

    server->fd        = SOCK_INVALID;
    server->listening = false;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags    = AI_PASSIVE;

    snprintf(service, sizeof(service), "%u", (unsigned)port);

    status = getaddrinfo((ip == NULL) ? NULL : ip, service, &hints, &result);
    if (status != 0 || result == NULL) {
        free(server);
        return NULL;
    }

    for (struct addrinfo* ai = result; ai != NULL; ai = ai->ai_next) {
        server->fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (server->fd == SOCK_INVALID)
            continue;

        /* 服务器重用地址是标准做法, 否则重启时端口可能被占用 */
        (void)setsockopt(server->fd, SOL_SOCKET, SO_REUSEADDR, (const char*)&reuse, sizeof(reuse));

        /* listen fd 必须非阻塞, 否则 accept() 会一直阻塞,
         * 导致 _server_accept_new() 收完一个连接后再也返回不了 */
        if (!_set_nonblocking(server->fd)) {
            sock_close(server->fd);
            server->fd = SOCK_INVALID;
            continue;
        }

        if (bind(server->fd, ai->ai_addr, (socklen_t)ai->ai_addrlen) == 0) {
            bound = ai;
            break;
        }

        sock_close(server->fd);
        server->fd = SOCK_INVALID;
    }

    freeaddrinfo(result);

    if (bound == NULL) {
        free(server);
        return NULL;
    }

    return server;
}

UtilSocketServer socket_server_start(const char* ip, uint16_t port, int backlog)
{
    UtilSocketServer server = socket_server_new(ip, port);

    if (server == NULL)
        return NULL;

    if (socket_server_listen(server, backlog) != UTIL_SOCKET_OK) {
        socket_server_del(server);
        return NULL;
    }

    return server;
}

UtilSocketError socket_server_set_callbacks(UtilSocketServer server, const UtilSocketServerCallbacks* callbacks)
{
    if (server == NULL || callbacks == NULL)
        return UTIL_SOCKET_ERR_PARAM;

    server->callbacks = *callbacks;

    return UTIL_SOCKET_OK;
}

UtilSocketError socket_server_set_client_callbacks(UtilSocketServer server, const UtilSocketCallbacks* client_callbacks)
{
    if (server == NULL)
        return UTIL_SOCKET_ERR_PARAM;

    if (client_callbacks == NULL) {
        memset(&server->client_callbacks, 0, sizeof(server->client_callbacks));
    }
    else {
        server->client_callbacks = *client_callbacks;
    }

    return UTIL_SOCKET_OK;
}

UtilSocketError socket_server_listen(UtilSocketServer server, int backlog)
{
    if (server == NULL || server->fd == SOCK_INVALID)
        return UTIL_SOCKET_ERR_PARAM;

    if (listen(server->fd, (backlog > 0) ? backlog : 16) != 0)
        return UTIL_SOCKET_ERR_NETWORK;

    server->listening = true;

    return UTIL_SOCKET_OK;
}

/**
 * @brief   接受所有待处理的新连接
 */
static void _server_accept_new(UtilSocketServer server)
{
    while (1) {
        struct sockaddr_storage peer;
        socklen_t               peer_len = sizeof(peer);
        UtilSocket             client;
        sock_t                  fd;

        fd = accept(server->fd, (struct sockaddr*)&peer, &peer_len);

        if (fd == SOCK_INVALID)
            return; /* 没有待处理连接了, 或出错 */

        if (!_set_nonblocking(fd)) {
            sock_close(fd);
            continue;
        }

        client = socket_new();
        if (client == NULL) {
            sock_close(fd);
            continue;
        }

        client->fd          = fd;
        client->state       = UTIL_SOCKET_STATE_CONNECTED; /* 服务器接受的连接已连接 */
        client->callbacks   = server->client_callbacks;
        client->last_error  = UTIL_SOCKET_OK;

        _fill_addr(client->peer_addr, sizeof(client->peer_addr), (struct sockaddr*)&peer, &client->peer_port);
        _refresh_local_addr(client);

        if (!_server_add_client(server, client)) {
            socket_del(client);
            return;
        }

        if (server->callbacks.on_new_connection) {
            server->callbacks.on_new_connection(server, client, server->callbacks.context);
        }
    }
}

/**
 * @brief   处理单个客户端的可读事件
 */
static void _server_handle_client(UtilSocketServer server, UtilSocket client)
{
    int pending = _pending_bytes(client->fd);

    /* select 报告可读但没有数据, 说明对端已关闭 */
    if (pending <= 0) {
        client->state = UTIL_SOCKET_STATE_CLOSED;

        if (client->callbacks.on_disconnected) {
            client->callbacks.on_disconnected(client, client->callbacks.context);
        }

        _server_remove_client(server, client);
        return;
    }

    if (client->callbacks.on_readable) {
        client->callbacks.on_readable(client, client->callbacks.context);
    }
}

UtilSocketError socket_server_process_events(UtilSocketServer server, int timeout_ms)
{
    sock_t* fds;
    int     listen_index = 0;
    int     fd_count;
    int     ready;

    if (server == NULL || server->fd == SOCK_INVALID)
        return UTIL_SOCKET_ERR_PARAM;

    if (!server->listening)
        return UTIL_SOCKET_OK;

    /* 构造 select 的 fd 列表: [listen fd, client fd...] */
    fd_count = server->client_count + 1;
    fds      = (sock_t*)malloc(sizeof(sock_t) * fd_count);
    if (fds == NULL)
        return UTIL_SOCKET_ERR_RESOURCE;

    fds[listen_index] = server->fd;

    for (int i = 0; i < server->client_count; i++) {
        fds[i + 1] = server->clients[i]->fd;
    }

    ready = _select_readable(fds, fd_count, timeout_ms);

    if (ready <= 0) {
        free(fds);
        return UTIL_SOCKET_OK; /* 超时或出错 */
    }

    /* 先接受新连接, 这样新连接在本轮事件循环就能收发数据 */
    if (fds[listen_index] == SOCK_INVALID) {
        _server_accept_new(server);
    }

    /* 再处理已有连接的可读事件。
     * 倒序遍历: _server_handle_client 可能会从列表里删除元素。
     * 新接受的连接不在 fds 里, 下一轮循环再处理。 */
    for (int i = fd_count - 1; i > listen_index; i--) {
        if (fds[i] == SOCK_INVALID) {
            /* i 对应 clients[i - 1]。由于倒序遍历且删除用末尾元素填补,
             * 下标 i-1 在处理时仍然指向原来的连接。 */
            _server_handle_client(server, server->clients[i - 1]);
        }
    }

    free(fds);

    return UTIL_SOCKET_OK;
}

UtilSocketError socket_server_disconnect(UtilSocketServer server, UtilSocket sock)
{
    if (server == NULL || sock == NULL)
        return UTIL_SOCKET_ERR_PARAM;

    socket_close(sock);
    _server_remove_client(server, sock);

    return UTIL_SOCKET_OK;
}

void socket_server_close(UtilSocketServer server)
{
    if (server == NULL)
        return;

    if (server->fd != SOCK_INVALID) {
        sock_close(server->fd);
        server->fd = SOCK_INVALID;
    }

    _server_free_clients(server);

    if (!server->listening)
        return;

    server->listening = false;

    if (server->callbacks.on_closed) {
        server->callbacks.on_closed(server, server->callbacks.context);
    }
}

void socket_server_del(UtilSocketServer server)
{
    if (server == NULL)
        return;

    socket_server_close(server);
    free(server);
}

int socket_server_client_count(UtilSocketServer server)
{
    return (server == NULL) ? 0 : server->client_count;
}

bool socket_server_listening(UtilSocketServer server)
{
    return (server != NULL) && server->listening;
}

UtilSocketError socket_server_address(UtilSocketServer server, char* buf, int size, uint16_t* port)
{
    struct sockaddr_storage ss;
    socklen_t               len = sizeof(ss);
    char                    addr[64];
    uint16_t                srv_port = 0;

    if (server == NULL || buf == NULL || size <= 0)
        return UTIL_SOCKET_ERR_PARAM;

    memset(&ss, 0, sizeof(ss));

    if (server->fd == SOCK_INVALID || getsockname(server->fd, (struct sockaddr*)&ss, &len) != 0)
        return UTIL_SOCKET_ERR_PARAM;

    _fill_addr(addr, sizeof(addr), (struct sockaddr*)&ss, &srv_port);

    strncpy(buf, addr, size - 1);
    buf[size - 1] = '\0';

    if (port)
        *port = srv_port;

    return UTIL_SOCKET_OK;
}