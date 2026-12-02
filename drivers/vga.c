#include "vga.h"
#include "io.h"

#define MAX_HISTORY 200

static volatile uint16_t *const VGA = (volatile uint16_t *)0xB8000;
static uint16_t history[MAX_HISTORY][VGA_W];

static int row = 0;          // Baris aktif di dalam history (0 .. MAX_HISTORY-1)
static int col = 0;          // Kolom aktif (0 .. 79)
static int view_offset = 0;  // Baris teratas history yang sedang ditampilkan di layar
static uint8_t color = C_NORMAL;
static int monitor_active = 0; // 1 = widget monitor aktif, scroll dikunci
static uint16_t widget_backup[VGA_WIDGET_ROWS][VGA_WIDGET_COLS];

static uint16_t vga_entry(char c, uint8_t col_attr) {
    return ((uint16_t)col_attr << 8) | (uint8_t)c;
}

static void update_cursor(void) {
    uint16_t pos;

    /* Bentuk kursor: garis bawah tebal (start 0x0E, end 0x0F). */
    outb(0x3D4, 0x0A); outb(0x3D5, 0x0E);
    outb(0x3D4, 0x0B); outb(0x3D5, 0x0F);

    // Saat overlay aktif kursor disembunyikan ke luar layar
    if (monitor_active) {
        pos = VGA_W * VGA_H;
        outb(0x3D4, 0x0F); outb(0x3D5, pos & 0xFF);
        outb(0x3D4, 0x0E); outb(0x3D5, (pos >> 8) & 0xFF);
        return;
    }

    // Kursor hanya tampil kalau posisi ketik aktif masuk di layar yang sedang dilihat
    if (row >= view_offset && row < view_offset + VGA_H) {
        int screen_row = row - view_offset;
        pos = (uint16_t)(screen_row * VGA_W + col);
        outb(0x3D4, 0x0F); outb(0x3D5, pos & 0xFF);
        outb(0x3D4, 0x0E); outb(0x3D5, (pos >> 8) & 0xFF);
    } else {
        // Sembunyikan kursor ke luar layar kalau user sedang scroll ke atas
        pos = VGA_W * VGA_H;
        outb(0x3D4, 0x0F); outb(0x3D5, pos & 0xFF);
        outb(0x3D4, 0x0E); outb(0x3D5, (pos >> 8) & 0xFF);
    }
}

static void vga_refresh(void) {
    /* Overlay monitor tidak boleh ditimpa oleh refresh history/scroll. */
    if (monitor_active) return;

    int max_offset = (row >= VGA_H) ? (row - VGA_H + 1) : 0;
    int is_scrolled = (view_offset < max_offset);

    for (int r = 0; r < VGA_H; r++) {
        int hist_idx = view_offset + r;
        for (int c = 0; c < VGA_W; c++) {
            if (hist_idx < MAX_HISTORY) {
                VGA[r * VGA_W + c] = history[hist_idx][c];
            } else {
                VGA[r * VGA_W + c] = vga_entry(' ', color);
            }
        }
    }

    if (is_scrolled) {
        /* Indikator riwayat gulir sesuai referensi */
        const char *badge = " RIWAYAT - gulir ke bawah / End ";
        int b_len = 0;
        while (badge[b_len]) b_len++;
        int start_col = VGA_W - b_len - 1;
        uint8_t badge_color = C_ERR; /* Latar Merah, Teks Putih */
        for (int i = 0; i < b_len; i++) {
            VGA[0 * VGA_W + (start_col + i)] = vga_entry(badge[i], badge_color);
        }
    }

    update_cursor();
}

static void newline(void) {
    col = 0;
    row++;

    // Kalau riwayat 200 baris penuh, geser ke atas 1 baris
    if (row >= MAX_HISTORY) {
        for (int r = 1; r < MAX_HISTORY; r++) {
            for (int c = 0; c < VGA_W; c++) {
                history[r - 1][c] = history[r][c];
            }
        }
        uint16_t blank = vga_entry(' ', color);
        for (int c = 0; c < VGA_W; c++) {
            history[MAX_HISTORY - 1][c] = blank;
        }
        row = MAX_HISTORY - 1;
    }

    // Ikuti baris paling bawah saat ada baris baru
    if (row >= VGA_H) {
        view_offset = row - VGA_H + 1;
    } else {
        view_offset = 0;
    }
    vga_refresh();
}

