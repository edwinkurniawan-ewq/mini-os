#include "menu.h"
#include "cli.h"
#include "vga.h"
#include "protect.h"
#include "finance.h"
#include "tests.h"
#include "task.h"
#include "thread.h"
#include "rr.h"
#include "memory.h"
#include "vfs.h"
#include "ata.h"
#include "logbook.h"
#include "timer.h"
#include "keyboard.h"

static void menu_pause(void) {
    vga_set_color(C_DIM);
    vga_puts("\nTekan Enter untuk kembali...");
    vga_set_color(C_NORMAL);
    {
        char buf[8];
        cli_read_line(buf, (int)sizeof(buf));
    }
}

static void menu_info(void) {
    vga_set_color(C_TITLE);
    vga_puts("\n=== INFORMASI WOWIT OS ===\n");
    vga_set_color(C_NORMAL);
    vga_puts(" Nama Sistem  : WOWIT OS v1.0 (Bare-Metal x86 32-bit)\n");
    vga_puts(" Prompt       : [USER] > (biru) / [KERNEL] # (merah)\n");
    vga_set_color(C_KERNEL);
    vga_puts(" Mode Saat Ini: ");
    vga_puts(protect_get_mode() == MODE_KERNEL ? "KERNEL (#)\n" : "USER (>)\n");
    vga_set_color(C_NORMAL);
    vga_puts(" Arsitektur   : x86 32-bit, VGA teks 80x25, PIT 100 Hz\n");
    vga_puts(" Timer        : ");
    vga_put_int((int)timer_get_ticks());
    vga_puts(" tick sejak boot\n");
    vga_puts(" Heap         : ");
    vga_put_int((int)memory_get_total());
    vga_puts(" B total / ");
    vga_put_int((int)memory_get_free());
    vga_puts(" B bebas\n");
    vga_puts(" RAMDisk      : ");
    vga_put_int((int)vfs_get_total_bytes());
    vga_puts(" B total / ");
    vga_put_int((int)vfs_get_used_bytes());
    vga_puts(" B terpakai\n");
    vga_puts(" Disk ATA     : ");
    if (ata_present()) {
        vga_ok("terpasang (kas disimpan permanen)");
    } else {
        vga_warn("TIDAK ADA (kas hanya sementara di RAMDisk)");
    }
    vga_puts(" Progres Tim  : Bootloader, CLI, Thread, Deadlock, Memori, VFS, App Kas\n");
    vga_puts(" Tim Anggota  :\n");
    vga_puts("   1. Edwin Kurniawan Eka Julianda (11251082) - PIC 1 (Core, Driver, CLI)\n");
    vga_puts("   2. Muhammad Rasya Semardatu                 - PIC 2 (Thread & Concurrency)\n");
    vga_puts("   3. Andika Jusuf Jeremy Mustari              - PIC 3 (Memori & VFS)\n\n");
    menu_pause();
}

/* ---- Menu keamanan/izin di Kernel Mode ---------------------------------- */

