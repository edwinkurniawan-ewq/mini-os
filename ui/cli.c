#include "cli.h"
#include "vga.h"
#include "protect.h"
#include "menu.h"

char keyboard_getchar(void);

#define BOX_INNER 66

static int cli_strlen(const char *s) {
    int n = 0;
    while (s[n]) n++;
    return n;
}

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

/* Satu baris di dalam kotak splash, teks otomatis diberi spasi. */
static void splash_line(const char *text, uint8_t color) {
    int len = cli_strlen(text);

    vga_set_color(C_TITLE);
    vga_puts("\xBA ");
    vga_set_color(color);
    vga_puts(text);
    for (int i = len; i < BOX_INNER - 2; i++) vga_putc(' ');
    vga_set_color(C_TITLE);
    vga_puts(" \xBA\n");
}

static void splash_border_top(void) {
    vga_set_color(C_TITLE);
    vga_putc(0xC9);
    for (int i = 0; i < BOX_INNER; i++) vga_putc(0xCD);
    vga_putc(0xBB);
    vga_putc('\n');
}

static void splash_border_bottom(void) {
    vga_set_color(C_TITLE);
    vga_putc(0xC8);
    for (int i = 0; i < BOX_INNER; i++) vga_putc(0xCD);
    vga_putc(0xBC);
    vga_putc('\n');
    vga_set_color(C_NORMAL);
}

static void cli_splash(void) {
    vga_set_color(C_NORMAL);
    vga_clear();

    vga_puts("\n");
    splash_border_top();
    splash_line("                    WOWIT OS - SISTEM OPERASI MINI", C_TITLE);
    splash_line("                         Bare-Metal x86 32-bit", C_DIM);
    splash_line("", C_NORMAL);
    splash_line("       __      __  ___   __      __  ___  _____", C_USER);
    splash_line("       \\ \\    / / / _ \\  \\ \\    / / |_ _||_   _|", C_USER);
    splash_line("        \\ \\/\\/ / | | | |  \\ \\/\\/ /   | |   | |", C_USER);
    splash_line("         \\_/\\_/   \\___/    \\_/\\_/   |___|  |_|", C_USER);
    splash_line("", C_NORMAL);
    splash_line("              Sistem Operasi - Informatika ITK", C_OK);
    splash_line("", C_NORMAL);
    splash_line("  Tim: Edwin Kurniawan Eka Julianda (11251082)", C_NORMAL);
    splash_line("       Muhammad Rasya Semardatu", C_NORMAL);
    splash_line("       Andika Jusuf Jeremy Mustari", C_NORMAL);
    splash_border_bottom();
    vga_puts("\n");
}

void cli_init(void) {
    cli_splash();
}

void cli_run(void) {
    menu_run();
}
