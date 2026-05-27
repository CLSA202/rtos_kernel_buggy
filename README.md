# Real-Time Operating System (RTOS) Kernel

A preemptive, priority-based RTOS kernel implemented in C for ARM microcontrollers, with a simulation shim for host-machine testing and automated evaluation.

---

## Features

- **Preemptive Scheduler** — Priority-based with round-robin at equal priorities
- **32 Task Slots** — 16 priority levels (0 = idle, 15 = highest)
- **Priority Inheritance** — Prevents priority inversion on mutexes
- **Counting Semaphores & Mutexes** — With timeout support
- **Message Queues** — Bounded FIFO, deep-copy, blocked sender/receiver wakeup
- **Interrupt Simulation** — `rtos_simulate_interrupt()` for host testing
- **Critical Sections** — Nestable `rtos_enter_critical()` / `rtos_exit_critical()`

---

## Directory Structure

```
rtos_kernel/
├── include/
│   └── rtos.h          # Full public API
├── src/
│   ├── scheduler.c     # TCB, ready lists, tick, delay, task lifecycle
│   ├── semaphore.c     # Counting semaphores, mutexes, priority inheritance
│   └── queue.c         # Bounded message queues
├── tests/
│   └── test_harness.c  # Self-contained test suite (no hardware needed)
├── Makefile
└── README.md
```

---

## Build & Run

### Requirements
- GCC (or any C11-compatible compiler)
- GNU Make

### Build

```bash
make
```

### Run Tests

```bash
make test
# or directly:
./rtos_test
```

Expected output:
```
=== RTOS Kernel Test Suite ===
[scheduler] init... OK
[scheduler] task_create... OK
...
=== Results: 19/19 passed ===
```

---

## API Reference

### Scheduler
```c
rtos_status_t rtos_init(void);
rtos_status_t rtos_start(void);
void          rtos_tick(void);
void          rtos_yield(void);
uint64_t      rtos_get_tick_count(void);
tcb_t        *rtos_get_current_task(void);
```

### Tasks
```c
rtos_status_t task_create(task_handle_t *handle, const char *name,
                           task_func_t func, void *arg,
                           uint8_t priority, size_t stack_size);
rtos_status_t task_delete(task_handle_t handle);
rtos_status_t task_suspend(task_handle_t handle);
rtos_status_t task_resume(task_handle_t handle);
rtos_status_t task_delay(uint32_t ticks);
rtos_status_t task_set_priority(task_handle_t handle, uint8_t priority);
```

### Semaphores & Mutexes
```c
rtos_status_t semaphore_create(semaphore_t **sem, int32_t initial, int32_t max);
rtos_status_t mutex_create(semaphore_t **mutex);
rtos_status_t semaphore_take(semaphore_t *sem, uint32_t timeout_ticks);
rtos_status_t semaphore_give(semaphore_t *sem);
```

### Message Queues
```c
rtos_status_t queue_create(message_queue_t **queue, uint32_t max_items, size_t item_size);
rtos_status_t queue_send(message_queue_t *queue, const void *item, uint32_t timeout_ticks);
rtos_status_t queue_receive(message_queue_t *queue, void *item, uint32_t timeout_ticks);
```

---

## Simulation vs Hardware

All public APIs are hardware-agnostic. On bare metal you would:
1. Wire `rtos_tick()` to a SysTick ISR
2. Replace `rtos_start()` with a real context-switch using ARM `PendSV`
3. Use `rtos_enter_critical()` / `rtos_exit_critical()` to mask interrupts via `PRIMASK`

The simulation shim in `test_harness.c` drives the scheduler entirely from `main()`, making it fully evaluator-compatible without a microcontroller.

---

## Environment Variables

| Variable         | Default | Description                        |
|------------------|---------|------------------------------------|
| `RTOS_TICK_RATE` | `1000`  | Ticks per second (simulation mode) |
| `RTOS_LOG_LEVEL` | `0`     | Verbosity: 0=off, 1=info, 2=debug  |
