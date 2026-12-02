# Laporan Perubahan WOWIT OS

Branch: `revisi-ui-menu`
Tanggal: 2 Desember 2026

## 1. Ringkasan

Perombakan dilakukan bertahap dalam 6 fase. Setiap fase membangun ulang kernel
(`make clean && make`) dan di-commit terpisah tanpa mengubah riwayat commit lama.

| Fase | Commit | Isi |
| :--- | :--- | :--- |
| 1 | `3e35384` | Rapikan struktur direktori, Makefile wildcard, hapus `stubs.c` |
| 2 | `0196183` | Dokumentasi verifikasi preemption (`docs/PREEMPTION.md`) |
| 3 | `aa3d311` | Palet warna `C_*`, helper pesan/kotak, tabel kas bergaris |
| 4 | `4b242c0` | Menu utama 1/2/3, menu User/Kas, menu Kernel, prompt berwarna |
| 5 | `1fd90ec` | Hapus total monitor/popup, daftar thread dari TCB asli |
| 6 | `f087db3` | Driver ATA PIO, format/checksum, penyimpanan kas permanen |

## 2. Hasil Build

| Tahap | Error | Warning | Ukuran `build/kernel.bin` |
| :--- | ---: | ---: | ---: |
| Baseline | 0 | 0 | 114.832 byte |
| Akhir Fase 1 | 0 | 0 | 114.740 byte |
| Akhir Fase 5 | 0 | 0 | 104.832 byte |
| Akhir Fase 6 (final) | 0 | 0 | 109.640 byte |

Build final dijalankan dengan `make clean && make`; tidak ada error maupun warning.

## 3. Perubahan Utama

### Struktur
- Source dipindah ke `drivers/`, `kernel/{sched,sync,mem,fs,security}/`,
  `apps/kas/`, `ui/`, dan `tests/`.
- Makefile memakai `wildcard`, sehingga file baru otomatis ikut dikompilasi.
- `kernel/stubs.c` yang kosong dihapus. `disk.img` masuk `.gitignore`.
- Catatan: `build_phase2.log` sempat ikut ter-commit pada Fase 2 dan dihapus pada
  Fase 3 tanpa menulis ulang riwayat.

### Tampilan
- Palet warna baru di `kernel/include/vga.h` (`C_NORMAL`, `C_TITLE`, `C_USER`,
  `C_KERNEL`, `C_OK`, `C_ERR`, `C_DIM`, `C_HILITE`, `C_WARN`).
- Helper `vga_ok`, `vga_err`, `vga_warn`, `vga_puts_at`, `vga_hline`, `vga_box`.
- Tabel kas memakai garis kotak dan kolom rata; kursor berbentuk blok.

### Menu
- Menu utama persis: `1. Info OS`, `2. User Mode`, `3. Kernel Mode`.
- User Mode hanya berisi Kas: Lihat, Tambah, Ubah, Hapus, Simpan, Kembali.
- Kernel Mode berisi 7 item sesuai daftar, dengan `0. Kembali`.
- Prompt `[USER] >` biru dan `[KERNEL] #` merah.
- Input salah menghasilkan pesan error merah.
- Password kernel lama tidak dipakai lagi; akses Kernel Mode lewat menu 3.

### Monitor
- `kernel/monitor.c`, `kernel/include/monitor.h`, seluruh `monitor_*`,
  `VGA_WIDGET_COLS`, dan widget overlay dihapus.
- Tombol TAB/ESC untuk monitor dihapus dari driver keyboard.
- `task_print_threads` membaca snapshot TCB asli (ID, nama, status), bukan
  registry lama.

### Penyimpanan ATA
- `drivers/ata.c` / `drivers/ata.h`: PIO 28-bit, timeout, `ata_init`,
  `ata_read_sector`, `ata_write_sector`.
- Layout disk: sektor 0 header `WOWITKAS` (versi, jumlah, ukuran payload,
  checksum); sektor 1–2 payload kas.
- Disk kosong/belum diformat otomatis diberi header valid.
- Data disimpan ke ATA dan dicerminkan ke RAMDisk (`kas.dat`). Jika disk tidak
  ada, sistem menampilkan peringatan dan memakai RAMDisk sementara.
- Makefile: target `disk` (1 MB), `make run` memakai
  `-drive file=disk.img,format=raw,if=ide`.

## 4. Pengujian Runtime QEMU

Lingkungan: `qemu-system-i386` 11.1.3, boot `-kernel build/kernel.bin`.

| Pengujian | Status | Bukti |
| :--- | :--- | :--- |
| Splash + menu utama tampil | LULUS | Screenshot QEMU |
| Menu `1. Info OS` | LULUS | Screenshot QEMU |
| Menu `2. User Mode` + menu Kas | LULUS | Screenshot QEMU |
| Tambah transaksi (gaji Rp50.000) | LULUS | Pesan sukses "disk ATA" |
| Simpan otomatis ke disk ATA | LULUS | `disk.img` terisi; reboot memuat ulang data |
| Persistensi setelah reboot | LULUS | Transaksi ID #1 dan saldo Rp50.000 muncul lagi |
| Tanpa disk ATA | LULUS | Peringatan "Disk ATA tidak ditemukan" tampil |
| Menu `3. Kernel Mode` + input salah | LULUS | Menu dan pesan error merah tampil |
| Preemption nyata (timing IRQ0) | BELUM DIUJI | Bukti statis ada di `docs/PREEMPTION.md` |
| Uji Round Robin / sync / deadlock / memori / VFS / security | BELUM DIUJI | Menu tampil, eksekusi tiap uji belum dijalankan |
| Izin dimatikan lalu ditolak di User Mode | BELUM DIUJI | Kode penolakan tersedia, belum diuji runtime |

### Temuan dan Perbaikan saat Pengujian
Pengujian reboot pertama dengan disk berisi data sempat memicu
`[EXCEPTION] Interrupt: 6` karena `ata_read_kas` menulis dua sektor (1024 byte)
langsung ke struct 964 byte. Perbaikan: pembacaan memakai buffer sektor sementara
lalu menyalin hanya sejumlah byte payload. Setelah perbaikan, reboot dan pemuatan
data berhasil.

## 5. Hal yang Tidak Diubah

- Nama anggota tim dan NIM tidak diubah.
- Fitur yang sudah berjalan dipertahankan (thread, sync, memori, VFS, logbook,
  uji kas) kecuali monitor yang memang diminta dihapus.
- RAMDisk VFS tetap tersedia dan dipakai sebagai cermin/fallback.
- Riwayat commit lama tidak ditulis ulang.
