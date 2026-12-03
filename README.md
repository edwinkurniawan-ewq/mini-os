# WOWIT OS (Mini Bare-Metal x86 Operating System)

WOWIT OS adalah sistem operasi *bare-metal* 32-bit berbasis arsitektur x86 yang dibangun dari nol menggunakan bahasa C dan Assembly (NASM) tanpa bergantung pada *standard library* sistem operasi host (`stdio.h`, `stdlib.h`, `string.h`). Sistem operasi ini dirancang secara modular dengan dukungan *preemptive multitasking*, manajemen memori dinamis, sistem berkas virtual (RAMDisk), penyimpanan permanen ATA, kontrol hak akses berbasis mode, serta aplikasi pengguna interaktif.

---

## 1. Struktur Direktori & Daftar File

Seluruh kode sumber dipisahkan ke dalam direktori spesifik sesuai subsistem arsitektur sistem operasi, sementara seluruh artefak hasil kompilasi (`.o`, `.d`, `kernel.exe`, `kernel.bin`) diisolasi ke dalam folder `build/`.

```text
mini-os/
├── boot/
│   ├── boot.asm             # Entry point Multiboot & stack kernel
│   ├── flush.asm            # gdt_flush / idt_flush (register GDTR & IDTR)
│   ├── isr.asm              # 256 stub interupsi + tabel alamat handler
│   └── linker.ld            # Tata letak segmen memori kernel
├── build/                   # Output kompilasi (diabaikan Git)
├── drivers/
│   ├── ata.c / ata.h        # Driver ATA PIO 28-bit + format/checksum kas
│   ├── keyboard.c           # Driver keyboard PS/2 (polling) + scroll mouse
│   ├── timer.c              # Driver PIT 100 Hz + tick scheduler
│   └── vga.c                # Driver VGA teks, warna, kotak, dan helper pesan
├── kernel/
│   ├── include/             # Seluruh header antarmuka kernel
│   ├── main.c               # Inisialisasi seluruh subsistem
│   ├── gdt.c                # Global Descriptor Table
│   ├── idt.c                # IDT, remap PIC, dispatch IRQ
│   ├── sched/               # task.c, thread.c, rr.c, switch.asm
│   ├── sync/                # sync.c (mutex, semaphore, deadlock)
│   ├── mem/                 # memory.c (heap dinamis)
│   ├── fs/                  # vfs.c (RAMDisk)
│   └── security/            # protect.c (mode & izin akses)
├── apps/kas/
│   ├── finance.c            # Aplikasi Catatan Keuangan (WOWIT Kas)
│   └── logbook.c            # Buku log aktivitas keuangan
├── ui/
│   ├── menu.c               # Menu utama 1/2/3 dan menu mode
│   └── cli.c                # Input, splash, dan loop antarmuka
├── tests/
│   └── tests.c              # Test harness seluruh subsistem
├── docs/
│   └── PREEMPTION.md        # Bukti alur preemption IRQ0 -> context switch
├── disk.img                 # Disk ATA 1 MB (dibuat oleh make disk/run)
├── .gitignore
└── Makefile                 # wildcard source, build, disk, run
```

---

## 2. Arsitektur Hak Akses (User Mode vs Kernel Mode)

WOWIT OS memisahkan lingkungan eksekusi menjadi dua tingkat hak akses. Perpindahan
mode dilakukan langsung dari menu utama, tanpa kata sandi.

### A. User Mode
* **Status:** Mode bawaan saat sistem selesai *booting*.
* **Akses:** Hanya aplikasi **WOWIT Kas** (catatan keuangan pribadi). Pengujian
  tingkat rendah, penjadwalan CPU, memori, VFS, dan pengaturan izin tidak tersedia.
* **Prompt:** `[USER] >` berwarna biru.
* **Proteksi:** Operasi Kas (lihat/tambah/ubah/hapus/simpan) dapat dimatikan dari
  Kernel Mode. Jika izin dimatikan, User Mode menolak dengan pesan
  `[AKSES DITOLAK]`.

### B. Kernel Mode
* **Cara Akses:** Pilih menu `3. Kernel Mode`, lalu masukkan kata sandi
  (**default: `wowit123`**, maksimal 3 percobaan, input disensor `*`).
* **Prompt:** `[KERNEL] #` berwarna merah.
* **Isi Menu:** Round Robin (CPU preemptive), Mutex, Deadlock, Memori,
  VFS, Security (izin), dan Daftar thread. Pilih `0` untuk kembali ke menu utama.
* **Izin Interaktif:** Pada menu Security, tekan angka `1-5` untuk toggle ON/OFF
  (tambah/lihat/ubah/hapus/simpan), `0` atau Enter untuk kembali.

---

## 3. Daftar Menu & Panduan Penggunaan

Semua menu memakai input **angka + Enter**. Angka yang tidak dikenal akan
menghasilkan pesan kesalahan berwarna merah dan menu dicetak ulang.

### A. Menu Utama
| Pilihan | Fungsi |
| :--- | :--- |
| `1. Info OS` | Identitas sistem, mode aktif, tick timer, heap, RAMDisk, dan status disk ATA. |
| `2. User Mode` | Membuka aplikasi WOWIT Kas (hanya fitur kas). |
| `3. Kernel Mode` | Membuka menu pengujian dan konfigurasi kernel. |

