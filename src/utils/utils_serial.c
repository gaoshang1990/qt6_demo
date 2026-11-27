#ifndef _WIN32
/* _cpu_ms() 用的 clock_gettime / CLOCK_MONOTONIC / struct timespec 是 POSIX 接口,
 * 不是 ISO C99, 用严格的 -std=c99 编译时 glibc 会把它们藏起来。两件事都要做:
 * 定义 _POSIX_C_SOURCE 才有 struct timespec, 再 include <time.h> 才有函数声明。
 * 特性测试宏还必须出现在任何系统头文件之前 (含 <stdio.h>) —— features.h 一旦
 * 展开就不会再求值, 放在后面等于没写。 */
#  ifndef _POSIX_C_SOURCE
#    define _POSIX_C_SOURCE 200809L
#  endif
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "utils_serial.h"

/* ===== Platform Abstraction =====
 *
 * 整个文件里只有这一段处理平台差异, 其余代码全部平台无关。
 *
 * 句柄类型直接用平台原生类型, 不做窄化: Win64 的 HANDLE 是 64 位指针,
 * 存进 int 会截断 —— 那样做等于把 socket 模块里 nfds 那个坑又挖一遍。
 */

#ifdef _WIN32
#  include <windows.h>
typedef HANDLE serial_handle_t;
#  define SERIAL_INVALID_HANDLE INVALID_HANDLE_VALUE
#else
#  include <fcntl.h>
#  include <sys/select.h>
#  include <sys/time.h>
#  include <termios.h>
#  include <time.h>   /* clock_gettime / CLOCK_MONOTONIC, 见 _cpu_ms() */
#  include <unistd.h>
typedef int serial_handle_t;
#  define SERIAL_INVALID_HANDLE (-1)
#endif

#define SERIAL_PATH_MAX        (64)
#define SERIAL_DEFAULT_TIMEOUT_MS (2000)


/* ===== Structures ===== */

struct UtilSerialImpl {
    serial_handle_t   handle;
    UtilSerialConfig  cfg;
    char              device[SERIAL_PATH_MAX];
    int               timeout_ms;    /* serial_read_byte 的等待上限 */
    uint64_t          deadline_ms;   /* 软定时器的起点 (cpu_ms) */
    int               deadline_ms_len;
    UtilSerialError   last_error;
};


/* ===== Forward Declarations ===== */

static uint64_t _cpu_ms(void);
static bool     _apply_config(UtilSerial self);


/* ===== Internal Helpers ===== */

void serial_config_init(UtilSerialConfig* cfg)
{
    if (cfg == NULL)
        return;

    cfg->baud_rate = 9600;
    cfg->data_bits = 8;
    cfg->parity    = 'N';
    cfg->stop_bits = 1;
}

static char _normalize_parity(char parity)
{
    if (parity >= 'a' && parity <= 'z')
        parity = (char)(parity - 'a' + 'A');

    if (parity == 'E' || parity == 'O')
        return parity;

    return 'N';
}

static bool _normalize_config(UtilSerialConfig* cfg)
{
    if (cfg->data_bits < 5 || cfg->data_bits > 8)
        return false;

    if (cfg->stop_bits != 1 && cfg->stop_bits != 2)
        return false;

    if (cfg->baud_rate <= 0)
        return false;

    cfg->parity = _normalize_parity(cfg->parity);

    return true;
}

#ifdef _WIN32

static bool _map_baud(int baud, DWORD* out)
{
    switch (baud) {
    case 110:
        *out = CBR_110;
        return true;
    case 300:
        *out = CBR_300;
        return true;
    case 600:
        *out = CBR_600;
        return true;
    case 1200:
        *out = CBR_1200;
        return true;
    case 2400:
        *out = CBR_2400;
        return true;
    case 4800:
        *out = CBR_4800;
        return true;
    case 9600:
        *out = CBR_9600;
        return true;
    case 19200:
        *out = CBR_19200;
        return true;
    case 38400:
        *out = CBR_38400;
        return true;
    case 57600:
        *out = CBR_57600;
        return true;
    case 115200:
        *out = CBR_115200;
        return true;
    default:
        return false;
    }
}

