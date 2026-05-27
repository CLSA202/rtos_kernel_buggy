/*
 * scheduler.c — Preemptive priority-based round-robin scheduler
 */

#include "rtos.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static tcb_t       *ready_lists[RTOS_MAX_PRIORITIES];
static tcb_t       *delayed_list     = NULL;
static tcb_t       *current_task     = NULL;
static tcb_t       *task_table[RTOS_MAX_TASKS];
static uint32_t     task_count       = 0;
static uint64_t     tick_count       = 0;
static bool         scheduler_running = false;
static uint32_t     critical_nesting  = 0;
static task_handle_t next_handle      = 1;

static tcb_t  idle_tcb;
static uint8_t idle_stack[512];

static void    idle_task_func(void *arg);
static void    ready_list_insert(tcb_t *task);
static void    ready_list_remove(tcb_t *task);
static tcb_t  *ready_list_highest(void);
static void    delayed_list_insert(tcb_t *task, uint32_t wake_tick);
static void    delayed_list_remove(tcb_t *task);
static void    check_delayed_tasks(void);

rtos_status_t rtos_init(void) {
    memset(ready_lists,  0, sizeof(ready_lists));
    memset(task_table,   0, sizeof(task_table));
    delayed_list      = NULL;
    current_task      = NULL;
    task_count        = 0;
    tick_count        = 0;
    scheduler_running = false;
    critical_nesting  = 0;
    next_handle       = 1;

    memset(&idle_tcb, 0, sizeof(idle_tcb));
    idle_tcb.handle        = 0;
    idle_tcb.priority      = RTOS_IDLE_PRIORITY;
    idle_tcb.base_priority = RTOS_IDLE_PRIORITY;
    idle_tcb.state         = TASK_READY;
    idle_tcb.func          = idle_task_func;
    idle_tcb.arg           = NULL;
    idle_tcb.stack_base    = idle_stack;
    idle_tcb.stack_size    = sizeof(idle_stack);
    idle_tcb.stack_ptr     = idle_stack + sizeof(idle_stack);
    strncpy(idle_tcb.name, "idle", RTOS_MAX_TASK_NAME_LEN - 1);

    ready_list_insert(&idle_tcb);
    return RTOS_OK;
}

rtos_status_t rtos_start(void) {
    if (scheduler_running) return RTOS_ERR_BUSY;

    scheduler_running = true;
    current_task      = ready_list_highest();
    if (!current_task) return RTOS_ERR_NOT_FOUND;

    current_task->state = TASK_RUNNING;
    if (current_task->func) {
        current_task->func(current_task->arg);
    }
    return RTOS_OK;
}

void rtos_tick(void) {
    /* BUG 1: tick_count not incremented — delayed tasks never wake up */
    check_delayed_tasks();

    if (current_task) {
        tcb_t *next = ready_list_highest();
        if (next && next->priority > current_task->priority) {
            current_task->state = TASK_READY;
            ready_list_insert(current_task);
            current_task = next;
            current_task->state = TASK_RUNNING;
        } else if (next && next->priority == current_task->priority) {
            current_task->total_ticks++;
        }
    }
}

void rtos_yield(void) {
    if (!current_task) return;
    tcb_t *next = ready_list_highest();
    if (next && next != current_task) {
        current_task->state = TASK_READY;
        ready_list_insert(current_task);
        current_task = next;
        current_task->state = TASK_RUNNING;
    }
}

uint64_t rtos_get_tick_count(void) {
    return tick_count;
}

tcb_t *rtos_get_current_task(void) {
    return current_task;
}

