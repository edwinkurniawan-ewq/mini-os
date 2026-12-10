#include "finance.h"
#include "kernel.h"
#include "protect.h"
#include "logbook.h"
#include "vfs.h"
#include "ata.h"
#include "task.h"
#include "keyboard.h"
#include "timer.h"
#include "memory.h"

#define MAX_TRANSAKSI 20

char keyboard_getchar(void);
void vga_putc(char c);
void vga_backspace(void);

typedef struct {
    int id;
    int aktif;       /* 1 = aktif, 0 = dihapus */
    char tipe;       /* '+' untuk masuk, '-' untuk keluar */
    int nominal;
    char ket[32];
} transaksi_t;

typedef struct {
    int count;
    transaksi_t list[MAX_TRANSAKSI];
} kas_store_t;

static transaksi_t buku_kas[MAX_TRANSAKSI];
static int jumlah_data = 0;
static int next_transaksi_id = 1;

/* ---- State dashboard User Mode ----------------------------------------- */
static int kas_ui_active = 0;    /* 1 = layar terbagi dashboard + terminal */
static int kas_ui_waiting = 0;   /* 1 = sedang menunggu input keyboard */
static int kas_ui_busy = 0;      /* 1 = sedang memproses aksi kas */
static int kas_ui_drawn = 0;     /* 1 = border dashboard sudah digambar */
static uint32_t kas_kbd_last_tick = 0;
static void kas_dashboard_draw(void);

/* ---- Kunci Catatan Keuangan Pribadi (WOWIT Kas) ------------------------- */
/* kas_mutex     : melindungi seluruh data transaksi & saldo pribadi.         */
/* mutex_buku_kas: resource 1, tabel transaksi keuangan pribadi di RAM.        */
/* mutex_file_vfs: resource 2, operasi kas.dat di RAMDisk VFS.                */
mutex_t kas_mutex;
mutex_t mutex_buku_kas;
mutex_t mutex_file_vfs;

/* Snapshot untuk test harness: skenario uji mengubah kas nyata lalu
 * mengembalikannya ke kondisi semula (termasuk isi kas.dat). */
static transaksi_t kas_snapshot[MAX_TRANSAKSI];
static int snapshot_count = 0;
static int snapshot_next_id = 1;
static int snapshot_valid = 0;

/* ---- Local helpers ------------------------------------------------------ */

