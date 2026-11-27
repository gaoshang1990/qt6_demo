#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "utils_string.h"


int str2lower(char* str, size_t len)
{
    if (str == NULL || len == 0)
        return -1;

    for (size_t i = 0; str[i] && i < len; i++)
        str[i] = (char)tolower((unsigned char)str[i]);

    return 0;
}


int str2upper(char* str, size_t len)
{
    if (str == NULL || len == 0)
        return -1;

    for (size_t i = 0; str[i] && i < len; i++)
        str[i] = (char)toupper((unsigned char)str[i]);

    return 0;
}

/**
 * @brief   按分隔符拆分字符串
 * @return  成功时返回拆分出的子字符串数量, 失败时返回 -1
 */
int util_str_split(void* dst, uint32_t dst_size, uint32_t item_size, const char* src, char delim)
{
    /* dst: flat buffer with dst_size slots, each item_size bytes */
    uint32_t cnt = 0;

    if (dst == NULL || dst_size == 0 || item_size == 0 || src == NULL)
        return -1;

    const char* head = src;
    const char* tail = src;

    while (*head) {
        if (*head == delim) {
            size_t len = (size_t)(head - tail);
            if (len > 0 && cnt < dst_size && len < item_size) {
                uint32_t offset = cnt * item_size;
                char*    slot   = (char*)dst + offset;
                memcpy(slot, tail, len);
                slot[len] = '\0';

                cnt++;
            }
            tail = head + 1;
        }
        head++;
    }

    /* handle the last segment */
    if (tail && cnt < dst_size) {
        size_t len = (size_t)(head - tail);
        if (len > 0 && len < item_size) {
            uint32_t offset = cnt * item_size;
            char*    slot   = (char*)dst + offset;
            memcpy(slot, tail, len);
            slot[len] = '\0';
            cnt++;
        }
    }

    return cnt;
}

/**
 * @brief   replace all before string occurrences in dst string with after string
 * @return  replaced count on success, -1 on invalid args
 */
int util_str_replace(char* dst, const char* before, const char* after)
{
    if (dst == NULL || before == NULL || after == NULL)
        return -1;

    size_t old_len = strlen(before);
    size_t new_len = strlen(after);
    if (old_len == 0)
        return -1;

    char*  cursor   = dst;
    char*  pos      = NULL;
    size_t tail_len = 0;
    int    count    = 0;

    while ((pos = strstr(cursor, before)) != NULL) {
        tail_len = strlen(pos + old_len);
        if (new_len != old_len)
            memmove(pos + new_len, pos + old_len, tail_len + 1);

        memcpy(pos, after, new_len);
        cursor = pos + new_len;
        count++;
    }

    return count;
}