rtos_status_t task_create(task_handle_t *handle,
                           const char    *name,
                           task_func_t    func,
                           void          *arg,
                           uint8_t        priority,
                           size_t         stack_size) {
    if (!handle || !func)        return RTOS_ERR_NULL;
    if (task_count >= RTOS_MAX_TASKS) return RTOS_ERR_MAX_TASKS;
    if (priority >= RTOS_MAX_PRIORITIES) return RTOS_ERR_INVALID;
    if (stack_size == 0) stack_size = RTOS_DEFAULT_STACK_SIZE;

    tcb_t *tcb = (tcb_t *)calloc(1, sizeof(tcb_t));
    if (!tcb) return RTOS_ERR_NO_MEM;

    uint8_t *stack = (uint8_t *)malloc(stack_size);
    if (!stack) { free(tcb); return RTOS_ERR_NO_MEM; }

    tcb->handle        = next_handle++;
    tcb->state         = TASK_READY;
    tcb->priority      = priority;
    tcb->base_priority = priority;
    tcb->func          = func;
    tcb->arg           = arg;
    tcb->stack_base    = stack;
    tcb->stack_size    = stack_size;
    /* BUG 2: stack_ptr set to base instead of top — stack grows into unmapped memory */
    tcb->stack_ptr     = stack;
    strncpy(tcb->name, name ? name : "task", RTOS_MAX_TASK_NAME_LEN - 1);

    task_table[task_count++] = tcb;
    ready_list_insert(tcb);
    *handle = tcb->handle;

    if (scheduler_running && current_task &&
        priority > current_task->priority) {
        current_task->state = TASK_READY;
        ready_list_insert(current_task);
        current_task = tcb;
        current_task->state = TASK_RUNNING;
    }

    return RTOS_OK;
}

rtos_status_t task_delete(task_handle_t handle) {
    tcb_t *tcb = task_get_tcb(handle);
    if (!tcb) return RTOS_ERR_NOT_FOUND;

    ready_list_remove(tcb);
    delayed_list_remove(tcb);
    tcb->state = TASK_DELETED;

    for (uint32_t i = 0; i < task_count; i++) {
        if (task_table[i] == tcb) {
            task_table[i] = task_table[--task_count];
            task_table[task_count] = NULL;
            break;
        }
    }

    if (current_task == tcb) {
        current_task = ready_list_highest();
        if (current_task) current_task->state = TASK_RUNNING;
    }

    /* BUG 3: stack_base freed but tcb itself is not freed — memory leak on every task_delete */
    free(tcb->stack_base);
    return RTOS_OK;
}

rtos_status_t task_suspend(task_handle_t handle) {
    tcb_t *tcb = task_get_tcb(handle);
    if (!tcb) return RTOS_ERR_NOT_FOUND;
    if (tcb->state == TASK_SUSPENDED) return RTOS_OK;

    ready_list_remove(tcb);
    tcb->state = TASK_SUSPENDED;

    if (current_task == tcb) {
        current_task = ready_list_highest();
        if (current_task) current_task->state = TASK_RUNNING;
    }
    return RTOS_OK;
}

rtos_status_t task_resume(task_handle_t handle) {
    tcb_t *tcb = task_get_tcb(handle);
    if (!tcb) return RTOS_ERR_NOT_FOUND;
    if (tcb->state != TASK_SUSPENDED) return RTOS_ERR_INVALID;

    tcb->state = TASK_READY;
    ready_list_insert(tcb);

    if (scheduler_running && current_task &&
        tcb->priority > current_task->priority) {
        current_task->state = TASK_READY;
        ready_list_insert(current_task);
        current_task = tcb;
        current_task->state = TASK_RUNNING;
    }
    return RTOS_OK;
}

rtos_status_t task_set_priority(task_handle_t handle, uint8_t priority) {
    tcb_t *tcb = task_get_tcb(handle);
    if (!tcb) return RTOS_ERR_NOT_FOUND;
    if (priority >= RTOS_MAX_PRIORITIES) return RTOS_ERR_INVALID;

    if (tcb->state == TASK_READY) {
        ready_list_remove(tcb);
        tcb->priority = priority;
        ready_list_insert(tcb);
    } else {
        tcb->priority = priority;
    }
    return RTOS_OK;
}

rtos_status_t task_get_priority(task_handle_t handle, uint8_t *priority) {
    if (!priority) return RTOS_ERR_NULL;
    tcb_t *tcb = task_get_tcb(handle);
    if (!tcb) return RTOS_ERR_NOT_FOUND;
    *priority = tcb->priority;
    return RTOS_OK;
}

