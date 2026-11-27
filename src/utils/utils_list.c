#include <stdlib.h>

#include "utils_list.h"
#include "utils_lock.h"


typedef struct _UtilNode_t_ {
    struct _UtilNode_t_* next;
    struct _UtilNode_t_* prev;

    void* data;
} UtilNode;


struct UtilListImpl {
    UtilNode* head;
    UtilNode* tail;

    UtilMutex lock;

    size_t cnt;
};


UtilList list_new(bool thread_safe)
{
    UtilList lst = (UtilList)malloc(sizeof(struct UtilListImpl));
    if (lst == NULL)
        return NULL;

    lst->lock = thread_safe ? util_mutex_new() : NULL;
    lst->head = NULL;
    lst->tail = NULL;
    lst->cnt  = 0;

    return lst;
}

void list_push(UtilList self, void* data)
{
    if (self == NULL)
        return;

    UtilNode* node = (UtilNode*)malloc(sizeof(UtilNode));
    if (node == NULL)
        return;

    node->data = data;

    util_mutex_lock(self->lock);
    {
        if (self->head == NULL) { /* is list empty? */
            self->head = node;

            node->prev = NULL;
			node->next = NULL;
        }
        else {
            self->tail->next = node;

            node->prev = self->tail;
			node->next = NULL;
        }

        self->tail = node;
        self->cnt++;
    }
    util_mutex_unlock(self->lock);
}

void* list_pop(UtilList self)
{
    if (self == NULL)
        return NULL;

    void* ret = NULL;

    util_mutex_lock(self->lock);
    {
        UtilNode* old_head = self->head;

        if (old_head != NULL) {          /* is list empty? */
            self->head = old_head->next; /* make next node be 1st */
            if (self->head)
                self->head->prev = NULL;
            else
                self->tail = NULL;

            self->cnt--; /* update node count */

            ret = old_head->data;
            free(old_head);
        }
    }
    util_mutex_unlock(self->lock);

    return ret;
}

static UtilNode* _list_next(UtilNode* node)
{
    if (node == NULL)
        return NULL;

    return node->next;
}

static UtilNode* _list_nstep(UtilNode* node, int nstep)
{
    UtilNode* tmp_node = node;

    for (int i = 0; i < nstep; i++)
        tmp_node = _list_next(tmp_node);

    return tmp_node;
}

void* list_nth(UtilList self, int index)
{
    if (self == NULL)
        return NULL;

    void* ret = NULL;

    util_mutex_lock(self->lock);
    {
        UtilNode* node = _list_nstep(self->head, index);
        if (node)
            ret = node->data;
    }
    util_mutex_unlock(self->lock);

    return ret;
}

size_t list_len(UtilList self)
{
    if (self == NULL)
        return 0;

    size_t ret = 0;

    util_mutex_lock(self->lock);
    {
        ret = self->cnt;
    }
    util_mutex_unlock(self->lock);

    return ret;
}


bool list_contains(UtilList self, void* data)
{
    if (self == NULL)
        return false;

    bool ret = false;

    util_mutex_lock(self->lock);
    {
        UtilNode* node = self->head;
        while (node) {
            if (node->data == data) {
                ret = true;
                break;
            }
            node = node->next;
        }
    }
    util_mutex_unlock(self->lock);

    return ret;
}


void list_remove(UtilList self, void* data)
{
    if (self == NULL)
        return;

    util_mutex_lock(self->lock);
    {
        UtilNode* node = self->head;
        while (node) {
            if (node->data == data)
                break;

            node = node->next;
        }

        if (node) {
            if (node->prev)
                node->prev->next = node->next;
            else
                self->head = node->next;

            if (node->next)
                node->next->prev = node->prev;
            else
                self->tail = node->prev;

            self->cnt--;
            free(node);
        }
    }
    util_mutex_unlock(self->lock);
}

/**
 * @brief   查找满足条件的节点
 * @param   predicate  函数指针, 接受节点数据和额外参数, 返回布尔值
 * @param   arg        额外参数, 传递给 predicate 函数
 */
void* list_find_if(UtilList self, bool (*predicate)(void* data, void* arg), void* arg)
{
    if (self == NULL || predicate == NULL)
        return NULL;

    void* ret = NULL;

    util_mutex_lock(self->lock);
    {
        UtilNode* node = self->head;
        while (node) {
            if (predicate(node->data, arg)) {
                ret = node->data;
                break;
            }
            node = node->next;
        }
    }
    util_mutex_unlock(self->lock);

    return ret;
}

/**
 * @brief   delete a list and all its nodes
 * @note    this function does not free the data in the nodes,
 *          user must free the data in the nodes before calling this function
 */
void list_del(UtilList self)
{
    if (self == NULL)
        return;

    UtilNode* node = self->head;
    while (node != NULL) {
        UtilNode* next = node->next;
        free(node);
        node = next;
    }

    if (self->lock)
        util_mutex_del(self->lock);

    free(self);
}
