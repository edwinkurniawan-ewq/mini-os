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

/* Area terminal bisa digeser ke bawah agar bagian atas dipakai dashboard.
 * 0 = perilaku terminal penuh (default). */
void vga_set_console_top(int top);
int  vga_get_console_top(void);

/* Gambar langsung ke layar tanpa menyentuh riwayat/posisi terminal.
 * Dipakai panel dashboard yang digambar ulang berkala. */
void vga_screen_puts_at(int x, int y, const char *text, uint8_t color);
void vga_screen_fill(int x, int y, int w, int h, char c, uint8_t color);
void vga_screen_box(int x, int y, int w, int h, const char *judul,
                    uint8_t border_color);

void vga_scroll_up(void);
void vga_scroll_down(void);
void vga_scroll_home(void);
void vga_scroll_end(void);

#endif