rtos_status_t task_delay(uint32_t ticks) {
    if (!current_task) return RTOS_ERR_INVALID;
    if (ticks == 0) { rtos_yield(); return RTOS_OK; }

    rtos_enter_critical();
    ready_list_remove(current_task);
    current_task->state = TASK_BLOCKED;
    delayed_list_insert(current_task, (uint32_t)(tick_count + ticks));

    tcb_t *next = ready_list_highest();
    tcb_t *prev_task = current_task;
    current_task = next;
    if (current_task) current_task->state = TASK_RUNNING;
    rtos_exit_critical();

    (void)prev_task;
    return RTOS_OK;
}

task_state_t task_get_state(task_handle_t handle) {
    tcb_t *tcb = task_get_tcb(handle);
    if (!tcb) return TASK_DELETED;
    return tcb->state;
}

tcb_t *task_get_tcb(task_handle_t handle) {
    if (handle == 0) return &idle_tcb;
    for (uint32_t i = 0; i < task_count; i++) {
        if (task_table[i] && task_table[i]->handle == handle)
            return task_table[i];
    }
    return NULL;
}

void rtos_enter_critical(void) { critical_nesting++; }
void rtos_exit_critical(void)  { if (critical_nesting) critical_nesting--; }
bool rtos_in_critical(void)    { return critical_nesting > 0; }

void rtos_simulate_interrupt(uint32_t irq_num) {
    (void)irq_num;
    rtos_tick();
}

static void ready_list_insert(tcb_t *task) {
    if (!task) return;
    uint8_t prio = task->priority;
    task->next = NULL;
    task->prev = NULL;

    if (!ready_lists[prio]) {
        ready_lists[prio] = task;
        task->next = task;
        task->prev = task;
    } else {
        tcb_t *head = ready_lists[prio];
        tcb_t *tail = head->prev;
        tail->next = task;
        task->prev = tail;
        task->next = head;
        head->prev = task;
    }
}

static void ready_list_remove(tcb_t *task) {
    if (!task) return;
    uint8_t prio = task->priority;

    if (!ready_lists[prio]) return;
    if (task->next == task) {
        if (ready_lists[prio] == task) ready_lists[prio] = NULL;
        task->next = NULL;
        task->prev = NULL;
        return;
    }

    task->prev->next = task->next;
    task->next->prev = task->prev;
    if (ready_lists[prio] == task) ready_lists[prio] = task->next;
    task->next = NULL;
    task->prev = NULL;
}

/* BUG 4: searches from LOW priority upward — always returns idle task instead of highest-priority task */
static tcb_t *ready_list_highest(void) {
    for (int p = 0; p < RTOS_MAX_PRIORITIES; p++) {
        if (ready_lists[p]) return ready_lists[p];
    }
    return NULL;
}

static void delayed_list_insert(tcb_t *task, uint32_t wake_tick) {
    task->tick_count = wake_tick;
    task->next = NULL;
    task->prev = NULL;

    if (!delayed_list || wake_tick <= delayed_list->tick_count) {
        task->next   = delayed_list;
        delayed_list = task;
        return;
    }
    tcb_t *cur = delayed_list;
    while (cur->next && cur->next->tick_count <= wake_tick)
        cur = cur->next;
    task->next = cur->next;
    cur->next  = task;
}

static void delayed_list_remove(tcb_t *task) {
    if (!delayed_list) return;
    if (delayed_list == task) { delayed_list = task->next; task->next = NULL; return; }
    tcb_t *cur = delayed_list;
    while (cur->next && cur->next != task) cur = cur->next;
    if (cur->next == task) { cur->next = task->next; task->next = NULL; }
}

static void check_delayed_tasks(void) {
    while (delayed_list && delayed_list->tick_count <= tick_count) {
        tcb_t *task  = delayed_list;
        delayed_list = task->next;
        task->next   = NULL;
        task->state  = TASK_READY;
        ready_list_insert(task);
    }
}

static void idle_task_func(void *arg) {
    (void)arg;
    while (1) {
        idle_tcb.run_count++;
    }
}
