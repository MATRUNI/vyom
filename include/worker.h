#ifndef VYOM_WORKER_H
#define VYOM_WORKER_H

#include <stdbool.h>

typedef void (*vyom_worker_fn)(void *arg);

// Submit a job to the 4-thread C11 worker pool (256 KB stack per worker, 64-slot static ring buffer).
// Runs `fn(arg)` on a background worker thread; falls back to running inline if queue is full.
void worker_submit(vyom_worker_fn fn, void *arg);

// Gracefully drains queued jobs and joins all worker threads (called on shutdown / tests).
void worker_shutdown(void);

#endif
