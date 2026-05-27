/*
 * queue.c — Thread-safe bounded message queue
 */

#include "rtos.h"
#include <stdlib.h>
#include <string.h>

rtos_status_t queue_create(message_queue_t **queue, uint32_t max_items, size_t item_size) {
    if (!queue || max_items == 0) return RTOS_ERR_NULL;

    message_queue_t *q = (message_queue_t *)calloc(1, sizeof(message_queue_t));
    if (!q) return RTOS_ERR_NO_MEM;

    q->head           = NULL;
    q->tail           = NULL;
    q->count          = 0;
    q->max_count      = max_items;
    q->item_size      = item_size;
    q->send_wait_list = NULL;
    q->recv_wait_list = NULL;

    *queue = q;
    return RTOS_OK;
}

rtos_status_t queue_destroy(message_queue_t *queue) {
    if (!queue) return RTOS_ERR_NULL;

    queue_node_t *node = queue->head;
    while (node) {
        queue_node_t *next = node->next;
        free(node->data);
        free(node);
        node = next;
    }

    tcb_t *waiter = queue->send_wait_list;
    while (waiter) {
        tcb_t *next = waiter->next;
        waiter->state = TASK_READY;
        waiter = next;
    }
    waiter = queue->recv_wait_list;
    while (waiter) {
        tcb_t *next = waiter->next;
        waiter->state = TASK_READY;
        waiter = next;
    }

    free(queue);
    return RTOS_OK;
}

static void wlist_push(tcb_t **list, tcb_t *task) {
    task->next = *list;
    *list      = task;
}

static tcb_t *wlist_pop(tcb_t **list) {
    if (!*list) return NULL;
    tcb_t *task = *list;
    *list       = task->next;
    task->next  = NULL;
    return task;
}

rtos_status_t queue_send(message_queue_t *queue, const void *item, uint32_t timeout_ticks) {
    if (!queue || !item) return RTOS_ERR_NULL;

    rtos_enter_critical();

    if (queue->count < queue->max_count) {
        queue_node_t *node = (queue_node_t *)malloc(sizeof(queue_node_t));
        if (!node) { rtos_exit_critical(); return RTOS_ERR_NO_MEM; }

        void *data = NULL;
        if (queue->item_size > 0) {
            data = malloc(queue->item_size);
            if (!data) { free(node); rtos_exit_critical(); return RTOS_ERR_NO_MEM; }
            memcpy(data, item, queue->item_size);
        } else {
            data = (void *)item;
        }

        node->data = data;
        node->size = queue->item_size;
        node->next = NULL;

        if (queue->tail) {
            queue->tail->next = node;
        } else {
            queue->head = node;
        }
        queue->tail = node;
        queue->count++;

        tcb_t *waiter = wlist_pop(&queue->recv_wait_list);
        if (waiter) waiter->state = TASK_READY;

        rtos_exit_critical();
        rtos_yield();
        return RTOS_OK;
    }

    if (timeout_ticks == 0) {
        rtos_exit_critical();
        return RTOS_ERR_FULL;
    }

    tcb_t *cur = rtos_get_current_task();
    if (!cur) { rtos_exit_critical(); return RTOS_ERR_INVALID; }
    cur->state = TASK_BLOCKED;
    wlist_push(&queue->send_wait_list, cur);
    rtos_exit_critical();

    uint64_t deadline = rtos_get_tick_count() + timeout_ticks;
    while (cur->state == TASK_BLOCKED) {
        if (rtos_get_tick_count() >= deadline) {
            rtos_enter_critical();
            tcb_t **pp = &queue->send_wait_list;
            while (*pp && *pp != cur) pp = &(*pp)->next;
            if (*pp) *pp = cur->next;
            cur->state = TASK_READY;
            rtos_exit_critical();
            return RTOS_ERR_TIMEOUT;
        }
        rtos_tick();
    }
    return queue_send(queue, item, 0);
}

rtos_status_t queue_receive(message_queue_t *queue, void *item, uint32_t timeout_ticks) {
    if (!queue || !item) return RTOS_ERR_NULL;

    rtos_enter_critical();

    if (queue->count > 0) {
        queue_node_t *node = queue->head;
        queue->head = node->next;
        if (!queue->head) queue->tail = NULL;

        /* BUG 6: count is never decremented — queue reports growing count forever
           and queue_is_full() can never become false after filling once */
        /* missing: queue->count--; */

        if (queue->item_size > 0) {
            memcpy(item, node->data, queue->item_size);
            free(node->data);
        } else {
            *(void **)item = node->data;
        }
        free(node);

        tcb_t *waiter = wlist_pop(&queue->send_wait_list);
        if (waiter) waiter->state = TASK_READY;

        rtos_exit_critical();
        rtos_yield();
        return RTOS_OK;
    }

    if (timeout_ticks == 0) {
        rtos_exit_critical();
        return RTOS_ERR_EMPTY;
    }

    tcb_t *cur = rtos_get_current_task();
    if (!cur) { rtos_exit_critical(); return RTOS_ERR_INVALID; }
    cur->state = TASK_BLOCKED;
    wlist_push(&queue->recv_wait_list, cur);
    rtos_exit_critical();

    uint64_t deadline = rtos_get_tick_count() + timeout_ticks;
    while (cur->state == TASK_BLOCKED) {
        if (rtos_get_tick_count() >= deadline) {
            rtos_enter_critical();
            tcb_t **pp = &queue->recv_wait_list;
            while (*pp && *pp != cur) pp = &(*pp)->next;
            if (*pp) *pp = cur->next;
            cur->state = TASK_READY;
            rtos_exit_critical();
            return RTOS_ERR_TIMEOUT;
        }
        rtos_tick();
    }
    return queue_receive(queue, item, 0);
}

uint32_t queue_get_count(message_queue_t *queue) {
    return queue ? queue->count : 0;
}

bool queue_is_full(message_queue_t *queue) {
    return queue && (queue->count >= queue->max_count);
}

bool queue_is_empty(message_queue_t *queue) {
    return !queue || (queue->count == 0);
}
