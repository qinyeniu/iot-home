#include "fake_semphr.h"

#include <stddef.h>
#include <string.h>

#define FAKE_SEMPHR_MAX 8

struct fake_semaphore {
    bool used;
    int depth;
};

static struct fake_semaphore s_semaphores[FAKE_SEMPHR_MAX];
static bool s_create_null;
static bool s_take_ok;
static uint32_t s_create_count;
static uint32_t s_delete_count;
static uint32_t s_take_count;
static uint32_t s_give_count;

void fake_semphr_reset(void)
{
    memset(s_semaphores, 0, sizeof(s_semaphores));
    s_create_null = false;
    s_take_ok = true;
    s_create_count = 0U;
    s_delete_count = 0U;
    s_take_count = 0U;
    s_give_count = 0U;
}

void fake_semphr_set_create_null(bool enabled)
{
    s_create_null = enabled;
}

void fake_semphr_set_take_ok(bool enabled)
{
    s_take_ok = enabled;
}

uint32_t fake_semphr_create_count(void)
{
    return s_create_count;
}

uint32_t fake_semphr_delete_count(void)
{
    return s_delete_count;
}

uint32_t fake_semphr_take_count(void)
{
    return s_take_count;
}

uint32_t fake_semphr_give_count(void)
{
    return s_give_count;
}

SemaphoreHandle_t xSemaphoreCreateRecursiveMutex(void)
{
    size_t i;

    ++s_create_count;
    if (s_create_null) {
        return NULL;
    }

    for (i = 0U; i < FAKE_SEMPHR_MAX; ++i) {
        if (!s_semaphores[i].used) {
            s_semaphores[i].used = true;
            s_semaphores[i].depth = 0;
            return &s_semaphores[i];
        }
    }
    return NULL;
}

BaseType_t xSemaphoreTakeRecursive(SemaphoreHandle_t mutex,
                                   TickType_t block_time)
{
    (void)block_time;

    ++s_take_count;
    if (mutex == NULL || !s_take_ok) {
        return pdFALSE;
    }

    ++mutex->depth;
    return pdTRUE;
}

BaseType_t xSemaphoreGiveRecursive(SemaphoreHandle_t mutex)
{
    ++s_give_count;
    if (mutex == NULL || mutex->depth <= 0) {
        return pdFALSE;
    }

    --mutex->depth;
    return pdTRUE;
}

void vSemaphoreDelete(SemaphoreHandle_t mutex)
{
    ++s_delete_count;
    if (mutex != NULL) {
        mutex->used = false;
        mutex->depth = 0;
    }
}
