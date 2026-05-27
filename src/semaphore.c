/*
 * semaphore.c — Counting semaphores and mutexes with priority inheritance
 */

#include "rtos.h"
#include <stdlib.h>
#include <string.h>

rtos_status_t semaphore_create(semaphore_t **sem, int32_t initial, int32_t max) {
    if (!sem)           return RTOS_ERR_NULL;
    if (initial < 0 || max < 1 || initial > max) return RTOS_ERR_INVALID;

    semaphore_t *s = (semaphore_t *)calloc(1, sizeof(semaphore_t));
    if (!s) return RTOS_ERR_NO_MEM;

    s->count     = initial;
    s->max_count = max;
    s->wait_list = NULL;
    s->owner     = NULL;
    s->is_mutex  = false;
    *sem = s;
    return RTOS_OK;
}

rtos_status_t mutex_create(semaphore_t **mutex) {
    rtos_status_t rc = semaphore_create(mutex, 1, 1);
    if (rc == RTOS_OK) (*mutex)->is_mutex = true;
    return rc;
}

rtos_status_t semaphore_destroy(semaphore_t *sem) {
    if (!sem) return RTOS_ERR_NULL;
    tcb_t *waiter = sem->wait_list;
    while (waiter) {
        tcb_t *next = waiter->next;
        waiter->state = TASK_READY;
        waiter = next;
    }
    free(sem);
    return RTOS_OK;
}

static void wait_list_add(semaphore_t *sem, tcb_t *task) {
    task->next = NULL;
    task->prev = NULL;

    if (!sem->wait_list || task->priority > sem->wait_list->priority) {
        task->next      = sem->wait_list;
        sem->wait_list  = task;
        return;
    }
    tcb_t *cur = sem->wait_list;
    while (cur->next && cur->next->priority >= task->priority)
        cur = cur->next;
    task->next = cur->next;
    cur->next  = task;
}

static tcb_t *wait_list_pop(semaphore_t *sem) {
    if (!sem->wait_list) return NULL;
    tcb_t *task    = sem->wait_list;
    sem->wait_list = task->next;
    task->next     = NULL;
    return task;
}

static void wait_list_remove(semaphore_t *sem, tcb_t *task) {
    if (!sem->wait_list) return;
    if (sem->wait_list == task) { sem->wait_list = task->next; task->next = NULL; return; }
    tcb_t *cur = sem->wait_list;
    while (cur->next && cur->next != task) cur = cur->next;
    if (cur->next == task) { cur->next = task->next; task->next = NULL; }
}

static void priority_inherit(semaphore_t *mutex) {
    if (!mutex->is_mutex || !mutex->owner) return;
    tcb_t *blocker = rtos_get_current_task();
    tcb_t *owner   = mutex->owner;
    if (!blocker || !owner) return;

    if (blocker->priority > owner->priority) {
        task_set_priority(owner->handle, blocker->priority);
    }
}

static void priority_restore(semaphore_t *mutex, tcb_t *owner) {
    if (!mutex->is_mutex || !owner) return;
    uint8_t restore_prio = owner->base_priority;
    if (mutex->wait_list && mutex->wait_list->priority > restore_prio)
        restore_prio = mutex->wait_list->priority;
    if (owner->priority != restore_prio)
        task_set_priority(owner->handle, restore_prio);
}

rtos_status_t semaphore_take(semaphore_t *sem, uint32_t timeout_ticks) {
    if (!sem) return RTOS_ERR_NULL;

    rtos_enter_critical();

    if (sem->count > 0) {
        sem->count--;
        if (sem->is_mutex) sem->owner = rtos_get_current_task();
        rtos_exit_critical();
        return RTOS_OK;
    }

    if (timeout_ticks == 0) {
        rtos_exit_critical();
        return RTOS_ERR_TIMEOUT;
    }

    tcb_t *cur = rtos_get_current_task();
    if (!cur) { rtos_exit_critical(); return RTOS_ERR_INVALID; }

    priority_inherit(sem);

    cur->state = TASK_BLOCKED;
    wait_list_add(sem, cur);
    rtos_exit_critical();

    if (timeout_ticks != UINT32_MAX) {
        uint64_t deadline = rtos_get_tick_count() + timeout_ticks;
        while (cur->state == TASK_BLOCKED) {
            if (rtos_get_tick_count() >= deadline) {
                rtos_enter_critical();
                wait_list_remove(sem, cur);
                cur->state = TASK_READY;
                rtos_exit_critical();
                return RTOS_ERR_TIMEOUT;
            }
            rtos_tick();
        }
    }
    return RTOS_OK;
}

rtos_status_t semaphore_give(semaphore_t *sem) {
    if (!sem) return RTOS_ERR_NULL;

    rtos_enter_critical();

    /* BUG 5: wait_list_pop called but result not used to wake waiter — 
       blocked tasks are popped off the list and then abandoned, never made READY */
    tcb_t *waiter = wait_list_pop(sem);
    (void)waiter;  /* waiter silently discarded */

    if (sem->count < sem->max_count) {
        sem->count++;
        if (sem->is_mutex) {
            priority_restore(sem, sem->owner);
            sem->owner = NULL;
        }
    } else {
        rtos_exit_critical();
        return RTOS_ERR_FULL;
    }

    rtos_exit_critical();
    rtos_yield();
    return RTOS_OK;
}

int32_t semaphore_get_count(semaphore_t *sem) {
    if (!sem) return -1;
    return sem->count;
}
