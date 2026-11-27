#ifdef _WIN32
#  include <windows.h>
#else
#  include <semaphore.h>
#  include <pthread.h>
#  include <stdlib.h>
#endif

#include "utils_lock.h"


UtilSem util_sem_new(int init_count, int max_count)
{
#ifdef _WIN32
    HANDLE self = CreateSemaphore(NULL, init_count, max_count, NULL);
#else
    /* POSIX 无名信号量只有 value, 没有上限, max_count 在这边无对应物 */
    (void)max_count;

    sem_t* self = (sem_t*)malloc(sizeof(sem_t));
    if (self == NULL)
        return NULL;

    if (sem_init(self, 0, init_count) != 0) {
        free(self);
        return NULL;
    }
#endif

    return (UtilSem)self;
}


void util_sem_take(UtilSem sem)
{
    if (sem == NULL)
        return;

#ifdef _WIN32
    WaitForSingleObject((HANDLE)sem, INFINITE);
#else
    sem_wait((sem_t*)sem);
#endif
}


void util_sem_give(UtilSem sem)
{
    if (sem == NULL)
        return;

#ifdef _WIN32
    ReleaseSemaphore((HANDLE)sem, 1, NULL);
#else
    sem_post((sem_t*)sem);
#endif
}


void util_sem_del(UtilSem sem)
{
    if (sem == NULL)
        return;

#ifdef _WIN32
    CloseHandle((HANDLE)sem);
#else
    sem_destroy((sem_t*)sem);
    free(sem);
#endif
}


UtilMutex util_mutex_new()
{
#ifdef _WIN32
    HANDLE self = CreateMutex(NULL, FALSE, NULL);
#else
    pthread_mutex_t* self = (pthread_mutex_t*)malloc(sizeof(pthread_mutex_t));
    if (self == NULL)
        return NULL;

    if (pthread_mutex_init(self, NULL) != 0) {
        free(self);
        return NULL;
    }
#endif

    return (UtilMutex)self;
}


void util_mutex_lock(UtilMutex mtx)
{
    if (mtx == NULL)
        return;

#ifdef _WIN32
    WaitForSingleObject((HANDLE)mtx, INFINITE);
#else
    pthread_mutex_lock((pthread_mutex_t*)mtx);
#endif
}


void util_mutex_unlock(UtilMutex mtx)
{
    if (mtx == NULL)
        return;

#ifdef _WIN32
    ReleaseMutex((HANDLE)mtx);
#else
    pthread_mutex_unlock((pthread_mutex_t*)mtx);
#endif
}


void util_mutex_del(UtilMutex mtx)
{
    if (mtx == NULL)
        return;

#ifdef _WIN32
    CloseHandle((HANDLE)mtx);
#else
    pthread_mutex_destroy((pthread_mutex_t*)mtx);
    free(mtx);
#endif
}
