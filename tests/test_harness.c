/*
 * test_harness.c — Public test entry points for automated evaluation
 *
 * The evaluator injects this harness and calls each test_* function
 * independently. No microcontroller or hardware is required.
 *
 * Build: gcc -Wall -Wextra -I include src/scheduler.c src/semaphore.c src/queue.c tests/test_harness.c -o rtos_test
 * Run  : ./rtos_test
 */

#include "rtos.h"
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include <stdlib.h>

/* =====================================================================
 * Helpers
 * ===================================================================== */
static int tests_run    = 0;
static int tests_passed = 0;
static int tests_failed = 0;

#define ASSERT_EQ(a, b) do {                                        \
    tests_run++;                                                     \
    if ((a) == (b)) {                                               \
        tests_passed++;                                             \
    } else {                                                        \
        tests_failed++;                                             \
        fprintf(stderr, "FAIL %s:%d — expected %d got %d\n",       \
                __FILE__, __LINE__, (int)(b), (int)(a));           \
    }                                                               \
} while(0)

#define ASSERT_NE(a, b) do {                                        \
    tests_run++;                                                     \
    if ((a) != (b)) {                                               \
        tests_passed++;                                             \
    } else {                                                        \
        tests_failed++;                                             \
        fprintf(stderr, "FAIL %s:%d — expected != %d\n",           \
                __FILE__, __LINE__, (int)(b));                      \
    }                                                               \
} while(0)

#define ASSERT_TRUE(x) ASSERT_EQ(!!(x), 1)

/* =====================================================================
 * Dummy task functions
 * ===================================================================== */
static void noop_task(void *arg) { (void)arg; }

/* =====================================================================
 * SCHEDULER TESTS
 * ===================================================================== */

/* Test: kernel initialises cleanly */
void test_scheduler_init(void) {
    printf("[scheduler] init... ");
    rtos_status_t rc = rtos_init();
    ASSERT_EQ(rc, RTOS_OK);
    ASSERT_EQ(rtos_get_tick_count(), 0ULL);
    printf("OK\n");
}

/* Test: task creation returns valid handle */
void test_task_create(void) {
    printf("[scheduler] task_create... ");
    rtos_init();
    task_handle_t h = 0;
    rtos_status_t rc = task_create(&h, "worker", noop_task, NULL, 5, 0);
    ASSERT_EQ(rc, RTOS_OK);
    ASSERT_NE(h, 0);
    printf("OK\n");
}

/* Test: tick counter increments */
void test_tick_increment(void) {
    printf("[scheduler] tick_increment... ");
    rtos_init();
    for (int i = 0; i < 10; i++) rtos_tick();
    ASSERT_EQ(rtos_get_tick_count(), 10ULL);
    printf("OK\n");
}

/* Test: task priority set/get round-trip */
void test_task_priority(void) {
    printf("[scheduler] task_priority... ");
    rtos_init();
    task_handle_t h = 0;
    task_create(&h, "t", noop_task, NULL, 3, 0);
    uint8_t prio = 0;
    rtos_status_t rc = task_get_priority(h, &prio);
    ASSERT_EQ(rc, RTOS_OK);
    ASSERT_EQ(prio, 3);
    task_set_priority(h, 7);
    task_get_priority(h, &prio);
    ASSERT_EQ(prio, 7);
    printf("OK\n");
}

/* Test: task suspend/resume changes state */
void test_task_suspend_resume(void) {
    printf("[scheduler] suspend/resume... ");
    rtos_init();
    task_handle_t h = 0;
    task_create(&h, "t", noop_task, NULL, 2, 0);
    ASSERT_EQ(task_get_state(h), TASK_READY);
    task_suspend(h);
    ASSERT_EQ(task_get_state(h), TASK_SUSPENDED);
    task_resume(h);
    ASSERT_EQ(task_get_state(h), TASK_READY);
    printf("OK\n");
}

