#include "cli.h"
#include "vga.h"
#include "protect.h"
#include "menu.h"

char keyboard_getchar(void);

void cli_read_line(char *buf, int maxlen) {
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
            vga_putc(c);
        }
    }
    buf[len] = '\0';
}

int cli_require_kernel(const char *cmd) {
    if (protect_get_mode() == MODE_KERNEL) return 1;

    vga_set_color(C_KERNEL);
    vga_puts("[AKSES DITOLAK] ");
    vga_puts(cmd ? cmd : "Perintah");
    vga_puts(" hanya tersedia di mode KERNEL.\n");
    vga_set_color(C_NORMAL);
    return 0;
}

void cli_init(void) {
    vga_set_color(0x09);
    vga_clear();

    vga_puts("       /\\         ============================================================\n");
    vga_puts("      /  \\        __        __  ___  __        __ ___  _____      ___   ____  \n");
    vga_puts("     / /\\ \\       \\ \\      / / / _ \\ \\ \\      / /|_ _||_   _|    / _ \\ / ___| \n");
    vga_puts("    / /  \\ \\       \\ \\ /\\ / / | | | | \\ \\ /\\ / /  | |   | |     | | | |\\___ \\ \n");
    vga_puts("   / /____\\ \\       \\ V  V /  | |_| |  \\ V  V /   | |   | |     | |_| | ___) |\n");
    vga_puts("  /_/      \\_\\       \\_/\\_/    \\___/    \\_/\\_/   |___|  |_|      \\___/ |____/ \n");
    vga_puts("                  ============================================================\n");
    vga_puts("                     Sistem Operasi - Informatika ITK\n\n");

    vga_set_color(0x0F);
    vga_puts("-------------------------------------------------------------------\n");
    vga_puts(" TIM ANGGOTA KELOMPOK:\n");
    vga_puts("  1. Edwin Kurniawan Eka Julianda (11251082)\n");
    vga_puts("  2. Muhammad Rasya Semardatu\n");
    vga_puts("  3. Andika Jusuf Jeremy Mustari\n");
    vga_puts("-------------------------------------------------------------------\n\n");
}

void cli_run(void) {
    menu_run();
}