static void f_strcpy(char *dst, const char *src, int max) {
    int i = 0;
    while (i < max - 1 && src[i]) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static int f_strlen(const char *s) {
    int n = 0;
    while (s[n]) n++;
    return n;
}

static int hitung_aktif_unlocked(void);

static void print_int(int num) {
    if (num == 0) {
        vga_putc('0');
        return;
    }
    if (num < 0) {
        vga_putc('-');
        num = -num;
    }
    char buf[16];
    int i = 0;
    while (num > 0) {
        buf[i++] = (num % 10) + '0';
        num /= 10;
    }
    while (i > 0) {
        vga_putc(buf[--i]);
    }
}

static void readline(char *buf, int maxlen) {
    int len = 0;

    kas_ui_waiting = 1;
    if (kas_ui_active) kas_dashboard_draw();

    for (;;) {
        char c = keyboard_getchar();
        /* Input keyboard diterima: tandai aktivitas I/O agar state sensitif. */
        kas_kbd_last_tick = timer_get_ticks();
        kas_ui_waiting = 0;
        if (kas_ui_active) kas_dashboard_draw();

        if (c == '\n') {
            vga_putc('\n');
            break;
        }
        if (c == '\b') {
            if (len > 0) {
                len--;
                vga_backspace();
            }
        } else if (c >= 32 && c < 127 && len < maxlen - 1) {
            buf[len++] = c;
            vga_putc(c);
        }

        /* Setelah memproses karakter, kembali menunggu input berikutnya. */
        kas_ui_waiting = 1;
        if (kas_ui_active) kas_dashboard_draw();
    }
    buf[len] = '\0';

    kas_ui_waiting = 0;
    if (kas_ui_active) kas_dashboard_draw();
}

/* Parser nominal fleksibel: mendukung '50000', '+50000', '-20000', 'Rp 50.000', dll. */
static int parse_nominal_smart(const char *str, char *out_tipe) {
    while (*str == ' ') str++;

    if (*str == '+') {
        if (out_tipe) *out_tipe = '+';
        str++;
    } else if (*str == '-') {
        if (out_tipe) *out_tipe = '-';
        str++;
    }

    while (*str == ' ') str++;

    /* Lewati 'Rp' atau 'rp' jika ada */
    if ((str[0] == 'R' || str[0] == 'r') && (str[1] == 'P' || str[1] == 'p')) {
        str += 2;
        while (*str == ' ' || *str == '.') str++;
    }

    int res = 0;
    int found_digit = 0;

    while (*str) {
        if (*str >= '0' && *str <= '9') {
            if (res > 99999999) return 0;   /* cegah overflow int (maks 999.999.999) */
            res = res * 10 + (*str - '0');
            found_digit = 1;
        } else if (*str == '.' || *str == ',' || *str == ' ') {
            /* Abaikan pemisah ribuan */
        } else {
            break;
        }
        str++;
    }

    return found_digit ? res : 0;
}

static int parse_int_str(const char *str) {
    while (*str == ' ') str++;
    int res = 0;
    while (*str >= '0' && *str <= '9') {
        res = res * 10 + (*str - '0');
        str++;
    }
    return res;
}

/* ---- Data Store & RAMDisk Sync ----------------------------------------- */

/* Pemanggil helper "_unlocked" harus memegang kas_mutex (atau, untuk
 * skenario deadlock, kedua mutex resource kas). */
static int hitung_saldo_unlocked(void) {
    int saldo = 0;
    for (int i = 0; i < jumlah_data; i++) {
        if (!buku_kas[i].aktif) continue;
        if (buku_kas[i].tipe == '+') saldo += buku_kas[i].nominal;
        else saldo -= buku_kas[i].nominal;
    }
    return saldo;
}

/* Simpan ke disk ATA (permanen). RAMDisk VFS tetap dipakai sebagai cermin
 * selama demo VFS. Return: 0 = tersimpan di ATA, 1 = hanya VFS (sementara),
 * -1 = gagal total. Nama fungsi historis dipertahankan agar pemanggil lama
 * tidak berubah. */
static int finance_save_to_ramdisk_unlocked(void) {
    kas_store_t store;
    store.count = jumlah_data;
    for (int i = 0; i < jumlah_data; i++) {
        store.list[i] = buku_kas[i];
    }

    if (ata_present()) {
        if (ata_write_kas(&store, sizeof(store), (uint32_t)store.count) == 0) {
            (void)vfs_write("kas.dat", &store, sizeof(store));
            return 0;
        }
    }

    if (vfs_write("kas.dat", &store, sizeof(kas_store_t)) == 0) return 1;
    return -1;
}

int finance_save_to_ramdisk(void) {
    int res;
    mutex_lock(&kas_mutex);
    res = finance_save_to_ramdisk_unlocked();
    mutex_unlock(&kas_mutex);
    return res;
}

static int finance_load_from_ramdisk_unlocked(void) {
    kas_store_t store;
    int got = 0;

    /* Sumber utama: disk ATA. */
    if (ata_present()) {
        uint32_t count = 0;
        int res = ata_read_kas(&store, sizeof(store), &count);
        if (res == 0) {
            if (count > (uint32_t)MAX_TRANSAKSI) count = MAX_TRANSAKSI;
            jumlah_data = (int)count;
            next_transaksi_id = 1;
            for (int i = 0; i < jumlah_data; i++) {
                buku_kas[i] = store.list[i];
                if (buku_kas[i].id >= next_transaksi_id) {
                    next_transaksi_id = buku_kas[i].id + 1;
                }
            }
            return 1;
        }
        if (res == -2) {
            /* Disk baru / belum diformat: tulis header valid. */
            (void)ata_format_kas();
        }
    }

    /* Cadangan: RAMDisk VFS (mis. saat disk ATA tidak terpasang). */
    if (!got && vfs_exists("kas.dat")) {
        int bytes = vfs_read("kas.dat", &store, sizeof(kas_store_t));
        if (bytes == (int)sizeof(kas_store_t)) {
            int count = store.count;
            if (count < 0) count = 0;
            if (count > MAX_TRANSAKSI) count = MAX_TRANSAKSI;

            jumlah_data = count;
            next_transaksi_id = 1;
            for (int i = 0; i < jumlah_data; i++) {
                buku_kas[i] = store.list[i];
                if (buku_kas[i].id >= next_transaksi_id) {
                    next_transaksi_id = buku_kas[i].id + 1;
                }
            }
            got = 1;
        }
    }
    return got;
}

int finance_load_from_ramdisk(void) {
    int res;
    mutex_lock(&kas_mutex);
    res = finance_load_from_ramdisk_unlocked();
    mutex_unlock(&kas_mutex);
    return res;
}

void finance_init(void) {
    mutex_init_named(&kas_mutex, "kas_mutex");
    mutex_init_named(&mutex_buku_kas, "mutex_buku_kas");
    mutex_init_named(&mutex_file_vfs, "mutex_file_vfs");

    for (int i = 0; i < MAX_TRANSAKSI; i++) {
        buku_kas[i].id = 0;
        buku_kas[i].aktif = 0;
        buku_kas[i].tipe = '+';
        buku_kas[i].nominal = 0;
        buku_kas[i].ket[0] = '\0';
    }
    jumlah_data = 0;
    next_transaksi_id = 1;

    finance_load_from_ramdisk_unlocked();
}

void finance_get_summary(int *out_count, int *out_saldo) {
    int c = 0;
    int s = 0;

    mutex_lock(&kas_mutex);
    /* Pastikan data tersinkronisasi dari RAMDisk */
    finance_load_from_ramdisk_unlocked();
    for (int i = 0; i < jumlah_data; i++) {
        if (buku_kas[i].aktif) {
            c++;
            if (buku_kas[i].tipe == '+') s += buku_kas[i].nominal;
            else s -= buku_kas[i].nominal;
        }
    }
    mutex_unlock(&kas_mutex);

    if (out_count) *out_count = c;
    if (out_saldo) *out_saldo = s;
}

/* ---- Test harness pada data kas sungguhan ------------------------------- */

void finance_test_snapshot(void) {
    mutex_lock(&kas_mutex);
    for (int i = 0; i < MAX_TRANSAKSI; i++) {
        kas_snapshot[i] = buku_kas[i];
    }
    snapshot_count = jumlah_data;
    snapshot_next_id = next_transaksi_id;
    snapshot_valid = 1;
    mutex_unlock(&kas_mutex);
}

void finance_test_reset(void) {
    mutex_lock(&kas_mutex);
    for (int i = 0; i < MAX_TRANSAKSI; i++) {
        buku_kas[i].id = 0;
        buku_kas[i].aktif = 0;
        buku_kas[i].tipe = '+';
        buku_kas[i].nominal = 0;
        buku_kas[i].ket[0] = '\0';
    }
    jumlah_data = 0;
    next_transaksi_id = 1;
    mutex_unlock(&kas_mutex);
}

int finance_test_count(void) {
    int count;
    mutex_lock(&kas_mutex);
    count = hitung_aktif_unlocked();
    mutex_unlock(&kas_mutex);
    return count;
}

int finance_test_saldo(void) {
    int saldo;
    mutex_lock(&kas_mutex);
    saldo = hitung_saldo_unlocked();
    mutex_unlock(&kas_mutex);
    return saldo;
}

void finance_test_restore(void) {
    mutex_lock(&kas_mutex);
    if (snapshot_valid) {
        for (int i = 0; i < MAX_TRANSAKSI; i++) {
            buku_kas[i] = kas_snapshot[i];
        }
        jumlah_data = snapshot_count;
        next_transaksi_id = snapshot_next_id;
        snapshot_valid = 0;
        (void)finance_save_to_ramdisk_unlocked();
    }
    mutex_unlock(&kas_mutex);
}

/* Worker uji benar-benar menulis transaksi pemasukan ke buku kas pribadi.
 * Titik task_yield() sengaja berada di antara READ indeks dan WRITE transaksi:
 * tanpa kas_mutex kedua thread menimpa slot yang sama (lost update). */
static void kas_tambah_pemasukan_worker(int pakai_mutex, const char *keterangan) {
    if (pakai_mutex) mutex_lock(&kas_mutex);

    int idx = jumlah_data;              /* READ */
    task_yield();                       /* interleaving paksa */

    if (idx >= 0 && idx < MAX_TRANSAKSI) {
        buku_kas[idx].id = next_transaksi_id++;
        buku_kas[idx].aktif = 1;
        buku_kas[idx].tipe = '+';
        buku_kas[idx].nominal = KAS_TEST_TOPUP;
        f_strcpy(buku_kas[idx].ket, keterangan, sizeof(buku_kas[idx].ket));
        jumlah_data = idx + 1;          /* WRITE */
    }

    if (pakai_mutex) mutex_unlock(&kas_mutex);
    task_exit();
}

/* Thread Catat Transaksi dan Thread Auto-Backup VFS / Pemasukan Rutin:
 * dua sumber pemasukan pribadi yang menulis saldo yang sama. */
void finance_catat_race_worker(void) {
    kas_tambah_pemasukan_worker(0, "Catat");
}

void finance_backup_race_worker(void) {
    kas_tambah_pemasukan_worker(0, "Backup");
}

void finance_catat_sync_worker(void) {
    kas_tambah_pemasukan_worker(1, "Catat");
}

void finance_backup_sync_worker(void) {
    kas_tambah_pemasukan_worker(1, "Backup");
}

/* ---- Dua resource nyata pada Catatan Keuangan Pribadi (WOWIT Kas) ------- */

static void kas_tulis_transaksi_staging(void) {
    if (jumlah_data >= MAX_TRANSAKSI) return;

    int idx = jumlah_data++;
    buku_kas[idx].id = next_transaksi_id++;
    buku_kas[idx].aktif = 1;
    buku_kas[idx].tipe = '+';
    buku_kas[idx].nominal = KAS_TEST_TOPUP;
    f_strcpy(buku_kas[idx].ket, "Catat", sizeof(buku_kas[idx].ket));
}

/* Thread Auto-Backup VFS: cek apakah saldo RAM dan kas.dat sinkron. */
static void backup_cek_saldo(void) {
    kas_store_t store;
    int saldo_file = 0;
    int bytes = vfs_read("kas.dat", &store, sizeof(store));

    if (bytes == (int)sizeof(store)) {
        int count = store.count;
        if (count < 0) count = 0;
        if (count > MAX_TRANSAKSI) count = MAX_TRANSAKSI;
        for (int i = 0; i < count; i++) {
            if (!store.list[i].aktif) continue;
            if (store.list[i].tipe == '+') saldo_file += store.list[i].nominal;
            else saldo_file -= store.list[i].nominal;
        }
    }

    int saldo_ram = hitung_saldo_unlocked();
    vga_puts("  Thread Auto-Backup VFS: saldo RAM=");
    print_int(saldo_ram);
    vga_puts(" | saldo kas.dat=");
    print_int(saldo_file);
    vga_set_color(saldo_ram == saldo_file ? C_OK : C_TITLE);
    vga_puts(saldo_ram == saldo_file ? " -> COCOK\n" : " -> BEDA\n");
    vga_set_color(C_NORMAL);
}

void finance_deadlock_prepare(void) {
    /* task_reset() mematikan task yang macet; kembalikan pemilik mutex. */
    mutex_init_named(&mutex_buku_kas, "mutex_buku_kas");
    mutex_init_named(&mutex_file_vfs, "mutex_file_vfs");
}

/* Skenario 1: urutan kunci berlawanan -> siklus nyata. */
void finance_deadlock_catat_unsafe(void) {
    vga_puts("  Thread Catat Transaksi: kunci mutex_buku_kas\n");
    mutex_lock(&mutex_buku_kas);
    kas_tulis_transaksi_staging();
    vga_puts("  Thread Catat Transaksi: minta mutex_file_vfs ...\n");
    task_yield();
    mutex_lock(&mutex_file_vfs);        /* menunggu Thread Auto-Backup VFS */
    vga_puts("  Thread Catat Transaksi: dapat mutex_file_vfs, simpan kas.dat\n");
    (void)finance_save_to_ramdisk_unlocked();
    mutex_unlock(&mutex_file_vfs);
    mutex_unlock(&mutex_buku_kas);
    task_exit();
}

void finance_deadlock_backup_unsafe(void) {
    vga_puts("  Thread Auto-Backup VFS: kunci mutex_file_vfs\n");
    mutex_lock(&mutex_file_vfs);
    vga_puts("  Thread Auto-Backup VFS: minta mutex_buku_kas ...\n");
    task_yield();
    mutex_lock(&mutex_buku_kas);        /* menunggu Thread Catat Transaksi */
    backup_cek_saldo();
    mutex_unlock(&mutex_buku_kas);
    mutex_unlock(&mutex_file_vfs);
    task_exit();
}

/* Skenario 2: resource ordering -- selalu buku_kas lalu file_vfs. */
void finance_deadlock_catat_ordered(void) {
    vga_puts("  Thread Catat Transaksi: [urutan baku] kunci mutex_buku_kas\n");
    mutex_lock(&mutex_buku_kas);
    kas_tulis_transaksi_staging();
    task_yield();
    vga_puts("  Thread Catat Transaksi: [urutan baku] kunci mutex_file_vfs\n");
    mutex_lock(&mutex_file_vfs);
    (void)finance_save_to_ramdisk_unlocked();
    mutex_unlock(&mutex_file_vfs);
    mutex_unlock(&mutex_buku_kas);
    task_exit();
}

void finance_deadlock_backup_ordered(void) {
    vga_puts("  Thread Auto-Backup VFS: [urutan baku] minta mutex_buku_kas ...\n");
    mutex_lock(&mutex_buku_kas);
    vga_puts("  Thread Auto-Backup VFS: [urutan baku] kunci mutex_file_vfs\n");
    mutex_lock(&mutex_file_vfs);
    backup_cek_saldo();
    mutex_unlock(&mutex_file_vfs);
    mutex_unlock(&mutex_buku_kas);
    task_exit();
}

/* Skenario 3: trylock + backoff -- tidak pernah menunggu sambil memegang kunci. */
void finance_deadlock_catat_trylock(void) {
    vga_puts("  Thread Catat Transaksi: kunci mutex_buku_kas (trylock mode)\n");
    mutex_lock(&mutex_buku_kas);
    kas_tulis_transaksi_staging();
    task_yield();
    mutex_lock(&mutex_file_vfs);
    (void)finance_save_to_ramdisk_unlocked();
    mutex_unlock(&mutex_file_vfs);
    mutex_unlock(&mutex_buku_kas);
    task_exit();
}

void finance_deadlock_backup_trylock(void) {
    if (!mutex_trylock(&mutex_buku_kas)) {
        vga_puts("  Thread Auto-Backup VFS: trylock mutex_buku_kas gagal -> backoff\n");
        task_yield();
        if (!mutex_trylock(&mutex_buku_kas)) {
            vga_puts("  Thread Auto-Backup VFS: masih dipakai -> lewati (tidak menunggu)\n");
            task_exit();
            return;
        }
    }
    vga_puts("  Thread Auto-Backup VFS: trylock mutex_buku_kas berhasil\n");

    if (!mutex_trylock(&mutex_file_vfs)) {
        vga_puts("  Thread Auto-Backup VFS: trylock mutex_file_vfs gagal -> lepas & backoff\n");
        mutex_unlock(&mutex_buku_kas);
        task_exit();
        return;
    }
    backup_cek_saldo();
    mutex_unlock(&mutex_file_vfs);
    mutex_unlock(&mutex_buku_kas);
    task_exit();
}

static int hitung_aktif_unlocked(void) {
    int c = 0;
    for (int i = 0; i < jumlah_data; i++) {
        if (buku_kas[i].aktif) c++;
    }
    return c;
}

static void print_int_width(int num, int width) {
    int len = 0;
    int tmp = num;

    if (tmp == 0) len = 1;
    if (tmp < 0) { len++; tmp = -tmp; }
    while (tmp > 0) { len++; tmp /= 10; }

    print_int(num);
    for (int i = len; i < width; i++) vga_putc(' ');
}

static void tabel_garis(char kiri, char tengah, char kanan) {
    static const int lebar[4] = {6, 9, 13, 25};

    vga_putc(kiri);
    for (int kol = 0; kol < 4; kol++) {
        for (int i = 0; i < lebar[kol]; i++) vga_putc('\xCD');
        vga_putc(kol == 3 ? kanan : tengah);
    }
    vga_putc('\n');
}

static void print_tabel_transaksi(void) {
    vga_set_color(C_TITLE);
    tabel_garis('\xC9', '\xCB', '\xBB');
    vga_puts("\xBA ID   \xBA TIPE    \xBA NOMINAL     \xBA KETERANGAN              \xBA\n");
    tabel_garis('\xCC', '\xCE', '\xB9');
    vga_set_color(C_NORMAL);

    int total_aktif = 0;
    int total_saldo = 0;

    for (int i = 0; i < jumlah_data; i++) {
        if (!buku_kas[i].aktif) continue;

        total_aktif++;
        if (buku_kas[i].tipe == '+') total_saldo += buku_kas[i].nominal;
        else total_saldo -= buku_kas[i].nominal;

        vga_puts("\xBA ");
        print_int_width(buku_kas[i].id, 4);
        vga_puts(" \xBA ");
        vga_puts(buku_kas[i].tipe == '+' ? "(+)     " : "(-)     ");
        vga_puts("\xBA ");
        print_int_width(buku_kas[i].nominal, 11);
        vga_puts(" \xBA ");

        int klen = f_strlen(buku_kas[i].ket);
        if (klen > 23) klen = 23;
        for (int k = 0; k < klen; k++) vga_putc(buku_kas[i].ket[k]);
        for (int k = klen; k < 23; k++) vga_putc(' ');
        vga_puts(" \xBA\n");
    }

    vga_set_color(C_TITLE);
    tabel_garis('\xC8', '\xCA', '\xBC');
    vga_puts("Total: ");
    print_int(total_aktif);
    vga_puts(" transaksi | Saldo: Rp");
    print_int(total_saldo);
    vga_puts("\n");
    vga_set_color(C_NORMAL);
}

/* ---- Application Menu Actions ------------------------------------------ */

static void do_lihat_locked(void) {
    if (!protect_check_perm(PERM_LIHAT)) {
        vga_err("AKSES DITOLAK: izin lihat transaksi dimatikan oleh Kernel.");
        return;
    }

    vga_puts("\n");
    if (hitung_aktif_unlocked() == 0) {
        vga_puts("(Belum ada data transaksi)\n\n");
        return;
    }
    print_tabel_transaksi();
    vga_puts("\n");
}

static void do_tambah_locked(void) {
    if (!protect_check_perm(PERM_TAMBAH)) {
        vga_err("AKSES DITOLAK: izin tambah transaksi dimatikan oleh Kernel.");
        return;
    }

    if (jumlah_data >= MAX_TRANSAKSI) {
        vga_warn("Buku kas penuh (maksimal 20 transaksi).");
        return;
    }

    char in_ket[32];
    char in_nom[24];
    char in_tipe[16];

    /* 1. Input Keterangan / Nama Transaksi */
    vga_puts("\nNama Transaksi / Keterangan : ");
    readline(in_ket, sizeof(in_ket));
    if (in_ket[0] == '\0') {
        f_strcpy(in_ket, "Kas", sizeof(in_ket));
    }

    /* 2. Input Nominal: diulang sampai valid, Enter kosong = batal.
     *    (Dulu input yang tidak terbaca langsung membuang kita ke menu kas.) */
    char detected_tipe = '+';
    int nominal = 0;
    for (;;) {
        vga_puts("Nominal (Rp) : ");
        readline(in_nom, sizeof(in_nom));
        if (in_nom[0] == '\0') {
            vga_set_color(C_TITLE);
            vga_puts("[i] Dibatalkan: nominal kosong. Tidak ada transaksi yang dicatat.\n\n");
            vga_set_color(C_NORMAL);
            return;
        }
        detected_tipe = '+';
        nominal = parse_nominal_smart(in_nom, &detected_tipe);
        if (nominal > 0) break;

        vga_warn("Nominal tidak valid.");
        vga_puts("       Yang terbaca: \"");
        vga_puts(in_nom);
        vga_puts("\"\n       Ketik angka saja, contoh 50000 (Enter kosong = batal).\n");
    }

    /* 3. Input Jenis (Jika belum terdeteksi dari tanda +/-) */
    char tipe = detected_tipe;
    if (in_nom[0] != '+' && in_nom[0] != '-') {
        vga_puts("Jenis [1=Pemasukan, 2=Pengeluaran]  : ");
        readline(in_tipe, sizeof(in_tipe));
        if (in_tipe[0] == '2' || in_tipe[0] == '-') {
            tipe = '-';
        } else {
            tipe = '+';
        }
    }

    int idx = jumlah_data++;
    buku_kas[idx].id = next_transaksi_id++;
    buku_kas[idx].aktif = 1;
    buku_kas[idx].tipe = tipe;
    buku_kas[idx].nominal = nominal;
    f_strcpy(buku_kas[idx].ket, in_ket, sizeof(buku_kas[idx].ket));

    /* Simpan otomatis: disk ATA (permanen) + cermin RAMDisk. */
    int save_res = finance_save_to_ramdisk_unlocked();

    /* Catat ke buku log */
    logbook_add("TAMBAH", buku_kas[idx].id, tipe, in_ket);
    task_record_activity("kas", "tambah transaksi");

    if (save_res == 0) {
        vga_ok("Transaksi berhasil dicatat & disimpan permanen ke disk ATA.");
        vga_puts("       ID #");
        print_int(buku_kas[idx].id);
        vga_puts(" (");
        vga_puts(tipe == '+' ? "Pemasukan Rp" : "Pengeluaran Rp");
        print_int(nominal);
        vga_puts(")\n\n");
    } else if (save_res == 1) {
        vga_warn("Transaksi tersimpan sementara di RAMDisk (disk ATA tidak ada).");
        vga_puts("       ID #");
        print_int(buku_kas[idx].id);
        vga_puts("\n\n");
    } else {
        vga_warn("Transaksi tercatat di memori, tetapi gagal disimpan.");
        vga_puts("       ID #");
        print_int(buku_kas[idx].id);
        vga_puts("\n\n");
    }
}

static void do_ubah_locked(void) {
    if (!protect_check_perm(PERM_UBAH)) {
        vga_err("AKSES DITOLAK: izin ubah nominal dimatikan oleh Kernel.");
        return;
    }

    if (hitung_aktif_unlocked() == 0) {
        vga_puts("\n(Belum ada data transaksi untuk diubah)\n\n");
        return;
    }

    vga_puts("\n");
    print_tabel_transaksi();

    char in_id[16];
    char in_nom[24];

    vga_puts("ID transaksi yang diubah : ");
    readline(in_id, sizeof(in_id));
    int target_id = parse_int_str(in_id);

    int found_idx = -1;
    for (int i = 0; i < jumlah_data; i++) {
        if (buku_kas[i].aktif && buku_kas[i].id == target_id) {
            found_idx = i;
            break;
        }
    }

    if (found_idx == -1) {
        vga_warn("ID transaksi tidak ditemukan.");
        return;
    }

    vga_puts("Nominal baru (Rp) : ");
    readline(in_nom, sizeof(in_nom));
    char t = buku_kas[found_idx].tipe;
    int nominal_baru = parse_nominal_smart(in_nom, &t);
    if (nominal_baru <= 0) {
        vga_warn("Nominal baru tidak valid.");
        return;
    }

    buku_kas[found_idx].nominal = nominal_baru;
    finance_save_to_ramdisk_unlocked();
    logbook_add("UBAH", target_id, buku_kas[found_idx].tipe, "Nominal diubah");
    task_record_activity("kas", "ubah transaksi");

    vga_ok("Transaksi berhasil diubah & disimpan.");
    vga_puts("       ID #");
    print_int(target_id);
    vga_puts(" menjadi Rp");
    print_int(nominal_baru);
    vga_puts("\n\n");
}

static void do_hapus_locked(void) {
    if (!protect_check_perm(PERM_HAPUS)) {
        vga_err("AKSES DITOLAK: izin hapus dimatikan oleh Kernel.");
        return;
    }

    if (hitung_aktif_unlocked() == 0) {
        vga_puts("\n(Belum ada data transaksi untuk dihapus)\n\n");
        return;
    }

    vga_puts("\n");
    print_tabel_transaksi();

    char in_id[16];
    vga_puts("ID transaksi yang dihapus : ");
    readline(in_id, sizeof(in_id));
    int target_id = parse_int_str(in_id);

    int found_idx = -1;
    for (int i = 0; i < jumlah_data; i++) {
        if (buku_kas[i].aktif && buku_kas[i].id == target_id) {
            found_idx = i;
            break;
        }
    }

    if (found_idx == -1) {
        vga_warn("ID tidak ditemukan.");
        return;
    }

    buku_kas[found_idx].aktif = 0;
    finance_save_to_ramdisk_unlocked();
    logbook_add("HAPUS", target_id, buku_kas[found_idx].tipe, "Transaksi dihapus");
    task_record_activity("kas", "hapus transaksi");

    vga_ok("Transaksi berhasil dihapus dari sistem.");
    vga_puts("       ID #");
    print_int(target_id);
    vga_puts("\n\n");
}

static void do_simpan_locked(void) {
    if (!protect_check_perm(PERM_SIMPAN)) {
        vga_err("AKSES DITOLAK: izin simpan data dimatikan oleh Kernel.");
        return;
    }

    int res = finance_save_to_ramdisk_unlocked();
    if (res == 0) {
        logbook_add("SIMPAN", -1, ' ', "Data disimpan ke disk ATA");
        task_record_activity("kas", "simpan ke ATA");
        vga_ok("Data transaksi berhasil disimpan permanen ke disk ATA.");
        vga_puts("       Jumlah item aktif: ");
        print_int(hitung_aktif_unlocked());
        vga_puts("\n\n");
    } else if (res == 1) {
        logbook_add("SIMPAN", -1, ' ', "Data disimpan ke RAMDisk (sementara)");
        task_record_activity("kas", "simpan ke RAMDisk");
        vga_warn("Disk ATA tidak ada; data hanya disimpan sementara di RAMDisk.");
        vga_puts("       Jumlah item aktif: ");
        print_int(hitung_aktif_unlocked());
        vga_puts("\n\n");
    } else {
        vga_warn("Gagal menyimpan data.");
    }
}

/* ---- Ekspor laporan ke RAMDisk VFS ------------------------------------- */

static void do_ekspor_locked(void) {
    if (!protect_check_perm(PERM_SIMPAN)) {
        vga_err("AKSES DITOLAK: izin simpan laporan dimatikan oleh Kernel.");
        return;
    }

    int pemasukan = 0;
    int pengeluaran = 0;
    for (int i = 0; i < jumlah_data; i++) {
        if (!buku_kas[i].aktif) continue;
        if (buku_kas[i].tipe == '+') pemasukan += buku_kas[i].nominal;
        else pengeluaran += buku_kas[i].nominal;
    }

    char laporan[256];
    int p = 0;
    /* Format teks sederhana tanpa library standar C. */
    const char *header = "=== LAPORAN CATATAN KEUANGAN PRIBADI (WOWIT KAS) ===\n";
    for (int i = 0; header[i]; i++) laporan[p++] = header[i];
    const char *lab[] = {
        "Transaksi aktif : ", "Pemasukan (Rp)  : ", "Pengeluaran (Rp): ",
        "Saldo akhir (Rp): "
    };
    int val[] = { hitung_aktif_unlocked(), pemasukan, pengeluaran,
                  pemasukan - pengeluaran };

    for (int row = 0; row < 4; row++) {
        for (int i = 0; lab[row][i]; i++) laporan[p++] = lab[row][i];
        char angka[16];
        int n = 0;
        int v = val[row];
        if (v == 0) {
            angka[n++] = '0';
        } else {
            if (v < 0) {
                angka[n++] = '-';
                v = -v;
            }
            char tmp[12];
            int t = 0;
            while (v > 0) {
                tmp[t++] = (char)('0' + (v % 10));
                v /= 10;
            }
            while (t > 0) angka[n++] = tmp[--t];
        }
        angka[n] = '\0';
        for (int i = 0; i < n; i++) laporan[p++] = angka[i];
        laporan[p++] = '\n';
    }
    laporan[p] = '\0';

    int res = vfs_write("laporan_kas.txt", laporan, (size_t)f_strlen(laporan));
    if (res == 0) {
        vga_ok("Laporan diekspor ke VFS: laporan_kas.txt.");
        vga_puts("       Ukuran: ");
        print_int(f_strlen(laporan));
        vga_puts(" byte. Buka Kernel Mode lalu 'cat laporan_kas.txt'.\n\n");
    } else {
        vga_warn("Gagal menulis laporan_kas.txt ke RAMDisk.");
    }
}

/* Setiap aksi kas mengunci kas_mutex dari awal sampai selesai. Helper
 * "_locked" di atas dipanggil hanya dari sini (atau dari aksi lain yang
 * sudah memegang kunci yang sama). */
static void do_lihat(void) {
    mutex_lock(&kas_mutex);
    do_lihat_locked();
    mutex_unlock(&kas_mutex);
}

static void do_tambah(void) {
    mutex_lock(&kas_mutex);
    do_tambah_locked();
    mutex_unlock(&kas_mutex);
}

static void do_ubah(void) {
    mutex_lock(&kas_mutex);
    do_ubah_locked();
    mutex_unlock(&kas_mutex);
}

static void do_hapus(void) {
    mutex_lock(&kas_mutex);
    do_hapus_locked();
    mutex_unlock(&kas_mutex);
}

static void do_simpan(void) {
    mutex_lock(&kas_mutex);
    do_simpan_locked();
    mutex_unlock(&kas_mutex);
}

static void do_ekspor(void) {
    mutex_lock(&kas_mutex);
    do_ekspor_locked();
    mutex_unlock(&kas_mutex);
}

/* =========================================================================
 * DASHBOARD USER MODE: panel kiri (transaksi) + panel kanan (thread)
 * ========================================================================= */

static int ui_len(const char *s) {
    int n = 0;
    while (s[n]) n++;
    return n;
}

static void ui_itoa(int value, char *buf) {
    char tmp[16];
    int i = 0, n = 0;

    if (value == 0) {
        buf[0] = '0';
        buf[1] = '\0';
        return;
    }
    if (value < 0) {
        buf[n++] = '-';
        value = -value;
    }
    while (value > 0) {
        tmp[i++] = (char)('0' + (value % 10));
        value /= 10;
    }
    while (i > 0) buf[n++] = tmp[--i];
    buf[n] = '\0';
}

/* Tulis teks dengan padding spasi sampai maxw agar tidak ada sisa karakter lama. */
static void ui_text(int x, int y, const char *s, int maxw, uint8_t color) {
    char buf[48];
    int i = 0;

    if (maxw > 47) maxw = 47;
    while (i < maxw && s[i]) {
        buf[i] = s[i];
        i++;
    }
    while (i < maxw) buf[i++] = ' ';
    buf[i] = '\0';
    vga_screen_puts_at(x, y, buf, color);
}

/* Tulis integer rata kiri, dipadding spasi sampai width. */
static void ui_int_left(int x, int y, int value, int width, uint8_t color) {
    char buf[16];
    ui_itoa(value, buf);
    ui_text(x, y, buf, width, color);
}

/* Cetak waktu CPU dengan aman: 0s-999s, otomatis pindah ke menit (16m+) jika >= 1000s */
static void ui_cpu_time(int x, int y, uint32_t sec) {
    char num[16];
    char out[6];
    char unit = 's';
    int val = (int)sec;

    if (sec >= 1000) {
        val = (int)(sec / 60);
        unit = 'm';
        if (val > 999) val = 999;
    }

    ui_itoa(val, num);
    int n = ui_len(num);
    int pad = 3 - n;
    int j = 0;
    for (int i = 0; i < pad; i++) out[j++] = ' ';
    for (int i = 0; i < n && j < 3; i++) out[j++] = num[i];
    out[j] = '\0';

    vga_screen_puts_at(x, y, out, C_NORMAL);
    char ustr[2] = { unit, '\0' };
    vga_screen_puts_at(x + 3, y, ustr, C_DIM);
}

/* Cetak memori rata kanan tepat sejajar di bawah header "MEM" (kolom 71..74) */
static void ui_mem_kb(int x, int y, int kb) {
    char num[16];
    char out[6];
    if (kb > 999) kb = 999;

    ui_itoa(kb, num);
    int n = ui_len(num);
    int pad = 3 - n;
    int j = 0;
    for (int i = 0; i < pad; i++) out[j++] = ' ';
    for (int i = 0; i < n && j < 3; i++) out[j++] = num[i];
    out[j] = '\0';

    vga_screen_puts_at(x, y, out, C_NORMAL);
    vga_screen_puts_at(x + 3, y, "K", C_DIM);
}

static const char *ui_state_text(task_state_t st) {
    switch (st) {
        case TASK_NEW:        return "NEW";
        case TASK_READY:      return "READY";
        case TASK_RUNNING:    return "RUNNING";
        case TASK_WAITING:    return "WAITING";
        case TASK_TERMINATED: return "TERMINATED";
        default:              return "?";
    }
}

static uint8_t ui_state_color(task_state_t st) {
    switch (st) {
        case TASK_NEW:        return C_DIM;
        case TASK_READY:      return C_USER;
        case TASK_RUNNING:    return C_OK;
        case TASK_WAITING:    return C_WARN;
        case TASK_TERMINATED: return C_KERNEL;
        default:              return C_NORMAL;
    }
}

static void ui_row_clear(int x, int y, int w) {
    char buf[48];
    int i = 0;
    if (w > 47) w = 47;
    for (; i < w; i++) buf[i] = ' ';
    buf[i] = '\0';
    vga_screen_puts_at(x, y, buf, C_NORMAL);
}

/* Cache state terakhir agar dashboard tidak menggambar ulang jutaan kali per detik */
static uint32_t last_drawn_sec = 0xFFFFFFFFu;
static int last_drawn_wait = -1;
static int last_drawn_busy = -1;
static int last_drawn_kbd = -1;

static void kas_dashboard_draw(void) {
    int y;

    if (!kas_ui_active) return;

    uint32_t now_tick = timer_get_ticks();
    uint32_t now_sec = now_tick / 100;
    int kbd_active = (uint32_t)(now_tick - kas_kbd_last_tick) < 20;

    /* Jika border sudah ada dan tidak ada perubahan detik/status, istirahatkan CPU */
    if (kas_ui_drawn &&
        now_sec == last_drawn_sec &&
        kas_ui_waiting == last_drawn_wait &&
        kas_ui_busy == last_drawn_busy &&
        kbd_active == last_drawn_kbd) {
        __asm__ volatile("hlt");
        return;
    }

    last_drawn_sec = now_sec;
    last_drawn_wait = kas_ui_waiting;
    last_drawn_busy = kas_ui_busy;
    last_drawn_kbd = kbd_active;

    /* Gambar border sekali saja untuk menghindari flicker/glitch. */
    if (!kas_ui_drawn) {
        vga_screen_box(0, 0, 40, 10, "TRANSAKSI TERBARU", C_USER);
        vga_screen_box(40, 0, 40, 10, "AKTIVITAS THREAD", C_USER);
        ui_text(2, 1, "ID  +/-  NOMINAL     KETERANGAN", 36, C_DIM);
        /* Kolom sejajar: THREAD(42) STATUS(54) CPU(65..68) MEM(71..74) */
        ui_text(42, 1, "THREAD      STATUS      CPU   MEM", 36, C_DIM);
        kas_ui_drawn = 1;
    }

    /* ---- Panel kiri: transaksi terbaru ---- */
    y = 2;
    int ada = 0;
    for (int i = jumlah_data - 1; i >= 0 && y <= 8; i--) {
        if (!buku_kas[i].aktif) continue;
        ada = 1;
        ui_int_left(2, y, buku_kas[i].id, 4, C_NORMAL);
        {
            char tipe[2];
            tipe[0] = buku_kas[i].tipe;
            tipe[1] = '\0';
            ui_text(6, y, tipe, 5, buku_kas[i].tipe == '+' ? C_OK : C_KERNEL);
        }
        ui_int_left(11, y, buku_kas[i].nominal, 12, C_NORMAL);
        ui_text(23, y, buku_kas[i].ket, 15, C_NORMAL);
        y++;
    }
    if (!ada) {
        ui_text(2, 2, "(belum ada transaksi)", 36, C_DIM);
        y = 3;
    }
    while (y <= 8) { ui_row_clear(2, y, 36); y++; }

    /* ---- Panel kanan: aktivitas thread + waktu/memori ---- */
    const char *kbd_state;
    uint8_t kbd_color;
    if (kas_ui_waiting) {
        kbd_state = kbd_active ? "RUNNING" : "WAITING";
        kbd_color = kbd_active ? C_OK : C_WARN;
    } else if (kbd_active) {
        kbd_state = "RUNNING";
        kbd_color = C_OK;
    } else {
        kbd_state = "READY";
        kbd_color = C_USER;
    }

    int used_kb = (int)(memory_get_used() / 1024);

    y = 2;
    /* Kernel */
    ui_text(42, y, "kernel", 12, C_NORMAL);
    ui_text(54, y, "RUNNING", 11, C_OK);
    ui_cpu_time(65, y, now_sec);
    ui_text(69, y, "  ", 2, C_NORMAL);
    ui_mem_kb(71, y, used_kb);
    y++;

    /* Terminal */
    ui_text(42, y, "terminal", 12, C_NORMAL);
    ui_text(54, y, kas_ui_waiting ? "WAITING" : "RUNNING", 11,
            kas_ui_waiting ? C_WARN : C_OK);
    ui_cpu_time(65, y, now_sec);
    ui_text(69, y, "  ", 2, C_NORMAL);
    ui_mem_kb(71, y, used_kb);
    y++;

    /* Keyboard */
    ui_text(42, y, "keyboard", 12, C_NORMAL);
    ui_text(54, y, kbd_state, 11, kbd_color);
    ui_cpu_time(65, y, now_sec);
    ui_text(69, y, "  ", 2, C_NORMAL);
    ui_mem_kb(71, y, 1);
    y++;

    /* Kas */
    {
        const char *kas_state = kas_ui_waiting ? "WAITING" : (kas_ui_busy ? "RUNNING" : "READY");
        uint8_t kas_color = kas_ui_waiting ? C_WARN : (kas_ui_busy ? C_OK : C_USER);
        ui_text(42, y, "kas", 12, C_NORMAL);
        ui_text(54, y, kas_state, 11, kas_color);
        ui_cpu_time(65, y, now_sec);
        ui_text(69, y, "  ", 2, C_NORMAL);
        ui_mem_kb(71, y, used_kb);
        y++;
    }

    /* Thread TCB nyata lainnya */
    {
        int total = task_total();
        for (int i = 0; i < total && y <= 7; i++) {
            tcb_t *t = task_get(i);
            if (!t || t->id == 0) continue;
            ui_text(42, y, t->name[0] ? t->name : "task", 12, C_NORMAL);
            ui_text(54, y, ui_state_text(t->state), 11, ui_state_color(t->state));
            {
                uint32_t elapsed = (now_tick - t->start_tick) / 100;
                uint32_t memk = STACK_SIZE / 1024;
                ui_cpu_time(65, y, elapsed);
                ui_text(69, y, "  ", 2, C_NORMAL);
                ui_mem_kb(71, y, (int)memk);
            }
            y++;
        }
        /* Baris ringkasan memori */
        if (y <= 8) {
            char info[40];
            int p = 0;
            const char *lbl = "Free:";
            while (lbl[p]) { info[p] = lbl[p]; p++; }
            {
                char nbuf[16];
                ui_itoa((int)(memory_get_free() / 1024), nbuf);
                for (int k = 0; nbuf[k] && p < 36; k++) info[p++] = nbuf[k];
            }
            info[p++] = 'K'; info[p++] = '/';
            {
                char nbuf[16];
                ui_itoa((int)(memory_get_total() / 1024), nbuf);
                for (int k = 0; nbuf[k] && p < 36; k++) info[p++] = nbuf[k];
            }
            info[p++] = 'K'; info[p] = '\0';
            ui_text(42, 8, info, 36, C_DIM);
            y = 9;
        }
    }
    while (y <= 8) { ui_row_clear(42, y, 36); y++; }
}

/* =========================================================================
 * SUB-SHELL CATATAN KEUANGAN PRIBADI (WOWIT KAS)
 * ========================================================================= */
void finance_run(void) {
    /* Muat ulang data terbaru dari disk/RAMDisk */
    finance_load_from_ramdisk();

    /* Thread logger dimulai saat aplikasi dibuka */
    int logger_id = task_register_logger_start();
    logbook_set_logger_active(1);
    logbook_add("MASUK", -1, ' ', "Catatan keuangan pribadi dibuka");

    /* Aktifkan layar terbagi: dashboard 10 baris + terminal 15 baris. */
    kas_ui_active = 1;
    kas_ui_waiting = 0;
    kas_ui_busy = 0;
    kas_ui_drawn = 0;
    kas_ui_drawn = 0;
    last_drawn_sec = 0xFFFFFFFFu;
    last_drawn_wait = -1;
    last_drawn_busy = -1;
    last_drawn_kbd = -1;
    kas_kbd_last_tick = timer_get_ticks();
    vga_set_console_top(10);
    vga_clear();
    kas_dashboard_draw();
    keyboard_set_wait_hook(kas_dashboard_draw);

    char choice_buf[16];

    if (protect_get_mode() == MODE_KERNEL) {
        vga_set_color(C_KERNEL);
        vga_puts("=== CATATAN KEUANGAN PRIBADI - WOWIT KAS (mode KERNEL) ===\n");
    } else {
        vga_set_color(C_USER);
        vga_puts("=== CATATAN KEUANGAN PRIBADI - WOWIT KAS (mode USER) ===\n");
    }
    vga_set_color(C_NORMAL);
    vga_puts(" 1. Lihat transaksi\n");
    vga_puts(" 2. Tambah\n");
    vga_puts(" 3. Ubah\n");
    vga_puts(" 4. Hapus\n");
    vga_puts(" 5. Simpan\n");
    vga_puts(" 0. Kembali\n");

    for (;;) {
        if (protect_get_mode() == MODE_KERNEL) {
            vga_set_color(C_KERNEL);
            vga_puts("[KERNEL] # ");
        } else {
            vga_set_color(C_USER);
            vga_puts("[USER] > ");
        }
        vga_set_color(C_NORMAL);

        readline(choice_buf, sizeof(choice_buf));

        if (choice_buf[0] == '0' || choice_buf[0] == 'k' || choice_buf[0] == 'q') {
            vga_set_color(C_KERNEL);
            vga_puts("Keluar dari WOWIT Kas.\n");
            vga_set_color(C_NORMAL);
            logbook_add("KELUAR", -1, ' ', "Catatan keuangan pribadi ditutup");
            task_register_logger_stop(logger_id);
            logbook_set_logger_active(0);
            break;
        }

        kas_ui_busy = 1;
        kas_dashboard_draw();

        if (choice_buf[0] == '1' || choice_buf[0] == 'l') {
            do_lihat();
        } else if (choice_buf[0] == '2' || choice_buf[0] == 't') {
            do_tambah();
        } else if (choice_buf[0] == '3' || choice_buf[0] == 'u') {
            do_ubah();
        } else if (choice_buf[0] == '4' || choice_buf[0] == 'h') {
            do_hapus();
        } else if (choice_buf[0] == '5' || choice_buf[0] == 's') {
            do_simpan();
        } else if (choice_buf[0] == '6') {
            /* Cadangan fitur lama: ekspor laporan tanpa ditampilkan di menu. */
            do_ekspor();
        } else if (choice_buf[0] == '\0') {
            /* Enter kosong: lanjutkan */
            kas_ui_busy = 0;
            continue;
        } else {
            vga_err("Pilihan tidak valid. Silakan pilih 0 - 5.");
        }

        kas_ui_busy = 0;
        kas_dashboard_draw();
    }

    /* Kembalikan terminal penuh untuk menu utama. */
    keyboard_set_wait_hook(0);
    kas_ui_active = 0;
    kas_ui_waiting = 0;
    kas_ui_busy = 0;
    kas_ui_drawn = 0;
    vga_set_console_top(0);
    vga_clear();
}