/* Test: task delete removes the task */
void test_task_delete(void) {
    printf("[scheduler] task_delete... ");
    rtos_init();
    task_handle_t h = 0;
    task_create(&h, "t", noop_task, NULL, 2, 0);
    rtos_status_t rc = task_delete(h);
    ASSERT_EQ(rc, RTOS_OK);
    ASSERT_EQ(task_get_state(h), TASK_DELETED);
    printf("OK\n");
}

/* Test: preemption — higher priority task should be current */
void test_preemption(void) {
    printf("[scheduler] preemption... ");
    rtos_init();
    task_handle_t h_lo = 0, h_hi = 0;
    task_create(&h_lo, "lo", noop_task, NULL, 2, 0);
    task_create(&h_hi, "hi", noop_task, NULL, 8, 0);
    tcb_t *cur = rtos_get_current_task();
    /* After creating high-priority task it should have preempted */
    ASSERT_TRUE(cur == NULL || cur->priority >= 8);
    printf("OK\n");
}

/* =====================================================================
 * SEMAPHORE TESTS
 * ===================================================================== */

/* Test: counting semaphore take/give */
void test_semaphore_take_give(void) {
    printf("[semaphore] take/give... ");
    rtos_init();
    semaphore_t *sem = NULL;
    ASSERT_EQ(semaphore_create(&sem, 3, 3), RTOS_OK);
    ASSERT_EQ(semaphore_get_count(sem), 3);
    ASSERT_EQ(semaphore_take(sem, 0), RTOS_OK);
    ASSERT_EQ(semaphore_get_count(sem), 2);
    ASSERT_EQ(semaphore_take(sem, 0), RTOS_OK);
    ASSERT_EQ(semaphore_take(sem, 0), RTOS_OK);
    ASSERT_EQ(semaphore_get_count(sem), 0);
    /* Exhausted — no timeout */
    ASSERT_EQ(semaphore_take(sem, 0), RTOS_ERR_TIMEOUT);
    ASSERT_EQ(semaphore_give(sem), RTOS_OK);
    ASSERT_EQ(semaphore_get_count(sem), 1);
    semaphore_destroy(sem);
    printf("OK\n");
}

/* Test: binary semaphore (mutex) create */
void test_mutex_create(void) {
    printf("[semaphore] mutex_create... ");
    rtos_init();
    semaphore_t *m = NULL;
    ASSERT_EQ(mutex_create(&m), RTOS_OK);
    ASSERT_EQ(m->is_mutex, true);
    ASSERT_EQ(semaphore_get_count(m), 1);
    semaphore_destroy(m);
    printf("OK\n");
}

/* Test: overflow protection — give beyond max */
void test_semaphore_overflow(void) {
    printf("[semaphore] overflow... ");
    rtos_init();
    semaphore_t *sem = NULL;
    semaphore_create(&sem, 2, 2);
    ASSERT_EQ(semaphore_give(sem), RTOS_ERR_FULL);
    semaphore_destroy(sem);
    printf("OK\n");
}

/* Test: semaphore invalid args */
void test_semaphore_null(void) {
    printf("[semaphore] null args... ");
    ASSERT_EQ(semaphore_take(NULL, 0), RTOS_ERR_NULL);
    ASSERT_EQ(semaphore_give(NULL),    RTOS_ERR_NULL);
    printf("OK\n");
}

/* =====================================================================
 * MESSAGE QUEUE TESTS
 * ===================================================================== */

/* Test: basic send/receive */
void test_queue_send_receive(void) {
    printf("[queue] send/receive... ");
    rtos_init();
    message_queue_t *q = NULL;
    ASSERT_EQ(queue_create(&q, 8, sizeof(int)), RTOS_OK);

    int val = 42;
    ASSERT_EQ(queue_send(q, &val, 0), RTOS_OK);
    ASSERT_EQ(queue_get_count(q), 1u);

    int out = 0;
    ASSERT_EQ(queue_receive(q, &out, 0), RTOS_OK);
    ASSERT_EQ(out, 42);
    ASSERT_EQ(queue_get_count(q), 0u);
    queue_destroy(q);
    printf("OK\n");
}

