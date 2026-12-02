/*
 * kernel.h — cekirdek fonksiyonlarinin C prototipleri (hepsi src/kernel/ altinda assembly)
 *
 * Buradaki yapilar assembly tarafindaki ofsetlerle (kernel_layout.h) ayni
 * olmak zorundadir; _Static_assert'ler kaymayi derleme zamaninda yakalar.
 */
#ifndef KERNEL_H
#define KERNEL_H

#include <stddef.h>
#include <stdint.h>
#include "kernel_layout.h"

/* ---- gorev kontrol blogu (yalnizca OKUMAK icin: ps, top, ktest) ---- */
typedef struct {
    uint32_t    sp;             /* kayitli yigin isaretcisi */
    uint8_t     state;          /* TASK_* */
    uint8_t     prio;           /* OS_PRIO_* */
    uint8_t     id;
    uint8_t     slice;
    uint32_t    wake;           /* kalan uyku / zaman asimi (tick) */
    uint32_t    wait;           /* beklenen nesnenin adresi */
    uint32_t    msg;            /* uyanma nedeni */
    uint32_t    stack_lo;
    uint32_t    stack_size;
    const char *name;
} os_tcb_t;

_Static_assert(offsetof(os_tcb_t, sp)         == TCB_SP,         "TCB_SP");
_Static_assert(offsetof(os_tcb_t, state)      == TCB_STATE,      "TCB_STATE");
_Static_assert(offsetof(os_tcb_t, prio)       == TCB_PRIO,       "TCB_PRIO");
_Static_assert(offsetof(os_tcb_t, id)         == TCB_ID,         "TCB_ID");
_Static_assert(offsetof(os_tcb_t, slice)      == TCB_SLICE,      "TCB_SLICE");
_Static_assert(offsetof(os_tcb_t, wake)       == TCB_WAKE,       "TCB_WAKE");
_Static_assert(offsetof(os_tcb_t, wait)       == TCB_WAIT,       "TCB_WAIT");
_Static_assert(offsetof(os_tcb_t, msg)        == TCB_MSG,        "TCB_MSG");
_Static_assert(offsetof(os_tcb_t, stack_lo)   == TCB_STACK_LO,   "TCB_STACK_LO");
_Static_assert(offsetof(os_tcb_t, stack_size) == TCB_STACK_SIZE, "TCB_STACK_SIZE");
_Static_assert(offsetof(os_tcb_t, name)       == TCB_NAME,       "TCB_NAME");
_Static_assert(sizeof(os_tcb_t)               == TCB_SIZE,       "TCB_SIZE");

extern const volatile os_tcb_t  k_tasks[OS_MAX_TASKS];
extern const volatile uint32_t  k_stack_fault;  /* yigini tasan gorev + 1; 0 = yok */
extern const volatile uint32_t  k_task_ticks[OS_MAX_TASKS];     /* gorevin calisirken gecirdigi tick (ms) sayisi */

/* ---- senkronizasyon nesneleri ---- */
typedef struct { uint32_t owner; } os_mutex_t;                  /* 0 = serbest */
typedef struct { uint32_t count; uint32_t max; } os_sem_t;
typedef struct { uint32_t *buf; uint32_t cap; uint32_t head; uint32_t count; } os_queue_t;

_Static_assert(offsetof(os_sem_t, count)   == SEM_COUNT,   "SEM_COUNT");
_Static_assert(offsetof(os_sem_t, max)     == SEM_MAX,     "SEM_MAX");
_Static_assert(offsetof(os_queue_t, buf)   == QUEUE_BUF,   "QUEUE_BUF");
_Static_assert(offsetof(os_queue_t, cap)   == QUEUE_CAP,   "QUEUE_CAP");
_Static_assert(offsetof(os_queue_t, head)  == QUEUE_HEAD,  "QUEUE_HEAD");
_Static_assert(offsetof(os_queue_t, count) == QUEUE_COUNT, "QUEUE_COUNT");

/* Gorev yigini tanimlar: CCM RAM'de, sozcuk dizisi. */
#define OS_STACK_DEFINE(name, bytes) \
    static uint32_t name[(bytes) / 4] __attribute__((section(".ccm_bss." #name), aligned(8)))

typedef void (*os_task_fn)(void *arg);

/* ---- kernel/task.S ---- */
void     os_init(uint32_t core_hz);
int      os_task_create(os_task_fn entry, void *arg, uint32_t prio, const char *name,
                        uint32_t *stack, uint32_t stack_bytes);    /* gorev no ya da -1 */
                        /* prio | OS_TASK_USER: gorev ayricaliksiz baslar */
void     os_start(void) __attribute__((noreturn));
uint32_t os_task_stack_used(uint32_t id);
uint32_t os_current_id(void);

/* ---- kernel/svc.S ---- */
/* Tampon [addr, addr + len) gecerli bir bellek bolgesinin icinde mi (1 / 0).
 * need_write = 0: RAM, CCM ya da flash; 1: yalnizca RAM ya da CCM. */
int      k_user_range_ok(uint32_t addr, uint32_t len, uint32_t need_write);

/* ---- kernel/kmem.S ---- sabit bloklu ayirici: KMEM_BLOCKS adet KMEM_BLOCK_SIZE bayt */
void    *kmem_alloc(void);              /* blok adresi; yer yoksa 0. Icerik sifirlanmaz. */
int      kmem_free(void *block);        /* 0; gecersiz adres ya da zaten bos blok: -1 */
uint32_t kmem_free_count(void);         /* bos blok sayisi */

/* ---- kernel/time.S ---- */
void     os_sleep(uint32_t ms);
void     os_yield(void);
uint32_t os_uptime_ms(void);

/* ---- kernel/sync.S ---- (0 = basarili, -1 = basarisiz / zaman asimi) */
int  os_mutex_lock(os_mutex_t *m);
int  os_mutex_trylock(os_mutex_t *m);
int  os_mutex_unlock(os_mutex_t *m);
void os_sem_init(os_sem_t *s, uint32_t initial, uint32_t max);
int  os_sem_wait(os_sem_t *s, uint32_t timeout_ms);
int  os_sem_post(os_sem_t *s);                                  /* kesmeden cagrilabilir */
void os_queue_init(os_queue_t *q, uint32_t *buf, uint32_t capacity);
int  os_queue_send(os_queue_t *q, uint32_t msg, uint32_t timeout_ms);
int  os_queue_recv(os_queue_t *q, uint32_t *out, uint32_t timeout_ms);

/* ---- kernel/ktest_regs.S ---- */
typedef struct {
    uint32_t          seed;     /* yazmaclara yazilacak desenin tabani */
    uint32_t          loops;    /* kac kez os_yield + denetim */
    volatile uint32_t done;     /* bitince 1 */
    volatile uint32_t errors;   /* bozulmus yazmac gorulduyse > 0 */
} ktest_regs_arg_t;
void ktest_regs_worker(void *arg);      /* arg: ktest_regs_arg_t * */

/* ---- apps/ktest.c ---- */
#define KTEST_COUNT     16
#define KTEST_NOT_RUN   0
#define KTEST_PASS      1
#define KTEST_FAIL      2
extern volatile uint8_t  ktest_result[KTEST_COUNT];
extern volatile uint32_t ktest_fail_line[KTEST_COUNT];
extern volatile uint32_t ktest_done;    /* butun testler bitince 1 */
void ktest_task(void *arg);

#endif /* KERNEL_H */
