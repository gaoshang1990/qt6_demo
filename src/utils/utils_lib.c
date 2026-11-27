#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "utils_lib.h"


/**
 * @brief 进行8位算数和运算
 */
uint8_t check_sum_u8(uint8_t* data, uint32_t data_len)
{
    uint8_t s = 0;
    for (uint32_t i = 0; i < data_len; i++)
        s += data[i];

    return s;
}

/**
 * @brief   判断是否为 BCD 码
 */
bool is_bcd(uint8_t target)
{
    uint8_t lo = target & 0x0f;
    uint8_t hi = (target >> 4) & 0x0f;

    if ((lo <= 9) && (hi <= 9))
        return true;
    else
        return false;
}

/* bcd to hex: 0x10 -> 10(0x0a) */
uint8_t bcd2hex(uint8_t bcd)
{
    uint8_t lo = bcd & 0x0f;
    uint8_t hi = (bcd >> 4) & 0x0f;

    if (lo > 9 || hi > 9)
        return 0;

    return hi * 10 + lo;
}

/* hex to bcd: 0x10(16) -> 0x16 */
uint8_t hex2bcd(uint8_t hex)
{
    if (hex >= 99)
        return 0x99;

    uint8_t lo = hex % 10;
    uint8_t hi = hex / 10;

    return (hi << 4) | lo;
}

uint32_t hex2bcd32(uint32_t hex)
{
    uint8_t  tmp[4];
    uint32_t divisor = 1;
    for (int i = 0; i < 4; i++) {
        tmp[i] = (hex / divisor) % 100;
        tmp[i] = hex2bcd(tmp[i]);
        divisor *= 100;
    }

    return (uint32_t)byte2int(tmp, NULL, 4, UTIL_LITTLE_ENDIAN);
}

uint64_t bcd2int(uint8_t* bcd, uint8_t len)
{
    uint64_t ret    = 0;
    uint64_t weight = 1;

    for (uint8_t i = 0; i < len; i++) {
        ret += bcd2hex(bcd[i]) * weight;
        weight *= 100;
    }

    return ret;
}

/* memcpy in an opposite direction */
void memcpy_r(uint8_t* dst, uint8_t* src, uint32_t len)
{
    for (uint32_t i = 0; i < len; i++)
        dst[i] = src[len - i - 1];
}


void mem_swap(void* a, void* b, int size)
{
    uint8_t tmp;

    for (int i = 0; i < size; i++) {
        tmp                = *((uint8_t*)a + i);
        *((uint8_t*)a + i) = *((uint8_t*)b + i);
        *((uint8_t*)b + i) = tmp;
    }
}


/* memory data inversion of specified length */
int mem_rev(uint8_t* buf, int len)
{
    for (int i = 0; i < len / 2; i++) {
        uint8_t tmp      = buf[i];
        buf[i]           = buf[len - i - 1];
        buf[len - i - 1] = tmp;
    }

    return 0;
}


/**
 * @brief   Convert a series of bytes into an integer
 * @param   buf:    byte array
 * @param   offset: offset of the byte array, if offset is NULL, it will be ignored,
 *                  otherwise it will increase by len
 * @param   len:    length of the byte array, should <= sizeof(int64_t)
 * @param   mode:   0-little endian, 1-big endian
 */
uint64_t byte2int(uint8_t* buf, int* offset, int len, int mode)
{
    if (buf == NULL)
        return 0;

    if (offset)
        buf += *offset;

    /* len 是 int 而 sizeof 是 size_t, 直接比较会触发隐式的有符号/无符号转换:
     * len 为负时会被提升成巨大的无符号数, 从而走进截断分支。显式挡掉。 */
    if (len < 0)
        return 0;

    if ((size_t)len > sizeof(uint64_t))
        len = (int)sizeof(uint64_t);

    uint64_t ret = 0;
    for (int i = 0; i < len; i++) {
        int pos = (mode == UTIL_BIG_ENDIAN) ? i : len - 1 - i;

        ret = ret << 8;
        ret += buf[pos];
    }

    if (offset)
        *offset += len;

    return ret;
}

/**
 * @brief   Convert a short into a series of bytes
 */
void short2byte(uint8_t* dst, short src, int endian)
{
    int sys_endian = util_endian();
    /**
     * short value = 0x1234, uint8_t* ptr = (uint8_t*)&value;
     * little endian: ptr[0] = 0x34, ptr[1] = 0x12
     * big endian:    ptr[0] = 0x12, ptr[1] = 0x34
     */
    if (sys_endian == endian) {
        memcpy(dst, (void*)&src, sizeof(short));
    }
    else {
        memcpy_r(dst, (uint8_t*)&src, sizeof(short));
    }
}

