#ifdef _WIN32
#  include <windows.h>
#  include <process.h>
#else
#  include <pthread.h>
#  include <unistd.h>
#  include <sys/syscall.h>
#  include <stdlib.h>
#  include <stdbool.h>
#endif

#include "utils_thread.h"


struct UtilThreadImpl {
    UtilThreadFunc func;
    void*           arg;

#ifdef _WIN32
    HANDLE native_thread;
#else
    pthread_t native_thread;
#endif
};


/* 通用线程入口函数，兼容 Windows 和 Linux */
#ifdef _WIN32
static DWORD thread_entry(LPVOID arg)
#else
static void* thread_entry(void* arg)
#endif
{
    void* ret = NULL;

    UtilThread thread = (UtilThread)arg;
    if (thread && thread->func)
        ret = thread->func(thread->arg);

#ifdef _WIN32
    return (DWORD)(uintptr_t)ret;
#else
    return ret;
#endif
}


UtilThread util_thread_create(UtilThreadFunc func, void* arg)
{
    if (func == NULL)
        return NULL;

    UtilThread thread = (UtilThread)malloc(sizeof(struct UtilThreadImpl));
    if (thread == NULL)
        return NULL;

    thread->func = func;
    thread->arg  = arg;

#ifdef _WIN32
    thread->native_thread = CreateThread(0, 0, thread_entry, thread, 0, NULL);
    if (thread->native_thread == NULL) {
        free(thread);
        return NULL;
    }
#else
    if (0 != pthread_create(&thread->native_thread, NULL, thread_entry, thread)) {
        free(thread);
        return NULL;
    }
#endif

    return thread;
}


void util_thread_join(UtilThread self)
{
    if (self == NULL)
        return;

#ifdef _WIN32
    WaitForSingleObject(self->native_thread, INFINITE);
    CloseHandle(self->native_thread);
#else
    pthread_join(self->native_thread, NULL);
#endif
}


void util_thread_detach(UtilThread self)
{
    if (self == NULL)
        return;

#ifdef _WIN32
    CloseHandle(self->native_thread);
#else
    pthread_detach(self->native_thread);
#endif
}


/**
 * @brief   销毁线程对象, 销毁前应确认线程已运行, 即在 create 后不能马上销毁
 *          因为此时在 thread_entry() 中还在执行 thread->func(thread->arg)
 */
void util_thread_destroy(UtilThread self)
{
    if (self == NULL)
        return;

    free(self);
}


void util_thread_exit(void)
{
#ifdef _WIN32
    _endthreadex(0);
#else
    pthread_exit(NULL);
#endif
}


void util_thread_sleep(int ms)
{
#ifdef _WIN32
    Sleep(ms);
#else
    usleep(ms * 1000);
#endif
}


int util_thread_tid(void)
{
#ifdef _WIN32
    return (int)GetCurrentThreadId();
#else
    return (int)syscall(SYS_gettid);
#endif
}


int util_thread_pid(void)
{
#ifdef _WIN32
    return (int)GetCurrentProcessId();
#else
    return (int)getpid();
#endif
}
