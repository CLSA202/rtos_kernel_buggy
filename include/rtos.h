#ifndef RTOS_H
#define RTOS_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/* =====================================================================
 * RTOS Configuration
 * ===================================================================== */
#define RTOS_MAX_TASKS          32
#define RTOS_MAX_PRIORITIES     16
#define RTOS_IDLE_PRIORITY      0
#define RTOS_DEFAULT_STACK_SIZE 4096
#define RTOS_TICK_RATE_HZ       1000
#define RTOS_MAX_SEMAPHORES     64
#define RTOS_MAX_QUEUES         32
#define RTOS_MAX_TASK_NAME_LEN  32

/* =====================================================================
 * Return Codes
 * ===================================================================== */
typedef enum {
    RTOS_OK              = 0,
    RTOS_ERR_NULL        = -1,
    RTOS_ERR_NO_MEM      = -2,
    RTOS_ERR_TIMEOUT     = -3,
    RTOS_ERR_BUSY        = -4,
    RTOS_ERR_INVALID     = -5,
    RTOS_ERR_FULL        = -6,
    RTOS_ERR_EMPTY       = -7,
    RTOS_ERR_DEADLOCK    = -8,
    RTOS_ERR_MAX_TASKS   = -9,
    RTOS_ERR_NOT_FOUND   = -10,
} rtos_status_t;

/* =====================================================================
 * Task States
 * ===================================================================== */
typedef enum {
    TASK_READY      = 0,
    TASK_RUNNING    = 1,
    TASK_BLOCKED    = 2,
    TASK_SUSPENDED  = 3,
    TASK_DELETED    = 4,
} task_state_t;

/* =====================================================================
 * Task Handle & Function Type
 * ===================================================================== */
typedef uint32_t task_handle_t;
typedef void (*task_func_t)(void *arg);

/* =====================================================================
 * Task Control Block (TCB)
 * ===================================================================== */
typedef struct tcb {
    task_handle_t   handle;
    char            name[RTOS_MAX_TASK_NAME_LEN];
    task_state_t    state;
    uint8_t         priority;
    uint8_t         base_priority;       /* for priority inheritance */
    uint32_t        tick_count;          /* wake tick for blocked tasks */

    /* Stack */
    uint8_t        *stack_base;
    size_t          stack_size;
    uint8_t        *stack_ptr;           /* simulated SP */

    /* Function */
    task_func_t     func;
    void           *arg;

    /* Scheduling lists */
    struct tcb     *next;
    struct tcb     *prev;

    /* Stats */
    uint64_t        run_count;
    uint64_t        total_ticks;
} tcb_t;

/* =====================================================================
 * Semaphore
 * ===================================================================== */
typedef struct semaphore {
    int32_t         count;
    int32_t         max_count;
    tcb_t          *wait_list;           /* tasks waiting on this sem */
    tcb_t          *owner;              /* for mutex (binary sem) */
    bool            is_mutex;
} semaphore_t;

/* =====================================================================
 * Message Queue Node
 * ===================================================================== */
typedef struct queue_node {
    void               *data;
    size_t              size;
    struct queue_node  *next;
} queue_node_t;

/* =====================================================================
 * Message Queue
 * ===================================================================== */
typedef struct {
    queue_node_t   *head;
    queue_node_t   *tail;
    uint32_t        count;
    uint32_t        max_count;
    size_t          item_size;
    tcb_t          *send_wait_list;
    tcb_t          *recv_wait_list;
} message_queue_t;

/* =====================================================================
 * Scheduler API
 * ===================================================================== */
rtos_status_t   rtos_init(void);
rtos_status_t   rtos_start(void);
void            rtos_tick(void);
void            rtos_yield(void);
uint64_t        rtos_get_tick_count(void);
tcb_t          *rtos_get_current_task(void);

/* =====================================================================
 * Task API
 * ===================================================================== */
rtos_status_t   task_create(task_handle_t *handle,
                             const char    *name,
                             task_func_t    func,
                             void          *arg,
                             uint8_t        priority,
                             size_t         stack_size);

rtos_status_t   task_delete(task_handle_t handle);
rtos_status_t   task_suspend(task_handle_t handle);
rtos_status_t   task_resume(task_handle_t handle);
rtos_status_t   task_set_priority(task_handle_t handle, uint8_t priority);
rtos_status_t   task_get_priority(task_handle_t handle, uint8_t *priority);
rtos_status_t   task_delay(uint32_t ticks);
task_state_t    task_get_state(task_handle_t handle);
tcb_t          *task_get_tcb(task_handle_t handle);

/* =====================================================================
 * Semaphore API
 * ===================================================================== */
rtos_status_t   semaphore_create(semaphore_t **sem, int32_t initial, int32_t max);
rtos_status_t   mutex_create(semaphore_t **mutex);
rtos_status_t   semaphore_destroy(semaphore_t *sem);
rtos_status_t   semaphore_take(semaphore_t *sem, uint32_t timeout_ticks);
rtos_status_t   semaphore_give(semaphore_t *sem);
int32_t         semaphore_get_count(semaphore_t *sem);

/* =====================================================================
 * Message Queue API
 * ===================================================================== */
rtos_status_t   queue_create(message_queue_t **queue, uint32_t max_items, size_t item_size);
rtos_status_t   queue_destroy(message_queue_t *queue);
rtos_status_t   queue_send(message_queue_t *queue, const void *item, uint32_t timeout_ticks);
rtos_status_t   queue_receive(message_queue_t *queue, void *item, uint32_t timeout_ticks);
uint32_t        queue_get_count(message_queue_t *queue);
bool            queue_is_full(message_queue_t *queue);
bool            queue_is_empty(message_queue_t *queue);

/* =====================================================================
 * Interrupt Simulation API
 * ===================================================================== */
void            rtos_enter_critical(void);
void            rtos_exit_critical(void);
bool            rtos_in_critical(void);
void            rtos_simulate_interrupt(uint32_t irq_num);

#endif /* RTOS_H */
