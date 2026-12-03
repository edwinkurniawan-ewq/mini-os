
# WOWIT OS
### Mini Bare-Metal x86 Operating System

WOWIT OS adalah proyek sistem operasi edukasional **bare-metal 32-bit untuk arsitektur x86** yang dikembangkan menggunakan bahasa C dan Assembly (NASM). Proyek ini dibuat untuk mempelajari konsep dasar sistem operasi, mulai dari proses booting, penanganan interupsi, penjadwalan task, manajemen memori, sinkronisasi, hingga sistem berkas dan aplikasi sederhana.

Sistem dijalankan melalui emulator QEMU dan dikembangkan tanpa menggunakan standard library C dari sistem operasi host untuk fungsi kernel.

> **Catatan:** WOWIT OS merupakan proyek pembelajaran. User Mode dan Kernel Mode menggunakan mekanisme proteksi internal untuk membatasi akses operasi, bukan isolasi privilege Ring 3 seperti pada sistem operasi modern.

---

## Daftar Isi

- [Fitur Utama](#fitur-utama)
- [Struktur Direktori](#struktur-direktori)
- [Arsitektur Sistem](#arsitektur-sistem)
- [Mode Penggunaan](#mode-penggunaan)
- [Aplikasi WOWIT Kas](#aplikasi-wowit-kas)
- [Penyimpanan Data](#penyimpanan-data)
- [Persyaratan](#persyaratan)
- [Build dan Menjalankan](#build-dan-menjalankan)
- [Pengujian](#pengujian)
- [Dokumentasi AI](#dokumentasi-ai)
- [Tim Pengembang](#tim-pengembang)

---

## Fitur Utama

- **Bootloader:** Proses booting kernel menggunakan Assembly.
- **GDT dan IDT:** Pengaturan Global Descriptor Table dan Interrupt Descriptor Table.
- **Interrupt Handling:** Penanganan interupsi melalui ISR Assembly dan PIC.
- **VGA Text Mode:** Tampilan terminal dengan dukungan warna.
- **Keyboard Driver:** Input keyboard melalui polling PS/2.
- **PIT Timer:** Timer sistem dengan frekuensi 100 Hz.
- **Task Management:** Pengelolaan task menggunakan Task Control Block (TCB).
- **Thread Management:** Pengelolaan thread dan context switching.
- **Round Robin Scheduling:** Penjadwalan preemptive berbasis interupsi timer.
- **Synchronization:** Implementasi mutex dan counting semaphore.
- **Deadlock Detection:** Deteksi deadlock menggunakan wait-for graph.
- **Memory Management:** Pengelolaan kernel heap dan alokasi memori dinamis.
- **Virtual File System:** Sistem berkas sederhana berbasis RAMDisk.
- **ATA Driver:** Penyimpanan permanen melalui ATA PIO 28-bit.
- **Security:** Pengaturan hak akses operasi User Mode.
- **WOWIT Kas:** Aplikasi pencatatan transaksi keuangan sederhana.

---

## Struktur Direktori

Struktur direktori proyek disusun berdasarkan pembagian tanggung jawab setiap komponen sistem operasi.

```text
mini-os/
│
├── boot/
│   ├── boot.asm
│   ├── flush.asm
│   ├── isr.asm
│   └── linker.ld
│
├── drivers/
│   ├── ata.c
│   ├── ata.h
│   ├── keyboard.c
│   ├── timer.c
│   └── vga.c
│
├── kernel/
│   ├── include/
│   │
│   ├── fs/
│   │   └── vfs.c
│   │
│   ├── mem/
│   │   └── memory.c
│   │
│   ├── sched/
│   │   ├── rr.c
│   │   ├── task.c
│   │   ├── thread.c
│   │   └── switch.asm
│   │
│   ├── security/
│   │   └── protect.c
│   │
│   ├── sync/
│   │   └── sync.c
│   │
│   ├── gdt.c
│   ├── idt.c
│   └── main.c
│
├── apps/
│   └── kas/
│       ├── finance.c
│       └── logbook.c
│
├── ui/
│   ├── cli.c
│   └── menu.c
│
├── tests/
│   └── tests.c
│
├── docs/
│   └── AI_USAGE.md
│
├── .gitignore
├── Makefile
└── README.md
```

### Penjelasan Direktori

| Direktori | Fungsi |
|---|---|
| `boot/` | Berisi bootloader, ISR Assembly, flush descriptor, dan linker script. |
| `drivers/` | Berisi driver perangkat keras seperti VGA, keyboard, timer, dan ATA. |
| `kernel/` | Berisi komponen utama sistem operasi. |
| `kernel/include/` | Menyimpan header dan antarmuka internal kernel. |
| `kernel/fs/` | Mengelola Virtual File System. |
| `kernel/mem/` | Mengelola alokasi dan penggunaan memori. |
| `kernel/sched/` | Mengelola task, thread, scheduling, dan context switching. |
| `kernel/security/` | Mengatur mode dan hak akses pengguna. |
| `kernel/sync/` | Mengelola mutex, semaphore, dan deteksi deadlock. |
| `apps/kas/` | Berisi implementasi aplikasi WOWIT Kas dan logbook. |
| `ui/` | Mengelola antarmuka CLI dan menu sistem. |
| `tests/` | Berisi program pengujian subsistem sistem operasi. |
| `docs/` | Menyimpan dokumentasi tambahan proyek. |

### File Hasil Build

Direktori dan file berikut dihasilkan selama proses kompilasi atau eksekusi:

```text
build/
├── boot/
├── drivers/
├── kernel/
├── apps/
├── ui/
├── tests/
├── kernel.exe
└── kernel.bin

disk.img
```

Direktori `build/` berisi hasil kompilasi, sedangkan `disk.img` digunakan sebagai media penyimpanan ATA virtual.

File-file tersebut diabaikan oleh Git melalui `.gitignore`.

---

## Arsitektur Sistem

### 1. Boot dan Inisialisasi Kernel

Proses boot dimulai melalui `boot/boot.asm`. Setelah kernel memperoleh kendali, fungsi `kernel_main()` pada `kernel/main.c` melakukan inisialisasi subsistem.

Urutan inisialisasi meliputi:

1. Inisialisasi VGA.
2. Inisialisasi GDT dan IDT.
3. Inisialisasi manajemen memori.
4. Inisialisasi PIT Timer dan Keyboard.
5. Inisialisasi Thread dan Task Manager.
6. Inisialisasi Synchronization dan Protection.
7. Inisialisasi VFS dan ATA Driver.
8. Inisialisasi Logbook dan Finance.
9. Inisialisasi Round Robin.
10. Inisialisasi CLI dan aktivasi interupsi.

### 2. Task dan Thread Management

Pengelolaan task menggunakan struktur **Task Control Block (TCB)** yang menyimpan informasi mengenai task, termasuk status eksekusinya.

Sistem mendukung:
- Pembuatan dan pengelolaan task.
- Pengelolaan thread.
- Perpindahan konteks menggunakan Assembly.
- Penjadwalan task berdasarkan status READY dan RUNNING.
- Preemptive context switching.

### 3. Round Robin Scheduling

WOWIT OS mengimplementasikan algoritma Round Robin untuk mendistribusikan waktu penggunaan CPU kepada task.

Penjadwalan memanfaatkan interupsi PIT Timer untuk melakukan preemption.

Konfigurasi quantum:
- Default: 5 tick.
- Minimum: 1 tick.
- Maksimum: 1000 tick.
- 1 tick setara dengan 10 ms.

### 4. Synchronization dan Deadlock

Sistem menyediakan beberapa mekanisme sinkronisasi:

- **Mutex:** Melindungi resource bersama dari akses bersamaan.
- **Counting Semaphore:** Mengatur koordinasi antar-thread.
- **Race Condition Testing:** Mengamati masalah perubahan data akibat akses bersamaan.
- **Deadlock Detection:** Mendeteksi siklus ketergantungan resource menggunakan wait-for graph.

Pengujian juga mencakup metode pemulihan deadlock melalui resource ordering dan trylock dengan backoff.

### 5. Memory Management

Modul manajemen memori berada di `kernel/mem/`.

Fungsinya meliputi:
- Alokasi memori dinamis.
- Pelepasan memori.
- Pengelolaan kernel heap.
- Pengujian Out of Memory (OOM).
- Penggabungan blok memori kosong (coalescing).

### 6. Virtual File System

Virtual File System berada di `kernel/fs/`.

VFS menyediakan pengelolaan berkas sederhana menggunakan RAMDisk sebagai media penyimpanan sementara.

### 7. Security dan Protection

Modul proteksi berada di `kernel/security/protect.c`.

Fitur yang tersedia:
- Pengaturan User Mode dan Kernel Mode.
- Pemeriksaan hak akses.
- Pengaturan izin operasi.
- Audit penolakan akses.
- Critical section protection.

Terdapat lima jenis izin operasi:

1. Tambah.
2. Lihat.
3. Ubah.
4. Hapus.
5. Simpan.

---

## Mode Penggunaan

WOWIT OS memiliki dua mode utama yang dapat diakses melalui menu utama.

### Menu Utama

| Pilihan | Fungsi |
|---|---|
| `1` | Menampilkan informasi sistem operasi. |
| `2` | Masuk ke User Mode. |
| `3` | Masuk ke Kernel Mode melalui autentikasi. |

### User Mode

User Mode digunakan untuk menjalankan aplikasi WOWIT Kas.

Pengguna dapat mengelola transaksi keuangan sesuai dengan izin operasi yang diberikan.

### Kernel Mode

Kernel Mode menyediakan menu untuk pengujian dan demonstrasi komponen internal sistem operasi.

| Pilihan | Fitur |
|---|---|
| `1` | Round Robin Scheduling dan preemption. |
| `2` | Pengujian Race Condition dan Mutex. |
| `3` | Pengujian Deadlock. |
| `4` | Pengujian Memory Management. |
| `5` | Pengujian Virtual File System. |
| `6` | Pengaturan Security dan hak akses. |
| `7` | Menampilkan daftar thread. |
| `0` | Kembali ke menu utama. |

---

## Aplikasi WOWIT Kas

WOWIT Kas merupakan aplikasi pencatatan keuangan sederhana yang berjalan di atas WOWIT OS.

Aplikasi ini digunakan sebagai contoh penerapan sistem operasi dalam mengelola aplikasi yang membutuhkan penyimpanan data, sinkronisasi, dan pengelolaan resource.

### Fitur Aplikasi

- Menambahkan transaksi pemasukan.
- Menambahkan transaksi pengeluaran.
- Melihat daftar transaksi.
- Mengubah transaksi berdasarkan ID.
- Menghapus transaksi.
- Menghitung saldo berdasarkan transaksi aktif.
- Menyimpan data transaksi.
- Menampilkan dashboard keuangan.

Aplikasi ini juga digunakan sebagai objek pengujian concurrency, khususnya untuk memperlihatkan penerapan mutex, race condition, dan deadlock.

---

## Penyimpanan Data

WOWIT OS menggunakan dua mekanisme penyimpanan:

| Media | Fungsi | Karakteristik |
|---|---|---|
| RAMDisk VFS | Menyimpan berkas sementara. | Data hilang setelah sistem dimatikan. |
| ATA PIO | Menyimpan data WOWIT Kas secara permanen. | Data tersimpan dalam disk image. |

Sistem menggunakan `disk.img` sebagai media penyimpanan ATA virtual berukuran 1 MB.

Apabila perangkat ATA tidak tersedia, aplikasi akan menggunakan RAMDisk sebagai penyimpanan sementara.

---

## Persyaratan

Sebelum menjalankan proyek, pastikan perangkat pengembangan telah memiliki:

| Software | Fungsi |
|---|---|
| GCC | Kompilasi kode C 32-bit. |
| NASM | Kompilasi Assembly. |
| GNU LD | Linking kernel. |
| GNU objcopy | Konversi hasil linking. |
| GNU Make | Menjalankan proses build. |
| QEMU | Emulasi sistem operasi. |

Toolchain harus mendukung konfigurasi yang digunakan dalam Makefile, termasuk NASM `-f win32` dan linker `ld -m i386pe`.

---

## Build dan Menjalankan

### 1. Clone Repository

```bash
git clone https://github.com/edwinkurniawan-ewq/mini-os.git
```

Masuk ke direktori proyek:

```bash
cd mini-os
```

### 2. Build Kernel

Bersihkan hasil kompilasi sebelumnya:

```bash
make clean
```

Kemudian lakukan kompilasi:

```bash
make
```

Hasil kompilasi akan disimpan di direktori `build/`.

### 3. Membuat Disk Image

```bash
make disk
```

Perintah ini membuat disk image ATA virtual berukuran 1 MB.

**Perhatian:** Perintah `make disk` membuat ulang disk image sehingga data yang tersimpan di image sebelumnya dapat hilang.

### 4. Menjalankan Sistem Operasi

```bash
make run
```

Perintah ini menjalankan WOWIT OS menggunakan emulator QEMU.

### 5. Membersihkan Hasil Build

```bash
make clean
```

Perintah ini membersihkan direktori hasil kompilasi tanpa menghapus `disk.img`.

---

## Pengujian

Pengujian subsistem dilakukan melalui menu Kernel Mode.

Seluruh implementasi test harness berada di `tests/tests.c`.

| Pengujian | Tujuan |
|---|---|
| Preemptive Scheduling | Menguji perpindahan konteks task melalui interupsi timer. |
| Race Condition | Mengamati kehilangan pembaruan akibat akses bersamaan. |
| Mutex | Menguji perlindungan resource bersama. |
| Semaphore | Menguji koordinasi producer dan consumer. |
| Deadlock | Menguji deteksi siklus ketergantungan resource. |
| Memory Management | Menguji alokasi, pelepasan, OOM, dan coalescing. |
| VFS | Menguji operasi berkas pada RAMDisk. |
| Security | Menguji pembatasan hak akses dan audit log. |

---

## Dokumentasi AI

Dalam proses pengembangan WOWIT OS, Generative AI digunakan sebagai alat bantu untuk:

- Perancangan arsitektur modul.
- Diskusi implementasi kernel.
- Debugging kode C dan Assembly.
- Penyusunan test harness.
- Analisis hasil pengujian.
- Penyusunan dokumentasi.

Seluruh hasil bantuan AI tetap ditinjau dan diverifikasi oleh tim pengembang.

Dokumentasi lebih lengkap mengenai penggunaan AI dapat dilihat pada:

[docs/AI_USAGE.md](docs/AI_USAGE.md)

---

## Tim Pengembang

Proyek WOWIT OS dikembangkan sebagai tugas besar mata kuliah Sistem Operasi, Program Studi Informatika, Institut Teknologi Kalimantan.

| No. | Nama | Tanggung Jawab |
|---|---|---|
| 1 | Edwin Kurniawan Eka Julianda | Core, Driver, dan CLI |
| 2 | Muhammad Rasya Semardatu | Thread dan Concurrency |
| 3 | Andika Jusuf Jeremy Mustari | Memory Management dan VFS |

---

**WOWIT OS — Mini Bare-Metal Operating System**
**Informatika, Institut Teknologi Kalimantan**