static void put_char(char c) {
    // Kalau user sedang lihat atas lalu mengetik, otomatis balik ke paling bawah
    int bottom_offset = (row >= VGA_H) ? (row - VGA_H + 1) : 0;
    if (view_offset != bottom_offset) {
        view_offset = bottom_offset;
        vga_refresh();
    }

    if (c == '\n') {
        newline();
        return;
    }

    history[row][col] = vga_entry(c, color);
    if (!monitor_active && row >= view_offset && row < view_offset + VGA_H) {
        VGA[(row - view_offset) * VGA_W + col] = history[row][col];
    }

    if (++col == VGA_W) {
        newline();
    }
}

void vga_set_color(uint8_t c) { color = c; }

void vga_clear(void) {
    uint16_t blank = vga_entry(' ', color);
    for (int r = 0; r < MAX_HISTORY; r++) {
        for (int c = 0; c < VGA_W; c++) {
            history[r][c] = blank;
        }
    }
    row = col = view_offset = 0;
    vga_refresh();
}

void vga_putc(char c) {
    put_char(c);
    update_cursor();
}

void vga_put_int(int value) {
    char buf[12];
    int i = 0;

    if (value < 0) {
        vga_putc('-');
        value = -value;
    }
    if (value == 0) {
        vga_putc('0');
        return;
    }
    while (value > 0) {
        buf[i++] = (char)('0' + (value % 10));
        value /= 10;
    }
    while (i > 0) {
        vga_putc(buf[--i]);
    }
}

void vga_puts(const char *s) {
    for (; *s; s++) put_char(*s);
    update_cursor();
}

/* ---- Helper pesan & gambar ---------------------------------------------- */

static void put_at_cell(int x, int y, unsigned char c, uint8_t attr) {
    if (x < 0 || x >= VGA_W || y < 0 || y >= VGA_H) return;

    int hist_row = view_offset + y;
    if (hist_row < 0 || hist_row >= MAX_HISTORY) return;

    uint16_t entry = vga_entry((char)c, attr);
    history[hist_row][x] = entry;
    if (!monitor_active) {
        VGA[y * VGA_W + x] = entry;
    }
}

void vga_puts_at(int x, int y, const char *text, uint8_t attr) {
    if (!text) return;

    while (*text) {
        unsigned char c = (unsigned char)*text++;
        if (c == '\n') {
            y++;
            x = 0;
            continue;
        }
        put_at_cell(x, y, c, attr);
        x++;
    }
    update_cursor();
}

void vga_hline(int x, int y, int w) {
    for (int i = 0; i < w; i++) {
        put_at_cell(x + i, y, 0xCD, color); /* karakter CP437 '=' ganda */
    }
    update_cursor();
}

void vga_box(int x, int y, int w, int h, const char *judul) {
    if (w < 4 || h < 3) return;

    uint8_t border = color;

    /* Sudut dan sisi atas. */
    put_at_cell(x, y, 0xC9, border);                 /* ╔ */
    for (int i = 1; i < w - 1; i++) {
        put_at_cell(x + i, y, 0xCD, border);         /* ═ */
    }
    put_at_cell(x + w - 1, y, 0xBB, border);         /* ╗ */

    /* Sisi kiri/kanan + isi kosong. */
    for (int r = 1; r < h - 1; r++) {
        put_at_cell(x, y + r, 0xBA, border);         /* ║ */
        for (int c = 1; c < w - 1; c++) {
            put_at_cell(x + c, y + r, ' ', C_NORMAL);
        }
        put_at_cell(x + w - 1, y + r, 0xBA, border); /* ║ */
    }

    /* Sudut dan sisi bawah. */
    put_at_cell(x, y + h - 1, 0xC8, border);         /* ╚ */
    for (int i = 1; i < w - 1; i++) {
        put_at_cell(x + i, y + h - 1, 0xCD, border);
    }
    put_at_cell(x + w - 1, y + h - 1, 0xBC, border); /* ╝ */

    /* Judul di tengah garis atas. */
    if (judul && judul[0]) {
        int len = 0;
        while (judul[len] && x + 2 + len < x + w - 1) len++;

        int start = x + (w - len) / 2;
        if (start < x + 1) start = x + 1;

        put_at_cell(start - 1, y, ' ', border);
        for (int i = 0; i < len; i++) {
            put_at_cell(start + i, y, (unsigned char)judul[i], C_TITLE);
        }
        put_at_cell(start + len, y, ' ', border);
    }

    update_cursor();
}