static int menu_streq(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

#define KERNEL_PASSWORD "wowit123"
#define KERNEL_PASSWORD_MAX 24

/* Input kata sandi dengan echo bintang. */
static void menu_read_password(char *buf, int maxlen) {
    int len = 0;

    for (;;) {
        char c = keyboard_getchar();
        if (c == '\n') {
            vga_putc('\n');
            break;
        }
        if (c == '\b') {
            if (len > 0) {
                len--;
                vga_backspace();
            }
            continue;
        }
        if (c >= 32 && c < 127 && len < maxlen - 1) {
            buf[len++] = c;
            vga_putc('*');
        }
    }
    buf[len] = '\0';
}

/* Maksimal 3 percobaan, sama seperti perilaku lama. */
static int menu_kernel_login(void) {
    char pass[KERNEL_PASSWORD_MAX];

    for (int percobaan = 1; percobaan <= 3; percobaan++) {
        vga_set_color(C_KERNEL);
        vga_puts("\nKata sandi Kernel Mode: ");
        vga_set_color(C_NORMAL);

        menu_read_password(pass, (int)sizeof(pass));

        if (menu_streq(pass, KERNEL_PASSWORD)) {
            vga_ok("Kata sandi benar. Masuk Kernel Mode.");
            return 1;
        }

        vga_err("Kata sandi salah.");
        if (percobaan < 3) {
            vga_puts("Sisa percobaan: ");
            vga_put_int(3 - percobaan);
            vga_puts("\n");
        }
    }

    vga_err("Akses Kernel Mode ditolak. Kembali ke User Mode.");
    return 0;
}

static void menu_security(void) {
    test_protect();
    protect_print_perms();

    for (;;) {
        char line[40];
        char nama[16];
        char nilai[8];
        int i = 0, n = 0, v = 0;
        int enable = -1;

        vga_set_color(C_TITLE);
        vga_puts("\nUbah izin (contoh: hapus off), Enter untuk kembali.\n");
        vga_set_color(C_KERNEL);
        vga_puts("[KERNEL] # ");
        vga_set_color(C_NORMAL);

        cli_read_line(line, (int)sizeof(line));
        while (line[i] == ' ') i++;
        if (line[i] == '\0') return;

        while (line[i] && line[i] != ' ' && n < 15) nama[n++] = line[i++];
        nama[n] = '\0';
        while (line[i] == ' ') i++;
        while (line[i] && line[i] != ' ' && v < 7) nilai[v++] = line[i++];
        nilai[v] = '\0';

        if (menu_streq(nilai, "on") || menu_streq(nilai, "ON") ||
            menu_streq(nilai, "1")) {
            enable = 1;
        } else if (menu_streq(nilai, "off") || menu_streq(nilai, "OFF") ||
                   menu_streq(nilai, "0")) {
            enable = 0;
        }

        if (enable == -1 || !protect_set_perm_by_name(nama, enable)) {
            vga_err("Format izin salah. Contoh: hapus off / tambah on");
        } else {
            vga_ok("Izin berhasil diubah.");
        }
        protect_print_perms();
    }
}

/* ---- Menu Kernel Mode --------------------------------------------------- */

static void menu_kernel(void) {
    char pilihan[16];

    protect_set_mode(MODE_KERNEL);

    for (;;) {
        vga_set_color(C_KERNEL);
        vga_puts("\n=== KERNEL MODE ===\n");
        vga_set_color(C_NORMAL);
        vga_puts(" 1. Round Robin (CPU preemptive)\n");
        vga_puts(" 2. Mutex & Semaphore\n");
        vga_puts(" 3. Deadlock\n");
        vga_puts(" 4. Memori\n");
        vga_puts(" 5. VFS\n");
        vga_puts(" 6. Security (izin)\n");
        vga_puts(" 7. Daftar thread\n");
        vga_puts(" 0. Kembali\n");
        vga_set_color(C_KERNEL);
        vga_puts("[KERNEL] # ");
        vga_set_color(C_NORMAL);

        cli_read_line(pilihan, (int)sizeof(pilihan));

        if (pilihan[0] == '0' && pilihan[1] == '\0') {
            protect_set_mode(MODE_USER);
            return;
        } else if (pilihan[0] == '1' && pilihan[1] == '\0') {
            if (cli_require_kernel("Round Robin")) {
                task_preempt_demo();
                test_sched();
                menu_pause();
            }
        } else if (pilihan[0] == '2' && pilihan[1] == '\0') {
            if (cli_require_kernel("Mutex & Semaphore")) {
                test_sync();
                test_semaphore();
                menu_pause();
            }
        } else if (pilihan[0] == '3' && pilihan[1] == '\0') {
            if (cli_require_kernel("Deadlock")) {
                test_deadlock();
                menu_pause();
            }
        } else if (pilihan[0] == '4' && pilihan[1] == '\0') {
            if (cli_require_kernel("Memori")) {
                test_malloc();
                menu_pause();
            }
        } else if (pilihan[0] == '5' && pilihan[1] == '\0') {
            if (cli_require_kernel("VFS")) {
                test_vfs();
                vfs_list();
                menu_pause();
            }
        } else if (pilihan[0] == '6' && pilihan[1] == '\0') {
            if (cli_require_kernel("Security")) menu_security();
        } else if (pilihan[0] == '7' && pilihan[1] == '\0') {
            if (cli_require_kernel("Daftar thread")) {
                task_print_threads();
                menu_pause();
            }
        } else if (pilihan[0] == '\0') {
            continue;
        } else {
            vga_err("Pilihan tidak valid. Ketik angka 0-7.");
        }
    }
}

/* ---- Menu utama --------------------------------------------------------- */

static void menu_main_print(void) {
    vga_set_color(C_TITLE);
    vga_puts("\n=== MENU UTAMA WOWIT OS ===\n");
    vga_set_color(C_NORMAL);
    vga_puts("  1. Info OS\n");
    vga_puts("  2. User Mode\n");
    vga_puts("  3. Kernel Mode\n");
    vga_set_color(C_TITLE);
    vga_puts("[MENU] > ");
    vga_set_color(C_NORMAL);
}

void menu_run(void) {
    char pilihan[16];

    protect_set_mode(MODE_USER);

    if (!ata_present()) {
        vga_warn("Disk ATA tidak ditemukan. Data kas hanya sementara di RAMDisk.");
    }

    for (;;) {
        menu_main_print();
        cli_read_line(pilihan, (int)sizeof(pilihan));

        if (pilihan[0] == '1' && pilihan[1] == '\0') {
            menu_info();
        } else if (pilihan[0] == '2' && pilihan[1] == '\0') {
            protect_set_mode(MODE_USER);
            finance_run();
        } else if (pilihan[0] == '3' && pilihan[1] == '\0') {
            if (menu_kernel_login()) {
                menu_kernel();
            }
        } else if (pilihan[0] == '\0') {
            continue;
        } else {
            vga_err("Pilihan tidak valid. Ketik 1, 2, atau 3 lalu Enter.");
        }
    }
}
