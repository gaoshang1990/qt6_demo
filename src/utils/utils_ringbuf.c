#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "utils_ringbuf.h"
#include "utils_lock.h"


#ifndef _ffree
#  define _ffree(p)           \
      do {                    \
          if (p) {            \
              free((void*)p); \
              p = NULL;       \
          }                   \
      } while (0)
#endif


struct UtilRingbufImpl {
    UtilMutex lock;

    uint8_t* buf;
    bool     owns_buf; /* buf 是否由本实例分配, 决定 ringbuf_del() 是否释放它 */

    size_t ring_size;
    size_t item_size;

    size_t head;
    size_t tail;
};


UtilRingbuf ringbuf_new(size_t ring_size, size_t item_size, bool thread_safe)
{
    if (ring_size == 0 || item_size == 0)
        return NULL;

    UtilRingbuf ring = (UtilRingbuf)calloc(1, sizeof(struct UtilRingbufImpl));
    if (ring == NULL)
        return NULL;

    ring->buf = (uint8_t*)calloc(ring_size, item_size);
    if (ring->buf) {
        ring->lock      = thread_safe ? util_mutex_new() : NULL;
        ring->owns_buf  = true;
        ring->ring_size = ring_size;
        ring->item_size = item_size;

        if (thread_safe && ring->lock == NULL) {
            _ffree(ring->buf);
            _ffree(ring);
            return NULL;
        }
    }
    else {
        _ffree(ring);
    }

    return ring;
}


/**
 * @brief   Create a ring buffer using an existing buffer.
 *          The buffer must be large enough to hold ring_size * item_size bytes.
 */
UtilRingbuf ringbuf_new_from_buf(void* buf, size_t ring_size, size_t item_size, bool thread_safe)
{
    if (buf == NULL || ring_size == 0 || item_size == 0)
        return NULL;

    UtilRingbuf ring = (UtilRingbuf)calloc(1, sizeof(struct UtilRingbufImpl));
    if (ring == NULL)
        return NULL;

    ring->buf       = buf;
    ring->owns_buf  = false; /* buf 属于调用方, ringbuf_del() 不得释放 */
    ring->lock      = thread_safe ? util_mutex_new() : NULL;
    ring->ring_size = ring_size;
    ring->item_size = item_size;

    if (thread_safe && ring->lock == NULL) {
        _ffree(ring);
        return NULL;
    }

    return ring;
}


static void ringbuf_lock(UtilRingbuf self)
{
    if (self)
        util_mutex_lock(self->lock);
}


static void ringbuf_unlock(UtilRingbuf self)
{
    if (self)
        util_mutex_unlock(self->lock);
}


size_t ringbuf_len(UtilRingbuf self)
{
    if (self == NULL)
        return 0;

    ringbuf_lock(self);
    size_t len = self->head - self->tail;
    ringbuf_unlock(self);

    return len;
}


bool ringbuf_full(UtilRingbuf self)
{
    if (self == NULL)
        return false;

    return ringbuf_len(self) >= self->ring_size;
}


bool ringbuf_empty(UtilRingbuf self)
{
    if (self == NULL)
        return true;

    ringbuf_lock(self);
    bool ret = (self->head == self->tail); /* if head == tail, ring is empty */
    ringbuf_unlock(self);

    return ret;
}


/**
 * @brief   当 ringbuf 满时, 覆盖最旧的数据
 */
int ringbuf_push(UtilRingbuf self, void* src)
{
    if (self == NULL || src == NULL)
        return -RING_BUF_NULL;

    ringbuf_lock(self);
    {
        size_t len = self->head - self->tail;
        if (len >= self->ring_size)
            self->tail++; /* drop the oldest item when buffer is full */

        size_t pos = self->head++ % self->ring_size;
        if (self->head < self->tail) { /* 环回处理 */
            self->head += self->ring_size;
            self->tail += self->ring_size;
        }

        memcpy(self->buf + pos * self->item_size, src, self->item_size);
    }
    ringbuf_unlock(self);

    return RING_BUF_OK;
}


void* ringbuf_pop(UtilRingbuf self)
{
    if (self == NULL)
        return NULL;

    ringbuf_lock(self);

    size_t len = self->head - self->tail;
    if (len == 0) {
        ringbuf_unlock(self);
        return NULL;
    }

    size_t pos  = self->tail++ % self->ring_size;
    void*  data = self->buf + pos * self->item_size;

    ringbuf_unlock(self);

    return data;
}


void* ringbuf_peek(UtilRingbuf self, int index)
{
    if (self == NULL || index < 0)
        return NULL;

    ringbuf_lock(self);

    size_t len = self->head - self->tail;
    if ((size_t)index >= len) {
        ringbuf_unlock(self);
        return NULL;
    }

    size_t pos  = (self->tail + (size_t)index) % self->ring_size;
    void*  data = self->buf + pos * self->item_size;

    ringbuf_unlock(self);

    return data;
}


/**
 * @brief   弹出队首元素并拷贝到 dst, 全程持锁
 * @param   dst       接收缓冲区
 * @param   dst_size  dst 的字节数, 必须 >= item_size
 * @return  RING_BUF_OK  表示已弹出并拷贝
 *         -RING_BUF_EMPTY 表示队列为空
 *         -RING_BUF_NULL  表示 self 或 dst 为 NULL
 *         -RING_BUF_PARAM 表示 dst_size 小于 item_size
 * @note    只有成功时才消费元素; 失败时 dst 不会被写入
 *
 * 相比 ringbuf_pop + 手工 memcpy, 本函数在锁内完成整个操作。
 * 因为 ringbuf_pop 放锁之后, 生产者随时可能写回同一槽位
 * (缓冲区处于「满」状态时, 下一次 push 就会命中刚 pop 的那个槽位),
 * 所以多线程场景下只有本接口是安全的。
 */
int ringbuf_pop_copy(UtilRingbuf self, void* dst, size_t dst_size)
{
    if (self == NULL || dst == NULL)
        return -RING_BUF_NULL;

    if (dst_size < self->item_size)
        return -RING_BUF_PARAM;

    ringbuf_lock(self);

    int ret = RING_BUF_OK;

    if (self->head == self->tail) {
        ret = -RING_BUF_EMPTY;
    }
    else {
        size_t pos = self->tail++ % self->ring_size;
        memcpy(dst, self->buf + pos * self->item_size, self->item_size);
    }

    ringbuf_unlock(self);

    return ret;
}


void ringbuf_clear(UtilRingbuf self)
{
    if (self == NULL)
        return;

    ringbuf_lock(self);
    self->tail = self->head;
    ringbuf_unlock(self);
}


void ringbuf_del(UtilRingbuf self)
{
    if (self == NULL)
        return;

    util_mutex_del(self->lock);

    if (self->owns_buf)
        _ffree(self->buf);

    _ffree(self);
}