void vga_ok(const char *msg) {
    vga_set_color(C_OK);
    vga_puts("[ OK ] ");
    if (msg) vga_puts(msg);
    vga_putc('\n');
    vga_set_color(C_NORMAL);
}

void vga_err(const char *msg) {
    vga_set_color(C_ERR);
    vga_puts("[ !! ] ");
    if (msg) vga_puts(msg);
    vga_putc('\n');
    vga_set_color(C_NORMAL);
}

void vga_warn(const char *msg) {
    vga_set_color(C_WARN);
    vga_puts("[ !  ] ");
    if (msg) vga_puts(msg);
    vga_putc('\n');
    vga_set_color(C_NORMAL);
}

void vga_backspace(void) {
    if (col > 0) {
        col--;
    } else if (row > 0) {
        row--;
        col = VGA_W - 1;
    } else {
        return;
    }
    history[row][col] = vga_entry(' ', color);
    if (!monitor_active && row >= view_offset && row < view_offset + VGA_H) {
        VGA[(row - view_offset) * VGA_W + col] = history[row][col];
    }
    update_cursor();
}

void vga_scroll_up(void) {
    if (monitor_active) return; /* jangan merusak overlay monitor */
    if (view_offset > 0) {
        view_offset -= 5;
        if (view_offset < 0) view_offset = 0;
        vga_refresh();
    }
}

void vga_scroll_down(void) {
    if (monitor_active) return;
    int max_offset = (row >= VGA_H) ? (row - VGA_H + 1) : 0;
    if (view_offset < max_offset) {
        view_offset += 5;
        if (view_offset > max_offset) view_offset = max_offset;
        vga_refresh();
    }
}

void vga_scroll_home(void) {
    if (monitor_active) return;
    view_offset = 0;
    vga_refresh();
}

void vga_scroll_end(void) {
    if (monitor_active) return;
    int max_offset = (row >= VGA_H) ? (row - VGA_H + 1) : 0;
    view_offset = max_offset;
    vga_refresh();
}

/* ---- Widget kecil pojok kanan atas -------------------------------------- */

void vga_widget_enter(void) {
    if (monitor_active) return;

    /* Simpan persis sel yang akan ditutup widget (termasuk atributnya). */
    for (int r = 0; r < VGA_WIDGET_ROWS; r++) {
        for (int c = 0; c < VGA_WIDGET_COLS; c++) {
            widget_backup[r][c] = VGA[(VGA_WIDGET_ROW + r) * VGA_W +
                                     (VGA_WIDGET_COL + c)];
        }
    }
    monitor_active = 1;
}

void vga_widget_leave(void) {
    if (!monitor_active) return;

    for (int r = 0; r < VGA_WIDGET_ROWS; r++) {
        for (int c = 0; c < VGA_WIDGET_COLS; c++) {
            VGA[(VGA_WIDGET_ROW + r) * VGA_W +
                (VGA_WIDGET_COL + c)] = widget_backup[r][c];
        }
    }
    monitor_active = 0;
    update_cursor();
}

void vga_widget_fill(int row, int col, int rows, int cols, uint8_t attr) {
    if (!monitor_active) return;
    uint16_t blank = vga_entry(' ', attr);

    for (int r = 0; r < rows; r++) {
        int sr = row + r;
        if (sr < 0 || sr >= VGA_H) continue;
        for (int c = 0; c < cols; c++) {
            int sc = col + c;
            if (sc < 0 || sc >= VGA_W) continue;
            VGA[sr * VGA_W + sc] = blank;
        }
    }
}

void vga_widget_write(int row, int col, const char *text, uint8_t attr) {
    if (!monitor_active || !text) return;
    if (row < 0 || row >= VGA_H || col < 0 || col >= VGA_W) return;

    int c = col;
    while (*text && c < VGA_W) {
        VGA[row * VGA_W + c] = vga_entry(*text, attr);
        text++;
        c++;
    }
}