/* Test: FIFO ordering */
void test_queue_fifo_order(void) {
    printf("[queue] FIFO order... ");
    rtos_init();
    message_queue_t *q = NULL;
    queue_create(&q, 10, sizeof(int));

    for (int i = 0; i < 5; i++) queue_send(q, &i, 0);

    for (int i = 0; i < 5; i++) {
        int out = -1;
        queue_receive(q, &out, 0);
        ASSERT_EQ(out, i);
    }
    queue_destroy(q);
    printf("OK\n");
}

/* Test: receive from empty with zero timeout */
void test_queue_receive_empty(void) {
    printf("[queue] receive empty... ");
    rtos_init();
    message_queue_t *q = NULL;
    queue_create(&q, 4, sizeof(int));
    int out = 0;
    ASSERT_EQ(queue_receive(q, &out, 0), RTOS_ERR_EMPTY);
    queue_destroy(q);
    printf("OK\n");
}

/* Test: send to full with zero timeout */
void test_queue_send_full(void) {
    printf("[queue] send full... ");
    rtos_init();
    message_queue_t *q = NULL;
    queue_create(&q, 2, sizeof(int));
    int v = 1;
    queue_send(q, &v, 0);
    queue_send(q, &v, 0);
    ASSERT_EQ(queue_send(q, &v, 0), RTOS_ERR_FULL);
    ASSERT_TRUE(queue_is_full(q));
    queue_destroy(q);
    printf("OK\n");
}

/* Test: queue empty/full predicates */
void test_queue_predicates(void) {
    printf("[queue] predicates... ");
    rtos_init();
    message_queue_t *q = NULL;
    queue_create(&q, 1, sizeof(int));
    ASSERT_TRUE(queue_is_empty(q));
    ASSERT_TRUE(!queue_is_full(q));
    int v = 7;
    queue_send(q, &v, 0);
    ASSERT_TRUE(!queue_is_empty(q));
    ASSERT_TRUE(queue_is_full(q));
    queue_destroy(q);
    printf("OK\n");
}

/* Test: null pointer safety */
void test_queue_null(void) {
    printf("[queue] null args... ");
    ASSERT_EQ(queue_send(NULL, NULL, 0),    RTOS_ERR_NULL);
    ASSERT_EQ(queue_receive(NULL, NULL, 0), RTOS_ERR_NULL);
    printf("OK\n");
}

/* =====================================================================
 * CRITICAL SECTION TESTS
 * ===================================================================== */

void test_critical_section(void) {
    printf("[critical] nesting... ");
    rtos_init();
    ASSERT_TRUE(!rtos_in_critical());
    rtos_enter_critical();
    ASSERT_TRUE(rtos_in_critical());
    rtos_enter_critical();
    rtos_exit_critical();
    ASSERT_TRUE(rtos_in_critical());
    rtos_exit_critical();
    ASSERT_TRUE(!rtos_in_critical());
    printf("OK\n");
}

/* =====================================================================
 * Main
 * ===================================================================== */
int main(void) {
    printf("=== RTOS Kernel Test Suite ===\n\n");

    /* Scheduler */
    test_scheduler_init();
    test_task_create();
    test_tick_increment();
    test_task_priority();
    test_task_suspend_resume();
    test_task_delete();
    test_preemption();

    /* Semaphore */
    test_semaphore_take_give();
    test_mutex_create();
    test_semaphore_overflow();
    test_semaphore_null();

    /* Queue */
    test_queue_send_receive();
    test_queue_fifo_order();
    test_queue_receive_empty();
    test_queue_send_full();
    test_queue_predicates();
    test_queue_null();

    /* Critical section */
    test_critical_section();

    printf("\n=== Results: %d/%d passed", tests_passed, tests_run);
    if (tests_failed)
        printf(", %d FAILED", tests_failed);
    printf(" ===\n");

    return tests_failed ? 1 : 0;
}
