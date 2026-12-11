#include "task.h"
#include "kernel.h"
#include "vga.h"
#include "memory.h"
#include "finance.h"
#include "timer.h"
#include "irq.h"
#include "idt.h"
#include "sync.h"
#include "rr.h"

tcb_t  task_table[MAX_TASKS];
int    task_count   = 0;
tcb_t *current_task = NULL;

/* Jejak context switch (dipakai perintah 'preempt-test'). */
#define TRACE_LEN 64
static uint8_t sched_trace[TRACE_LEN];
static int     sched_trace_pos = 0;

/* ---- local helpers (no libc) ------------------------------------------- */

static void k_strcpy(char *dst, const char *src, int max) {
    int i = 0;
    while (i < max - 1 && src[i]) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static inline void yield_interrupt(void) {
    __asm__ volatile ("int $0x30");
}

/* ---- context switch (asm) ---------------------------------------------- */

extern void context_switch(tcb_t *old, tcb_t *new);

/* ---- scheduler --------------------------------------------------------- */

void schedule(void) {
    uint32_t flags = irq_save_disable();   /* atomik: pilih task + switch */
    tcb_t *old = current_task;
    int start = old ? old->id + 1 : 1;
    int next  = -1;

    for (int i = 0; i < MAX_TASKS; i++) {
        int idx = (start + i) % MAX_TASKS;
        if (idx == 0) continue;
        if (idx < task_count && task_table[idx].state == TASK_READY) {
            next = idx;
            break;
        }
    }

    if (next == -1) {
        if (!old || old->id == 0) goto done;
        if (old->state == TASK_RUNNING) goto done;
        task_table[0].state = TASK_RUNNING;
        current_task = &task_table[0];
        sched_trace[sched_trace_pos % TRACE_LEN] = 0;  /* kembali ke T0 */
        sched_trace_pos++;
        context_switch(old, &task_table[0]);
        goto done;
    }

    tcb_t *new = &task_table[next];

    if (old) {
        if (old->id == 0) {
            old->state = TASK_WAITING;
        } else if (old->state == TASK_RUNNING) {
            old->state = TASK_READY;
        }
    }

    new->state = TASK_RUNNING;
    current_task = new;

    sched_trace[sched_trace_pos % TRACE_LEN] = (uint8_t)new->id;
    sched_trace_pos++;

    if (old != new) {
        context_switch(old, new);
    }

done:
    /* Flag milik task yang sedang berjalan dipulihkan di task tersebut. */
    irq_restore(flags);
}

void task_clear_trace(void) {
    uint32_t flags = irq_save_disable();
    sched_trace_pos = 0;
    for (int i = 0; i < TRACE_LEN; i++) sched_trace[i] = 0;
    irq_restore(flags);
}

void task_print_trace(void) {
    uint32_t flags = irq_save_disable();
    int n = sched_trace_pos < TRACE_LEN ? sched_trace_pos : TRACE_LEN;
    int start = sched_trace_pos <= TRACE_LEN ? 0 : sched_trace_pos % TRACE_LEN;
    irq_restore(flags);

    vga_set_color(C_TITLE);
    vga_puts("Jejak context switch (T0=kernel, T1/T2=worker):\n");
    vga_set_color(C_NORMAL);
    for (int i = 0; i < n; i++) {
        vga_puts("T");
        vga_put_int((int)sched_trace[(start + i) % TRACE_LEN]);
        vga_putc(' ');
        if ((i + 1) % 16 == 0) vga_putc('\n');
    }
    vga_putc('\n');
}

/* ---- public API --------------------------------------------------------- */

void task_init(void) {
    for (int i = 0; i < MAX_TASKS; i++) {
        task_table[i].state      = TASK_TERMINATED;
        task_table[i].id         = i;
        task_table[i].name[0]    = '\0';
        task_table[i].esp        = 0;
        task_table[i].ebp        = 0;
        task_table[i].eip        = 0;
        task_table[i].start_tick = timer_get_ticks();
        task_table[i].cpu_ticks  = 0;
        task_table[i].wait_res   = NULL;
        task_table[i].wait_kind  = WAIT_NONE;
    }

    task_table[0].state = TASK_RUNNING;
    k_strcpy(task_table[0].name, "kernel", (int)sizeof(task_table[0].name));

    task_count   = 1;
    current_task = &task_table[0];
    task_clear_trace();
}

/* Forward declaration untuk snapshot registry thread */
static void reg_sync_from_tcb(void);
static void reg_upsert_tcb(int tcb_id, const char *name, const char *status);

int task_create_pending(const char *name, void (*entry)(void)) {
    if (task_count >= MAX_TASKS) {
        vga_puts("[TASK] ERROR: task table full\n");
        return -1;
    }

    tcb_t *t = &task_table[task_count];
    t->id    = task_count++;
    t->state = TASK_NEW;
    t->wait_res  = NULL;
    t->wait_kind = WAIT_NONE;
    k_strcpy(t->name, name, (int)sizeof(t->name));

    extern uint32_t isr_restore;      /* dari boot/isr.asm */

    uint32_t *sp = (uint32_t *)(t->stack + STACK_SIZE);
    *--sp = (uint32_t)&task_exit;
    *--sp = 0x202;                    /* eflags: IF=1 */
    *--sp = 0x08;                     /* cs kernel code */
    *--sp = (uint32_t)entry;          /* eip */
    *--sp = 0;                        /* err_code */
    *--sp = 0;                        /* int_no */
    *--sp = 0;                        /* eax */
    *--sp = 0;                        /* ecx */
    *--sp = 0;                        /* edx */
    *--sp = 0;                        /* ebx */
    *--sp = 0;                        /* esp (diabaikan popa) */
    *--sp = 0;                        /* ebp */
    *--sp = 0;                        /* esi */
    *--sp = 0;                        /* edi */
    *--sp = 0x10;                     /* ds */
    *--sp = 0x10;                     /* es */
    *--sp = 0x10;                     /* fs */
    *--sp = 0x10;                     /* gs */
    *--sp = (uint32_t)&isr_restore;   /* ret target setelah pop 4 regs */
    *--sp = 0;                        /* ebx (context_switch) */
    *--sp = 0;                        /* ebp (context_switch) */
    *--sp = 0;                        /* esi (context_switch) */
    *--sp = 0;                        /* edi (context_switch) */

    t->esp = (uint32_t)sp;
    t->ebp = 0;
    t->eip = (uint32_t)entry;
    t->start_tick = timer_get_ticks();
    t->cpu_ticks  = 0;

    /* Catat ke registry agar tetap terlihat di Daftar Thread setelah reset */
    reg_upsert_tcb(t->id, t->name, "NEW");

    return t->id;                     /* masih TASK_NEW */
}

void task_start(int id) {
    uint32_t flags = irq_save_disable();
    if (id > 0 && id < task_count && task_table[id].state == TASK_NEW) {
        task_table[id].state = TASK_READY;
        reg_upsert_tcb(id, task_table[id].name, "READY");
    }
    irq_restore(flags);
}

int task_create(const char *name, void (*entry)(void)) {
    int id = task_create_pending(name, entry);
    if (id >= 0) task_start(id);
    return id;
}

void task_yield(void) {
    yield_interrupt();
}

void task_exit(void) {
    if (current_task) {
        current_task->state     = TASK_TERMINATED;
        current_task->wait_res  = NULL;
        current_task->wait_kind = WAIT_NONE;
        reg_upsert_tcb(current_task->id, current_task->name, "TERMINATED");
    }
    yield_interrupt();
    for (;;) { __asm__ volatile ("hlt"); }
}

/* ---- primitif blocking -------------------------------------------------- */

int task_current_id(void) {
    return current_task ? current_task->id : 0;
}

void task_block_on(void *res, wait_kind_t kind) {
    if (!current_task) return;

    uint32_t flags = irq_save_disable();
    current_task->wait_res  = res;
    current_task->wait_kind = kind;
    current_task->state     = TASK_WAITING;
    irq_restore(flags);

    yield_interrupt();
}

void task_wake(int id) {
    if (id <= 0 || id >= task_count) return;

    uint32_t flags = irq_save_disable();
    tcb_t *t = &task_table[id];
    if (t->state == TASK_WAITING) {
        t->state      = TASK_READY;
        t->wait_res   = NULL;
        t->wait_kind  = WAIT_NONE;
    }
    irq_restore(flags);
}

int task_ready_count(void) {
    int n = 0;
    for (int i = 1; i < task_count; i++) {
        if (task_table[i].state == TASK_READY) n++;
    }
    return n;
}

int task_waiting_count(void) {
    int n = 0;
    for (int i = 1; i < task_count; i++) {
        if (task_table[i].state == TASK_WAITING) n++;
    }
    return n;
}

int task_run_until_blocked(void) {
    while (task_ready_count() > 0) {
        yield_interrupt();
    }
    return task_waiting_count();
}

void task_reset(void) {
    /* Simpan status akhir semua thread aktif ke reg_list sebelum TCB dibersihkan */
    reg_sync_from_tcb();

    uint32_t flags = irq_save_disable();
    for (int i = 1; i < task_count; i++) {
        task_table[i].state      = TASK_TERMINATED;
        task_table[i].wait_res   = NULL;
        task_table[i].wait_kind  = WAIT_NONE;
        task_table[i].name[0]    = '\0';
        task_table[i].start_tick = timer_get_ticks();
        task_table[i].cpu_ticks  = 0;
    }
    task_count            = 1;
    task_table[0].state   = TASK_RUNNING;
    current_task          = &task_table[0];
    irq_restore(flags);
    task_clear_trace();
}

int task_total(void) {
    return task_count;
}

tcb_t *task_get(int id) {
    if (id < 0 || id >= task_count) return NULL;
    return &task_table[id];
}

void task_print_all(void) {
    vga_set_color(C_KERNEL);
    vga_puts("ID  NAME             STATE\n");
    vga_puts("--- ---------------- ----\n");
    vga_set_color(C_NORMAL);
    for (int i = 0; i < task_count; i++) {
        tcb_t *t = &task_table[i];
        vga_put_int(t->id);
        vga_puts("   ");
        vga_puts(t->name);
        int n_len = 0;
        while (t->name[n_len]) n_len++;
        for (int p = n_len; p < 16; p++) vga_puts(" ");
        vga_puts(" ");
        switch (t->state) {
            case TASK_NEW:        vga_puts("NEW\n"); break;
            case TASK_READY:      vga_puts("READY\n"); break;
            case TASK_RUNNING:    vga_puts("RUNNING\n"); break;
            case TASK_WAITING:    vga_puts("WAITING\n"); break;
            case TASK_TERMINATED: vga_puts("TERM\n"); break;
            default:              vga_puts("?\n"); break;
        }
    }
}

/* =========================================================================
 * ACTIVITY LOG + SNAPSHOT THREAD
 * Mencatat setiap aktivitas thread agar terlihat di daftar thread.
 * ========================================================================= */

#define MAX_REG_THREADS 32
#define MAX_ACTIVITIES  24

typedef struct {
    uint32_t tick;
    int      task_id;
    char     name[16];
    char     action[24];
    uint32_t mem_used;
    uint32_t mem_free;
} activity_t;

typedef struct {
    int      t_num;
    int      tcb_id;
    char     name[16];
    char     status[16];
    uint32_t start_tick;
    uint32_t end_tick;
    int      active;
} reg_thread_item_t;

static reg_thread_item_t reg_list[MAX_REG_THREADS];
static int reg_count = 0;
static int next_thread_id = 1;
static activity_t activities[MAX_ACTIVITIES];
static int activity_count = 0;
static int activity_head = 0;

static const char *state_label(task_state_t st) {
    switch (st) {
        case TASK_NEW:        return "NEW";
        case TASK_READY:      return "READY";
        case TASK_RUNNING:    return "RUNNING";
        case TASK_WAITING:    return "WAITING";
        case TASK_TERMINATED: return "TERMINATED";
        default:              return "?";
    }
}

/* Update atau tambahkan thread ke reg_list (menghindari duplikat nama yang sama) */
static void reg_upsert_tcb(int tcb_id, const char *name, const char *status) {
    if (!name || !name[0]) return;

    for (int i = 0; i < reg_count; i++) {
        /* Cocokkan berdasarkan nama agar pengujian ulang memperbarui baris yang sama */
        int same = 1;
        for (int k = 0; name[k] || reg_list[i].name[k]; k++) {
            if (name[k] != reg_list[i].name[k]) { same = 0; break; }
        }
        if (same) {
            reg_list[i].tcb_id = tcb_id;
            k_strcpy(reg_list[i].status, status, (int)sizeof(reg_list[i].status));
            if (status[0] == 'N' || status[0] == 'R') {
                reg_list[i].start_tick = timer_get_ticks();
                reg_list[i].active = 1;
            } else {
                reg_list[i].end_tick = timer_get_ticks();
                reg_list[i].active = 0;
            }
            return;
        }
    }

    if (reg_count >= MAX_REG_THREADS) return;
    int id = next_thread_id++;
    reg_thread_item_t *item = &reg_list[reg_count++];
    item->t_num      = id;
    item->tcb_id     = tcb_id;
    item->start_tick = timer_get_ticks();
    item->end_tick   = item->start_tick;
    item->active     = 1;
    k_strcpy(item->name, name, (int)sizeof(item->name));
    k_strcpy(item->status, status, (int)sizeof(item->status));
}

static void reg_sync_from_tcb(void) {
    for (int i = 1; i < task_count; i++) {
        tcb_t *t = &task_table[i];
        if (!t->name[0]) continue;
        /* Jika masih WAITING saat reset dipanggil, berarti sempat deadlock/blocked */
        const char *st = (t->state == TASK_WAITING) ? "DEADLOCKED" : state_label(t->state);
        reg_upsert_tcb(t->id, t->name, st);
    }
}

void task_record_activity(const char *name, const char *action) {
    activity_t *a = &activities[activity_head % MAX_ACTIVITIES];
    a->tick = timer_get_ticks();
    a->task_id = task_current_id();
    k_strcpy(a->name, name ? name : "?", (int)sizeof(a->name));
    k_strcpy(a->action, action ? action : "-", (int)sizeof(a->action));
    a->mem_used = (uint32_t)memory_get_used();
    a->mem_free = (uint32_t)memory_get_free();
    activity_head++;
    if (activity_count < MAX_ACTIVITIES) activity_count++;
}

static int reg_add(const char *name, int tcb_id) {
    reg_upsert_tcb(tcb_id, name, "RUNNING");
    task_record_activity(name, "dibuat");
    return next_thread_id - 1;
}

int task_register_logger_start(void) {
    return reg_add("Logger", -1);
}

void task_register_logger_stop(int t_num) {
    (void)t_num;
    reg_upsert_tcb(-1, "Logger", "TERMINATED");
    task_record_activity("Logger", "dihentikan");
}

static void print_pad(const char *text, int width) {
    int len = 0;
    while (text[len]) len++;
    vga_puts(text);
    for (int i = len; i < width; i++) vga_putc(' ');
}

static void print_pad_int(int value, int width) {
    char buf[16];
    int n = 0;
    int v = value;
    if (v == 0) { buf[n++] = '0'; }
    else {
        char tmp[16]; int t = 0;
        if (v < 0) { v = -v; }
        while (v > 0) { tmp[t++] = (char)('0' + (v % 10)); v /= 10; }
        while (t > 0) buf[n++] = tmp[--t];
    }
    buf[n] = '\0';
    print_pad(buf, width);
}

void task_print_threads(void) {
    uint32_t now = timer_get_ticks();
    uint32_t used = (uint32_t)memory_get_used();
    uint32_t freeb = (uint32_t)memory_get_free();
    uint32_t memk = STACK_SIZE / 1024;

    vga_set_color(C_TITLE);
    vga_puts("\n=== DAFTAR THREAD & AKTIVITAS ===\n");
    vga_set_color(C_DIM);
    vga_puts("Waktu realtime: ");
    vga_put_int((int)(now / 100));
    vga_puts(".");
    vga_put_int((int)((now / 10) % 10));
    vga_puts("s | Memori: pakai ");
    vga_put_int((int)(used / 1024));
    vga_puts(" KB | sisa ");
    vga_put_int((int)(freeb / 1024));
    vga_puts(" KB\n");
    vga_set_color(C_TITLE);
    vga_puts("ID  NAMA             STATUS      WAKTU(s)  MEM(KB)  SISA(KB)\n");
    vga_puts("--  ---------------  ----------  --------  -------  --------\n");
    vga_set_color(C_NORMAL);

    /* 1. Tampilkan thread utama kernel (ID 0) */
    {
        tcb_t *t0 = task_get(0);
        uint32_t elapsed = t0 ? (now - t0->start_tick) / 100 : (now / 100);
        print_pad_int(0, 4);
        print_pad("kernel", 17);
        print_pad("RUNNING", 12);
        print_pad_int((int)elapsed, 10);
        print_pad_int((int)memk, 9);
        print_pad_int((int)(freeb / 1024), 8);
        vga_putc('\n');
    }

    /* 2. Tampilkan seluruh thread worker & aplikasi yang pernah dibuat */
    for (int i = 0; i < reg_count; i++) {
        reg_thread_item_t *r = &reg_list[i];
        uint32_t end_t = r->active ? now : r->end_tick;
        uint32_t elapsed = (end_t >= r->start_tick) ? (end_t - r->start_tick) / 100 : 0;

        print_pad_int(r->t_num, 4);
        print_pad(r->name, 17);
        print_pad(r->status, 12);
        print_pad_int((int)elapsed, 10);
        print_pad_int((int)memk, 9);
        print_pad_int((int)(freeb / 1024), 8);
        vga_putc('\n');
    }

    vga_set_color(C_TITLE);
    vga_puts("\nAktivitas thread terbaru:\n");
    vga_set_color(C_NORMAL);
    if (activity_count == 0) {
        vga_puts("  (belum ada aktivitas tercatat)\n");
    } else {
        int start = activity_head - activity_count;
        for (int i = 0; i < activity_count; i++) {
            activity_t *a = &activities[(start + i + MAX_ACTIVITIES * 10) % MAX_ACTIVITIES];
            vga_puts("  [");
            vga_put_int((int)(a->tick / 100));
            vga_puts("s] T");
            vga_put_int(a->task_id);
            vga_puts(" ");
            vga_puts(a->name);
            vga_puts(": ");
            vga_puts(a->action);
            vga_puts(" | mem ");
            vga_put_int((int)(a->mem_used / 1024));
            vga_puts("K sisa ");
            vga_put_int((int)(a->mem_free / 1024));
            vga_puts("K\n");
        }
    }
}

/* =========================================================================
 * UJI PREEMPTION NYATA (tanpa task_yield manual)
 * ========================================================================= */

static volatile uint32_t preempt_count_a = 0;
static volatile uint32_t preempt_count_b = 0;
static volatile uint32_t preempt_ticks_a = 0;
static volatile uint32_t preempt_ticks_b = 0;
static volatile uint32_t preempt_target_ticks = 6;

static void preempt_worker_step(char ch, uint8_t color,
                                volatile uint32_t *iter_count,
                                volatile uint32_t *tick_count) {
    uint32_t last_tick = timer_get_ticks() - 1u;
    while (*tick_count < preempt_target_ticks) {
        (*iter_count)++;
        uint32_t now = timer_get_ticks();
        if (now != last_tick) {
            last_tick = now;
            uint32_t flags = irq_save_disable();
            vga_set_color(color);
            vga_putc(ch);
            vga_set_color(C_NORMAL);
            irq_restore(flags);
            (*tick_count)++;
        }
    }
    task_exit();
}

static void preempt_worker_a(void) {
    preempt_worker_step('A', 0x0B, &preempt_count_a, &preempt_ticks_a);
}

static void preempt_worker_b(void) {
    preempt_worker_step('B', C_TITLE, &preempt_count_b, &preempt_ticks_b);
}

void task_preempt_demo(void) {
    vga_set_color(C_KERNEL);
    vga_puts("\n=== UJI PREEMPTION TIMER IRQ0 (tanpa task_yield) ===\n");
    vga_set_color(C_NORMAL);

    uint32_t q = rr_get_quantum();
    preempt_target_ticks = q * 2u;
    if (preempt_target_ticks < 6u) preempt_target_ticks = 6u;
    if (preempt_target_ticks > 30u) preempt_target_ticks = 30u;

    preempt_count_a = 0;
    preempt_count_b = 0;
    preempt_ticks_a = 0;
    preempt_ticks_b = 0;
    task_reset();
    task_clear_trace();

    int a = task_create("cpu-a", preempt_worker_a);
    int b = task_create("cpu-b", preempt_worker_b);
    vga_puts("Thread CPU-bound dibuat: A=T");
    vga_put_int(a);
    vga_puts(" B=T");
    vga_put_int(b);
    vga_puts(" | quantum=");
    vga_put_int((int)q);
    vga_puts(" tick\n");

    vga_puts("Output A/B (1 huruf/tick): ");
    timer_reset_slice();
    task_run_until_blocked();
    vga_set_color(C_NORMAL);
    vga_putc('\n');

    vga_puts("  iterasi A=");
    vga_put_int((int)preempt_count_a);
    vga_puts("  iterasi B=");
    vga_put_int((int)preempt_count_b);
    vga_puts("\n");

    tcb_t *ta = task_get(a);
    tcb_t *tb = task_get(b);
    if (ta && tb && preempt_count_a > 0 && preempt_count_b > 0 &&
        ta->state == TASK_TERMINATED && tb->state == TASK_TERMINATED) {
        vga_set_color(C_OK);
        vga_puts("  [LULUS] IRQ0 memotong kedua thread bergantian (preemptive)\n");
        vga_set_color(C_NORMAL);
    } else {
        vga_set_color(C_KERNEL);
        vga_puts("  [GAGAL] preemption tidak teramati\n");
        vga_set_color(C_NORMAL);
    }
    task_print_trace();
    vga_puts("  total context switch: ");
    vga_put_int(sched_trace_pos);
    vga_puts("\n");
    task_reset();
}

/* =========================================================================
 * LAPORAN KAS OLEH 2 THREAD NYATA (dibaca dari TCB)
 * ========================================================================= */

static mutex_t   lap_mutex;
static volatile int lap_count = 0;
static volatile int lap_saldo = 0;

static void lap_print_state(int id, const char *extra) {
    tcb_t *t = task_get(id);
    vga_puts("[T");
    vga_put_int(id);
    vga_puts(" ");
    vga_puts(t && t->name[0] ? t->name : "?");
    vga_puts("] ");
    vga_puts(t ? state_label(t->state) : "?");
    if (extra) {
        vga_puts(" ");
        vga_puts(extra);
    }
    vga_puts("\n");
}

static void laporan_data_task(void) {
    int id = task_current_id();

    lap_print_state(id, "membaca kas.dat dari RAMDisk");
    {
        int c = 0, s = 0;
        finance_get_summary(&c, &s);
        lap_count = c;
        lap_saldo = s;
    }

    /* Beri kesempatan Pengawas mengambil mutex, lalu blokir nyata. */
    task_yield();
    lap_print_state(id, "menunggu mutex laporan");
    mutex_lock(&lap_mutex);
    lap_print_state(id, "mempunyai mutex laporan");
    mutex_unlock(&lap_mutex);

    lap_print_state(id, "selesai menghitung");
    task_exit();
}

static void laporan_pengawas_task(void) {
    int id = task_current_id();

    lap_print_state(id, "mulai pengawas");
    mutex_lock(&lap_mutex);
    lap_print_state(id, "memegang mutex (cek 1 & 2)");
    vga_set_color(C_NORMAL);
    vga_puts("[Pengawas] transaksi ");
    vga_put_int(lap_count);
    vga_puts(" | saldo Rp");
    vga_put_int(lap_saldo);
    vga_puts(" | heap ");
    vga_put_int((int)memory_get_used());
    vga_puts(" B\n");
    mutex_unlock(&lap_mutex);
    lap_print_state(id, "selesai");
    task_exit();
}

void task_run_laporan(void) {
    int t_data, t_mon;

    mutex_init(&lap_mutex);
    lap_count = 0;
    lap_saldo = 0;
    task_reset();

    vga_set_color(C_KERNEL);
    vga_puts("=== LAPORAN KAS (2 kernel thread nyata) ===\n");
    vga_set_color(C_NORMAL);

    t_data = task_create_pending("Data", laporan_data_task);
    t_mon  = task_create_pending("Pengawas", laporan_pengawas_task);
    if (t_data < 0 || t_mon < 0) {
        task_reset();
        return;
    }
    reg_add("Data", t_data);
    reg_add("Pengawas", t_mon);

    lap_print_state(t_data, "NEW");
    lap_print_state(t_mon, "NEW");
    task_record_activity("Data", "mulai laporan");
    task_record_activity("Pengawas", "mulai pengawas");
    task_start(t_data);
    task_start(t_mon);
    tcb_t *d = task_get(t_data);
    tcb_t *m = task_get(t_mon);
    vga_puts("[T");
    vga_put_int(t_data);
    vga_puts(" Data] ");
    vga_puts(d ? state_label(d->state) : "?");
    vga_puts(" -> READY\n");
    vga_puts("[T");
    vga_put_int(t_mon);
    vga_puts(" Pengawas] ");
    vga_puts(m ? state_label(m->state) : "?");
    vga_puts(" -> READY\n");

    task_run_until_blocked();

    d = task_get(t_data);
    m = task_get(t_mon);
    vga_puts("Status akhir dari TCB: T");
    vga_put_int(t_data);
    vga_puts("=");
    vga_puts(d ? state_label(d->state) : "?");
    vga_puts(" T");
    vga_put_int(t_mon);
    vga_puts("=");
    vga_puts(m ? state_label(m->state) : "?");
    vga_puts("\n=== LAPORAN SELESAI ===\n");

    /* Simpan status akhir ke registry sebelum task_reset() menghapus TCB. */
    for (int i = 0; i < reg_count; i++) {
        if (reg_list[i].tcb_id > 0) {
            tcb_t *t = task_get(reg_list[i].tcb_id);
            if (t) {
                k_strcpy(reg_list[i].status, state_label(t->state),
                         (int)sizeof(reg_list[i].status));
                task_record_activity(reg_list[i].name, "selesai");
            }
        }
    }
    task_reset();
}
