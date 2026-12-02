#ifndef VGA_DRIVER_H
#define VGA_DRIVER_H
#include <stdint.h>

#define VGA_W 80
#define VGA_H 25

/* Palet warna standar WOWIT OS. Gunakan nama ini, bukan angka heks. */
typedef enum {
    C_NORMAL = 0x0F,   /* putih terang */
    C_TITLE  = 0x0E,   /* kuning */
    C_USER   = 0x09,   /* biru terang */
    C_KERNEL = 0x0C,   /* merah terang */
    C_OK     = 0x0A,   /* hijau terang */
    C_ERR    = 0x4F,   /* putih di latar merah */
    C_DIM    = 0x07,   /* abu-abu */
    C_HILITE = 0x1F,   /* putih di latar biru */
    C_WARN   = 0x0E    /* peringatan = kuning */
} vga_color_t;

void vga_clear(void);
void vga_puts(const char* str);
void vga_putc(char c);
void vga_put_int(int value);
void vga_backspace(void);
void vga_set_color(uint8_t color);

/* Pesan status seragam. */
void vga_ok(const char *msg);      /* [ OK ] hijau */
void vga_err(const char *msg);     /* [ !! ] merah */
void vga_warn(const char *msg);    /* [ !  ] kuning */

/* Gambar di koordinat layar (0,0 = kiri atas). */
void vga_puts_at(int x, int y, const char *text, uint8_t color);
void vga_hline(int x, int y, int w);
void vga_box(int x, int y, int w, int h, const char *judul);

void vga_scroll_up(void);
void vga_scroll_down(void);
void vga_scroll_home(void);
void vga_scroll_end(void);

/* --- Widget kecil pojok kanan atas (Thread & Memory Monitor) ------------- */
/* Hanya area ini yang ditimpa; area kiri/bawah tetap menampilkan terminal.
 * Isi di balik widget disimpan dipulihkan saat widget ditutup. */
#define VGA_WIDGET_ROWS 18
#define VGA_WIDGET_COLS 48
#define VGA_WIDGET_ROW  1
#define VGA_WIDGET_COL  (VGA_W - VGA_WIDGET_COLS)

void vga_widget_enter(void);   /* simpan background + kunci scroll */
void vga_widget_leave(void);   /* pulihkan background */
void vga_widget_fill(int row, int col, int rows, int cols, uint8_t attr);
void vga_widget_write(int row, int col, const char *text, uint8_t attr);

#endif