static bool _apply_timeout(UtilSerial self)
{
    COMMTIMEOUTS to = {0};

    to.ReadIntervalTimeout        = MAXDWORD;
    to.ReadTotalTimeoutConstant   = (DWORD)self->timeout_ms;
    to.ReadTotalTimeoutMultiplier = 0;
    to.WriteTotalTimeoutConstant  = 0;
    to.WriteTotalTimeoutMultiplier = 0;

    return SetCommTimeouts(self->handle, &to) != 0;
}

static bool _apply_config(UtilSerial self)
{
    DCB dcb = {0};
    DWORD baud = 0;

    if (!_map_baud(self->cfg.baud_rate, &baud))
        return false;

    dcb.DCBlength = sizeof(DCB);
    if (GetCommState(self->handle, &dcb) == 0)
        return false;

    dcb.BaudRate = baud;
    dcb.ByteSize = (BYTE)self->cfg.data_bits;
    dcb.StopBits = (self->cfg.stop_bits == 1) ? ONESTOPBIT : TWOSTOPBITS;

    if (self->cfg.parity == 'N')
        dcb.Parity = NOPARITY;
    else if (self->cfg.parity == 'E')
        dcb.Parity = EVENPARITY;
    else
        dcb.Parity = ODDPARITY;

    return SetCommState(self->handle, &dcb) != 0;
}

static int _sys_read(UtilSerial self, uint8_t* buf, int size)
{
    DWORD got = 0;

    if (ReadFile(self->handle, buf, (DWORD)size, &got, NULL) == 0)
        return -1;

    return (int)got;
}

static int _sys_write(UtilSerial self, const uint8_t* buf, int size)
{
    DWORD put = 0;

    if (WriteFile(self->handle, buf, (DWORD)size, &put, NULL) == 0)
        return -1;

    return (int)put;
}

static bool _sys_drain(UtilSerial self)
{
    return FlushFileBuffers(self->handle) != 0;
}

static bool _sys_purge(UtilSerial self)
{
    return PurgeComm(self->handle, PURGE_RXCLEAR | PURGE_TXCLEAR) != 0;
}

static void _sys_close(UtilSerial self)
{
    CloseHandle(self->handle);
    self->handle = SERIAL_INVALID_HANDLE;
}