### B. Menu User Mode — WOWIT Kas
Saat masuk User Mode, layar terbagi menjadi tiga bagian:

* **Kiri atas:** panel **Transaksi Terbaru** (ID, tanda `+`/`-`, nominal, keterangan).
* **Kanan atas:** panel **Aktivitas Thread** (`kernel`, `terminal`, `keyboard`, `kas`,
  dan TCB nyata lain bila ada) dengan status `READY`, `RUNNING`, `WAITING`, atau
  `TERMINATED`, plus waktu realtime, pemakaian memori, dan sisa memori.
* **Bawah:** terminal Kas dan prompt `[USER] >`. Status `keyboard` sensitif terhadap I/O nyata.

| Pilihan | Fungsi |
| :--- | :--- |
| `1. Lihat transaksi` | Menampilkan tabel transaksi dan saldo akhir. |
| `2. Tambah` | Mencatat transaksi baru (keterangan, nominal, jenis). |
| `3. Ubah` | Mengubah nominal berdasarkan ID transaksi. |
| `4. Hapus` | Menghapus transaksi berdasarkan ID. |
| `5. Simpan` | Menyimpan data ke disk ATA secara permanen (cadangan RAMDisk tetap dibuat). |
| `0. Kembali` | Kembali ke menu utama. |

Setiap perubahan (tambah/ubah/hapus) juga otomatis disimpan. Seluruh operasi Kas
dilindungi `kas_mutex`. Data yang sama dipakai oleh uji `race`, `sync`, dan
`deadlock` melalui dua resource: `mutex_buku_kas` (tabel di RAM) dan
`mutex_file_vfs` (berkas `kas.dat` di RAMDisk).

### C. Menu Kernel Mode
| Pilihan | Fungsi |
| :--- | :--- |
| `1. Round Robin (CPU preemptive)` | Atur quantum (input user), lalu demo preemption via IRQ0 + pengujian Round Robin. |
| `2. Mutex` | Uji race condition dan sinkronisasi mutex pada data kas. |
| `3. Deadlock` | Skenario dua resource, deteksi *wait-for graph*, lalu pemulihan. |
| `4. Memori` | Uji `kmalloc`/`kfree`, OOM, dan *coalescing*. |
| `5. VFS` | Uji siklus berkas RAMDisk dan tampilkan daftar berkas. |
| `6. Security (izin)` | Toggle izin USER (tambah/lihat/ubah/hapus/simpan) dengan tombol angka 1-5. |
| `7. Daftar thread` | Snapshot TCB asli + log aktivitas thread, waktu realtime, memori pakai, dan sisa memori. |
| `0. Kembali` | Kembali ke menu utama (mode User). |

---

## 4. Penyimpanan Permanen (Disk ATA)

Selain RAMDisk VFS, WOWIT OS memiliki driver ATA PIO 28-bit (`drivers/ata.c`)
untuk menyimpan buku kas ke `disk.img` 1 MB.

* **Layout:** sektor 0 berisi header (`WOWITKAS`, versi, jumlah transaksi, ukuran
  payload, checksum); sektor 1–2 berisi payload `kas_store_t`.
* **Validasi:** magic, versi, ukuran, dan checksum diperiksa saat memuat. Disk
  kosong/belum diformat akan ditulis header valid secara otomatis.
* **Fallback:** bila disk ATA tidak terpasang, sistem menampilkan peringatan dan
  menyimpan sementara ke RAMDisk (`kas.dat`). Data hilang saat reboot.
* **Timeout:** seluruh operasi PIO memakai batas tunggu agar tidak menggantung
  bila perangkat tidak merespons.

---

## 5. Cara Kompilasi & Menjalankan di QEMU

Pastikan toolchain `gcc` (i386/multilib), `nasm`, `ld`, `objcopy`, `dd`, dan
`qemu-system-i386` tersedia (MSYS2/Linux).

```bash
# Build kernel
make clean && make

# Buat disk ATA 1 MB baru (menghapus data kas lama)
make disk

# Jalankan dengan disk ATA terpasang
make run
```

`make run` otomatis membuat `disk.img` bila belum ada dan menjalankan QEMU dengan
`-drive file=disk.img,format=raw,if=ide`. Untuk menguji peringatan disk hilang,
jalankan kernel tanpa opsi `-drive`.

---

## 6. Dokumentasi Penggunaan Generative AI

Dalam proses pengembangan WOWIT OS, perangkat **Generative AI (Google Gemini & OpenCode)** dimanfaatkan sebagai asisten pengembangan dengan batasan dan tanggung jawab berikut:
1. **Perancangan Arsitektur & Modularisasi:** Membantu menyusun pemisahan struktur direktori subsistem kernel, perancangan antarmuka pemisahan User/Kernel Mode, serta desain tata letak menu dan tabel VGA Text Mode.
2. **Debugging Bare-Metal x86:** Membantu menganalisis konvensi pemanggilan fungsi Assembly-C, remapping PIC 8259 agar interupsi timer (IRQ0) tidak berbenturan dengan *polling* PS/2 keyboard/mouse, serta pencegahan *race condition* pada primitif sinkronisasi.
3. **Validasi & Pengujian Manual:** Seluruh kode yang dihasilkan telah diaudit, dikompilasi ulang tanpa *warning*, dan diuji fungsionalitasnya secara langsung oleh tim pengembang melalui emulator QEMU.
