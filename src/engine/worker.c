#if !defined(_WIN32) && !defined(__APPLE__) && !defined(_POSIX_C_SOURCE)
  #define _POSIX_C_SOURCE 200809L
#endif
#include "worker.h"
#include <stdlib.h>
#include <string.h>

#define VYOM_WORKER_COUNT 4
#define VYOM_QUEUE_CAP    64
#define VYOM_STACK_BYTES  (256 * 1024) // 256 KB per worker (vs 8 MB glibc default)

typedef struct {
    vyom_worker_fn fn;
    void          *arg;
} worker_job_t;

static worker_job_t g_queue[VYOM_QUEUE_CAP];
static int          g_head = 0;
static int          g_tail = 0;
static int          g_count = 0;
static bool         g_started = false;
static bool         g_stopping = false;

#ifdef _WIN32
  #define WIN32_LEAN_AND_MEAN
  #include <windows.h>
  static CRITICAL_SECTION   g_lock;
  static CONDITION_VARIABLE g_cond;
  static HANDLE             g_threads[VYOM_WORKER_COUNT];
  static INIT_ONCE          g_init_once = INIT_ONCE_STATIC_INIT;

  static DWORD WINAPI worker_loop(LPVOID lp)
  {
      (void)lp;
      for (;;)
      {
          EnterCriticalSection(&g_lock);
          while (g_count == 0 && !g_stopping)
              SleepConditionVariableCS(&g_cond, &g_lock, INFINITE);
          if (g_stopping && g_count == 0)
          {
              LeaveCriticalSection(&g_lock);
              break;
          }
          worker_job_t job = g_queue[g_head];
          g_head = (g_head + 1) % VYOM_QUEUE_CAP;
          g_count--;
          LeaveCriticalSection(&g_lock);
          if (job.fn) job.fn(job.arg);
      }
      return 0;
  }

  static BOOL CALLBACK init_pool_once(PINIT_ONCE once, PVOID param, PVOID *ctx)
  {
      (void)once; (void)param; (void)ctx;
      InitializeCriticalSection(&g_lock);
      InitializeConditionVariable(&g_cond);
      g_stopping = false;
      for (int i = 0; i < VYOM_WORKER_COUNT; i++)
      {
          g_threads[i] = CreateThread(NULL, VYOM_STACK_BYTES, worker_loop, NULL, 0, NULL);
      }
      g_started = true;
      return TRUE;
  }

  static void ensure_started(void)
  {
      if (!g_started) InitOnceExecuteOnce(&g_init_once, init_pool_once, NULL, NULL);
  }

  void worker_submit(vyom_worker_fn fn, void *arg)
  {
      if (!fn) return;
      ensure_started();
      EnterCriticalSection(&g_lock);
      if (g_count < VYOM_QUEUE_CAP && !g_stopping)
      {
          g_queue[g_tail] = (worker_job_t){ fn, arg };
          g_tail = (g_tail + 1) % VYOM_QUEUE_CAP;
          g_count++;
          WakeConditionVariable(&g_cond);
          LeaveCriticalSection(&g_lock);
          return;
      }
      LeaveCriticalSection(&g_lock);
      fn(arg);
  }

  void worker_shutdown(void)
  {
      if (!g_started) return;
      EnterCriticalSection(&g_lock);
      g_stopping = true;
      WakeAllConditionVariable(&g_cond);
      LeaveCriticalSection(&g_lock);
      WaitForMultipleObjects(VYOM_WORKER_COUNT, g_threads, TRUE, INFINITE);
      for (int i = 0; i < VYOM_WORKER_COUNT; i++)
      {
          if (g_threads[i]) { CloseHandle(g_threads[i]); g_threads[i] = NULL; }
      }
      DeleteCriticalSection(&g_lock);
      g_started = false;
      g_stopping = false;
      g_head = g_tail = g_count = 0;
      g_init_once = (INIT_ONCE)INIT_ONCE_STATIC_INIT;
  }
#else
  #include <pthread.h>
  static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
  static pthread_cond_t  g_cond = PTHREAD_COND_INITIALIZER;
  static pthread_t       g_threads[VYOM_WORKER_COUNT];

  static void* worker_loop(void *unused)
  {
      (void)unused;
      for (;;)
      {
          pthread_mutex_lock(&g_lock);
          while (g_count == 0 && !g_stopping)
              pthread_cond_wait(&g_cond, &g_lock);
          if (g_stopping && g_count == 0)
          {
              pthread_mutex_unlock(&g_lock);
              break;
          }
          worker_job_t job = g_queue[g_head];
          g_head = (g_head + 1) % VYOM_QUEUE_CAP;
          g_count--;
          pthread_mutex_unlock(&g_lock);
          if (job.fn) job.fn(job.arg);
      }
      return NULL;
  }

  static void ensure_started_locked(void)
  {
      if (g_started) return;
      g_stopping = false;
      pthread_attr_t attr;
      pthread_attr_init(&attr);
      pthread_attr_setstacksize(&attr, VYOM_STACK_BYTES);
      for (int i = 0; i < VYOM_WORKER_COUNT; i++)
      {
          pthread_create(&g_threads[i], &attr, worker_loop, NULL);
      }
      pthread_attr_destroy(&attr);
      g_started = true;
  }

  void worker_submit(vyom_worker_fn fn, void *arg)
  {
      if (!fn) return;
      pthread_mutex_lock(&g_lock);
      ensure_started_locked();
      if (g_count < VYOM_QUEUE_CAP && !g_stopping)
      {
          g_queue[g_tail] = (worker_job_t){ fn, arg };
          g_tail = (g_tail + 1) % VYOM_QUEUE_CAP;
          g_count++;
          pthread_cond_signal(&g_cond);
          pthread_mutex_unlock(&g_lock);
          return;
      }
      pthread_mutex_unlock(&g_lock);
      fn(arg);
  }

  void worker_shutdown(void)
  {
      pthread_mutex_lock(&g_lock);
      if (!g_started)
      {
          pthread_mutex_unlock(&g_lock);
          return;
      }
      g_stopping = true;
      pthread_cond_broadcast(&g_cond);
      pthread_mutex_unlock(&g_lock);

      for (int i = 0; i < VYOM_WORKER_COUNT; i++)
      {
          pthread_join(g_threads[i], NULL);
      }
      pthread_mutex_lock(&g_lock);
      g_started = false;
      g_stopping = false;
      g_head = g_tail = g_count = 0;
      pthread_mutex_unlock(&g_lock);
  }
#endif