/**
 * @brief   Convert an int into a series of bytes
 */
void int2byte(uint8_t* dst, int src, int endian)
{
    int sys_endian = util_endian();
    /**
     * int value = 0x12345678, uint8_t* ptr = (uint8_t*)&value;
     * little endian: ptr[0] = 0x78, ptr[1] = 0x56, ptr[2] = 0x34, ptr[3] = 0x12
     * big endian:    ptr[0] = 0x12, ptr[1] = 0x34, ptr[2] = 0x56, ptr[3] = 0x78
     */
    if (sys_endian == endian) {
        memcpy(dst, (void*)&src, sizeof(int));
    }
    else {
        memcpy_r(dst, (uint8_t*)&src, sizeof(int));
    }
}

double byte2fp(uint8_t* buf, int* offset, int len, int mode)
{
    int64_t ret = byte2int(buf, offset, len, mode);
    double* p   = (double*)&ret;

    return *p;
}


/* string to number, strlen should <= 8 */
uint64_t util_atox(const char* str, uint32_t len)
{
    if (len > 8)
        len = 8;

    uint64_t hex = 0;

    for (uint8_t i = 0; i < len; i++) {
        if (str[i] >= '0' && str[i] <= '9')
            hex = hex * 16 + str[i] - '0';
        else if (str[i] >= 'a' && str[i] <= 'f')
            hex = hex * 16 + str[i] - 'a' + 10;
        else if (str[i] >= 'A' && str[i] <= 'F')
            hex = hex * 16 + str[i] - 'A' + 10;
    }

    return hex;
}


/**
 * @brief   string turn to uint8 array:
 *          "680100" -> [0x68, 0x01, 0x00]
 * @return  the length of the converted array
 */
uint32_t str2byte(uint8_t* dst, uint32_t dst_size, const char* str)
{
    uint32_t j       = 0;
    uint32_t dst_len = 0;
    char     tmp[2]  = {0};

    for (uint32_t i = 0; i < strlen(str); i++) {
        if ((str[i] >= '0' && str[i] <= '9') || /*  */
            (str[i] >= 'a' && str[i] <= 'f') || /*  */
            (str[i] >= 'A' && str[i] <= 'F'))
        {
            tmp[j++] = str[i];
            if (j >= 2) {
                dst[dst_len++] = (uint8_t)util_atox(tmp, 2);
                if (dst_len >= dst_size) {
                    break;
                }
                memset(tmp, 0, 2);
                j = 0;
            }
        }
    }

    return dst_len;
}


/**
 * @brief   uint8 array turn to string:
 *          [0x68, 0x01, 0x00] -> "680100"
 */
void byte2str(char* str, uint8_t* buf, int buf_len)
{
    if (str == NULL || buf == NULL || buf_len <= 0) {
        printf("byte2str: invalid parameter\n");
        return;
    }

    for (int i = 0; i < buf_len; i++)
        sprintf(str + i * 2, "%02x", buf[i]);

    str[buf_len * 2] = '\0';
}

/**
 * @brief   Add a gap to each byte in the data array
 * @details This function adds a specified gap to each byte in the data array.
 *          If the addition results in a value greater than 0xFF, it wraps around.
 * @param   gap:    The gap to add to each byte, can be positive or negative.
 */
void add_gap(uint8_t* data, uint32_t data_len, int gap)
{
    for (uint32_t i = 0; i < data_len; i++)
        data[i] = (uint8_t)(data[i] + gap);
}

/**
 * @brief   Check system endianness
 * @details This function uses a union to check if the system is little-endian or big-endian.
 *          It stores the value 0x12345678 in a 32-bit integer and checks the first byte.
 *          If the first byte is 0x78, it's little-endian; if it's 0x12, it's big-endian.
 * @retval  UTIL_LITTLE_ENDIAN: little endian system (Intel x86/x64, ARM in little-endian mode)
 * @retval  UTIL_BIG_ENDIAN: big endian system (PowerPC, SPARC, some ARM configurations)
 */
int util_endian(void)
{
    union {
        uint32_t i;
        uint8_t  c[4];
    } test = {0x12345678};

    /* In little-endian system: c[0] = 0x78, c[1] = 0x56, c[2] = 0x34, c[3] = 0x12 */
    /* In big-endian system:    c[0] = 0x12, c[1] = 0x34, c[2] = 0x56, c[3] = 0x78 */

    if (test.c[0] == 0x78) {
        return UTIL_LITTLE_ENDIAN;
    }
    else if (test.c[0] == 0x12) {
        return UTIL_BIG_ENDIAN;
    }
    else {
        /* This should never happen on standard systems */
        return -1;
    }
}