static serial_handle_t _sys_open(const char* device)
{
    /* 失败时 CreateFileA 返回 INVALID_HANDLE_VALUE, 与 SERIAL_INVALID_HANDLE 一致 */
    return CreateFileA(device, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
}

static uint64_t _cpu_ms(void)
{
    LARGE_INTEGER freq;
    LARGE_INTEGER now;

    if (!QueryPerformanceFrequency(&freq) || !QueryPerformanceCounter(&now))
        return 0;

    return (uint64_t)((now.QuadPart * 1000) / freq.QuadPart);
}

#else /* POSIX */

static bool _map_baud(int baud, speed_t* out)
{
    switch (baud) {
    case 300:
        *out = B300;
        return true;
    case 600:
        *out = B600;
        return true;
    case 1200:
        *out = B1200;
        return true;
    case 2400:
        *out = B2400;
        return true;
    case 4800:
        *out = B4800;
        return true;
    case 9600:
        *out = B9600;
        return true;
    case 19200:
        *out = B19200;
        return true;
    case 38400:
        *out = B38400;
        return true;
    case 57600:
        *out = B57600;
        return true;
    case 115200:
        *out = B115200;
        return true;
    default:
        return false;
    }
}

static bool _apply_timeout(UtilSerial self)
{
    /* POSIX 侧靠 select() 实现超时, VMIN/VTIME 设为 0 让 read() 立即返回,
     * 所以这里无事可做 —— 签名要与 Win32 侧一致, 故保留形参 */
    (void)self;
    return true;
}

static bool _apply_config(UtilSerial self)
{
    struct termios tio;
    speed_t        speed = 0;

    if (!_map_baud(self->cfg.baud_rate, &speed))
        return false;

    if (tcgetattr(self->handle, &tio) != 0)
        return false;

    if ((cfsetispeed(&tio, speed) != 0) || (cfsetospeed(&tio, speed) != 0))
        return false;

    tio.c_cflag |= (CREAD | CLOCAL);
    tio.c_cflag &= ~CSIZE;

    switch (self->cfg.data_bits) {
    case 5:
        tio.c_cflag |= CS5;
        break;
    case 6:
        tio.c_cflag |= CS6;
        break;
    case 7:
        tio.c_cflag |= CS7;
        break;
    case 8:
        tio.c_cflag |= CS8;
        break;
    default:
        return false;
    }

    if (self->cfg.stop_bits == 1)
        tio.c_cflag &= ~CSTOPB;
    else
        tio.c_cflag |= CSTOPB;

    if (self->cfg.parity == 'N') {
        tio.c_cflag &= ~PARENB;
        tio.c_iflag &= ~INPCK;
    }
    else if (self->cfg.parity == 'E') {
        tio.c_cflag |= PARENB;
        tio.c_cflag &= ~PARODD;
        tio.c_iflag |= INPCK;
    }
    else {
        tio.c_cflag |= PARENB;
        tio.c_cflag |= PARODD;
        tio.c_iflag |= INPCK;
    }

    /* 裸字节模式: 不做行编辑, 不做软件流控, 不做输出换行转换 */
    tio.c_lflag &= ~(ICANON | ECHO | ECHOE | ISIG);
    tio.c_iflag &= ~(IXON | IXOFF | IXANY | ICRNL);
    tio.c_iflag |= IGNBRK; /* 放行 0xff */
    tio.c_oflag &= ~OPOST;

    /* VMIN=0/VTIME=0 是 serial_read() 语义的基础: 空闲时 read() 立刻返回 0
     * ("当前没有数据"), 而不是像 VMIN>=1 那样报 EAGAIN 或一直阻塞。改成非 0
     * 值会让 serial_read() 在没有数据时返回 IO 错误。 */
    tio.c_cc[VMIN]  = 0;
    tio.c_cc[VTIME] = 0;

    if (tcflush(self->handle, TCIOFLUSH) != 0)
        return false;

    return tcsetattr(self->handle, TCSANOW, &tio) == 0;
}

static int _sys_read(UtilSerial self, uint8_t* buf, int size)
{
    ssize_t n = read(self->handle, buf, (size_t)size);

    if (n < 0)
        return -1;

    return (int)n;
}

static int _sys_write(UtilSerial self, const uint8_t* buf, int size)
{
    ssize_t n = write(self->handle, buf, (size_t)size);

    if (n < 0)
        return -1;

    return (int)n;
}

static bool _sys_drain(UtilSerial self)
{
    return tcdrain(self->handle) == 0;
}

static bool _sys_purge(UtilSerial self)
{
    return tcflush(self->handle, TCIOFLUSH) == 0;
}

static void _sys_close(UtilSerial self)
{
    /* 必须复位成 INVALID_HANDLE 而不是 0: 0 是 stdin 的 fd,
     * 复位成 0 会让第二次 close 关掉标准输入 */
    close(self->handle);
    self->handle = SERIAL_INVALID_HANDLE;
}

static serial_handle_t _sys_open(const char* device)
{
    /* 不带 O_EXCL: 串口设备不是普通文件, O_EXCL 会让 open 直接失败 */
    int fd = open(device, O_RDWR | O_NOCTTY | O_NONBLOCK);

    if (fd < 0)
        return SERIAL_INVALID_HANDLE;

    return fd;
}

static uint64_t _cpu_ms(void)
{
    struct timespec tp;

    if (clock_gettime(CLOCK_MONOTONIC, &tp) != 0)
        return 0;

    return ((uint64_t)tp.tv_sec) * 1000ULL + (uint64_t)(tp.tv_nsec / 1000000);
}

#endif /* _WIN32 */


/* ------------------------------------------------------------------ */
/* ------------------------------ 生命周期 ----------------------------- */
/* ------------------------------------------------------------------ */

UtilSerial serial_new(const char* device, const UtilSerialConfig* cfg)
{
    if (device == NULL || device[0] == '\0')
        return NULL;

    UtilSerial self = (UtilSerial)calloc(1, sizeof(struct UtilSerialImpl));
    if (self == NULL)
        return NULL;

    if (cfg != NULL)
        self->cfg = *cfg;
    else
        serial_config_init(&self->cfg);

    /* 参数非法时退回默认值, 而不是让实例处于半可用状态 */
    if (!_normalize_config(&self->cfg))
        serial_config_init(&self->cfg);

    if ((size_t)snprintf(self->device, sizeof(self->device), "%s", device) >= sizeof(self->device)) {
        /* 设备名被截断, 打开的会是另一个设备, 不如直接失败 */
        free(self);
        return NULL;
    }

    self->handle            = SERIAL_INVALID_HANDLE;
    self->timeout_ms        = SERIAL_DEFAULT_TIMEOUT_MS;
    self->deadline_ms       = 0;
    self->deadline_ms_len   = 0;
    self->last_error        = UTIL_SERIAL_OK;

    return self;
}

void serial_del(UtilSerial self)
{
    if (self == NULL)
        return;

    serial_close(self);
    free(self);
}


/* ------------------------------------------------------------------ */
/* ------------------------------ 开关设备 ----------------------------- */
/* ------------------------------------------------------------------ */

bool serial_open(UtilSerial self)
{
    if (self == NULL)
        return false;

    if (self->handle != SERIAL_INVALID_HANDLE)
        return true; /* 已经打开 */

    self->handle = _sys_open(self->device);
    if (self->handle == SERIAL_INVALID_HANDLE) {
        self->last_error = UTIL_SERIAL_ERR_OPEN;
        return false;
    }

    if (!_apply_config(self)) {
        _sys_close(self);
        self->last_error = UTIL_SERIAL_ERR_BAUD;
        return false;
    }

    if (!_apply_timeout(self)) {
        _sys_close(self);
        self->last_error = UTIL_SERIAL_ERR_OPEN;
        return false;
    }

    self->last_error = UTIL_SERIAL_OK;
    return true;
}

void serial_close(UtilSerial self)
{
    if (self == NULL)
        return;

    if (self->handle == SERIAL_INVALID_HANDLE)
        return;

    _sys_close(self);
}

bool serial_is_open(UtilSerial self)
{
    return (self != NULL) && (self->handle != SERIAL_INVALID_HANDLE);
}


/* ------------------------------------------------------------------ */
/* ------------------------------ 参数管理 ----------------------------- */
/* ------------------------------------------------------------------ */

bool serial_configure(UtilSerial self, const UtilSerialConfig* cfg)
{
    if (self == NULL || cfg == NULL)
        return false;

    UtilSerialConfig want = *cfg;
    if (!_normalize_config(&want)) {
        self->last_error = UTIL_SERIAL_ERR_PARAM;
        return false;
    }

    serial_close(self);

    self->cfg = want;

    if (!serial_open(self)) {
        /* 参数不合法时不应该把实例留在关闭状态之外, 这里保持关闭并报错 */
        return false;
    }

    return true;
}

const UtilSerialConfig* serial_config(UtilSerial self)
{
    static const UtilSerialConfig fallback = {9600, 8, 'N', 1};

    return (self != NULL) ? &self->cfg : &fallback;
}


/* ------------------------------------------------------------------ */
/* ------------------------------- 收发 -------------------------------- */
/* ------------------------------------------------------------------ */

int serial_read(UtilSerial self, uint8_t* buf, int max_bytes)
{
    if (self == NULL || buf == NULL || max_bytes <= 0) {
        if (self != NULL)
            self->last_error = UTIL_SERIAL_ERR_PARAM;
        return UTIL_SERIAL_ERR_PARAM;
    }

    if (self->handle == SERIAL_INVALID_HANDLE) {
        self->last_error = UTIL_SERIAL_ERR_CLOSED;
        return UTIL_SERIAL_ERR_CLOSED;
    }

    int n = _sys_read(self, buf, max_bytes);
    if (n < 0) {
        self->last_error = UTIL_SERIAL_ERR_IO;
        return UTIL_SERIAL_ERR_IO;
    }

    self->last_error = UTIL_SERIAL_OK;
    return n;
}

int serial_write(UtilSerial self, const uint8_t* buf, int size)
{
    if (self == NULL || buf == NULL || size <= 0) {
        if (self != NULL)
            self->last_error = UTIL_SERIAL_ERR_PARAM;
        return UTIL_SERIAL_ERR_PARAM;
    }

    if (self->handle == SERIAL_INVALID_HANDLE) {
        self->last_error = UTIL_SERIAL_ERR_CLOSED;
        return UTIL_SERIAL_ERR_CLOSED;
    }

    int n = _sys_write(self, buf, size);
    if (n < 0) {
        self->last_error = UTIL_SERIAL_ERR_IO;
        return UTIL_SERIAL_ERR_IO;
    }

    self->last_error = UTIL_SERIAL_OK;
    return n;
}

bool serial_drain(UtilSerial self)
{
    if (self == NULL || self->handle == SERIAL_INVALID_HANDLE)
        return false;

    return _sys_drain(self);
}

int serial_read_byte(UtilSerial self)
{
    if (self == NULL || self->handle == SERIAL_INVALID_HANDLE) {
        if (self != NULL)
            self->last_error = UTIL_SERIAL_ERR_CLOSED;
        return -1;
    }

#ifdef _WIN32
    /* Win32 侧的超时由 COMMTIMEOUTS 实现: ReadFile 最多阻塞 timeout_ms,
     * 超时后返回 TRUE 且读到 0 字节 */
    uint8_t byte = 0;
    int      n   = _sys_read(self, &byte, 1);

    if (n != 1) {
        self->last_error = UTIL_SERIAL_OK;
        return -1;
    }

    self->last_error = UTIL_SERIAL_OK;
    return (int)byte;
#else
    fd_set         set;
    struct timeval tv;

    FD_ZERO(&set);
    FD_SET(self->handle, &set);

    tv.tv_sec  = self->timeout_ms / 1000;
    tv.tv_usec = (self->timeout_ms % 1000) * 1000;

    const int ready = select(self->handle + 1, &set, NULL, NULL, &tv);
    if (ready <= 0) {
        /* 0 = 超时, <0 = 出错, 两者对调用方来说都只是"没读到" */
        self->last_error = UTIL_SERIAL_OK;
        return -1;
    }

    uint8_t byte = 0;
    if (_sys_read(self, &byte, 1) != 1) {
        self->last_error = UTIL_SERIAL_ERR_IO;
        return -1;
    }

    self->last_error = UTIL_SERIAL_OK;
    return (int)byte;
#endif
}

bool serial_purge(UtilSerial self)
{
    if (self == NULL || self->handle == SERIAL_INVALID_HANDLE)
        return false;

    return _sys_purge(self);
}


/* ------------------------------------------------------------------ */
/* ------------------------------- 超时 -------------------------------- */
/* ------------------------------------------------------------------ */

void serial_set_timeout(UtilSerial self, int ms)
{
    if (self == NULL || ms < 0)
        return;

    self->timeout_ms = ms;

    if (self->handle != SERIAL_INVALID_HANDLE)
        (void)_apply_timeout(self);
}

void serial_set_deadline(UtilSerial self, int ms)
{
    if (self == NULL || ms <= 0)
        return;

    self->deadline_ms     = _cpu_ms();
    self->deadline_ms_len = ms;
}

bool serial_deadline_expired(UtilSerial self)
{
    if (self == NULL || self->deadline_ms_len <= 0)
        return false;

    const uint64_t now = _cpu_ms();

    /* 用减法而不是 now > start + len, 这样即使 cpu_ms() 出现回绕也能正确比较 */
    return (now - self->deadline_ms) >= (uint64_t)self->deadline_ms_len;
}


/* ------------------------------------------------------------------ */
/* ------------------------------- 诊断 -------------------------------- */
/* ------------------------------------------------------------------ */

UtilSerialError serial_last_error(UtilSerial self)
{
    return (self != NULL) ? self->last_error : UTIL_SERIAL_ERR_PARAM;
}

const char* serial_strerror(UtilSerialError err)
{
    switch (err) {
    case UTIL_SERIAL_OK:
        return "success";
    case UTIL_SERIAL_ERR_PARAM:
        return "invalid parameter";
    case UTIL_SERIAL_ERR_OPEN:
        return "failed to open device";
    case UTIL_SERIAL_ERR_IO:
        return "transmit or receive failed";
    case UTIL_SERIAL_ERR_BAUD:
        return "baud rate not supported";
    case UTIL_SERIAL_ERR_CLOSED:
        return "device not open";
    case UTIL_SERIAL_ERR_NOMEM:
        return "out of memory";
    default:
        return "unknown error";
    }
}
