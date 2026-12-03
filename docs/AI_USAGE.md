
# AI Usage Documentation

Dokumen ini menjelaskan penggunaan AI selama proses pengembangan **WOWIT OS**, sebuah sistem operasi sederhana berbasis kernel x86 32-bit bare-metal. AI digunakan sebagai alat bantu dalam proses perancangan, implementasi, debugging, dokumentasi, dan penyusunan skenario pengujian.

## 1. Informasi Umum

| Item | Keterangan |
| :--- | :--- |
| Proyek | WOWIT OS — Kernel x86 32-bit Bare-Metal |
| Mata Kuliah | Sistem Operasi |
| Ruang Lingkup AI | Perancangan modul, debugging, analisis kode, dokumentasi, dan penyusunan skenario pengujian |
| Bahasa Pemrograman | C dan Assembly |
| Toolchain | GCC, NASM, GNU LD, GNU objcopy, Make, dan QEMU |
| Platform Pengujian | QEMU x86 |
| Tanggung Jawab | Seluruh hasil bantuan AI diperiksa dan divalidasi kembali oleh anggota tim |

AI digunakan sebagai pendukung proses pengembangan, bukan sebagai pengganti pemahaman, pengambilan keputusan, maupun pengujian yang dilakukan oleh tim.

## 2. Area Penggunaan AI

### 2.1 Perancangan Arsitektur dan Struktur Proyek

AI membantu memberikan masukan dalam penyusunan struktur direktori dan pembagian modul agar pengembangan sistem operasi lebih terorganisasi.

Struktur proyek yang digunakan:

```text
mini-os/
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
│   ├── fs/
│   │   └── vfs.c
│   ├── mem/
│   │   └── memory.c
│   ├── sched/
│   │   ├── rr.c
│   │   ├── task.c
│   │   ├── thread.c
│   │   └── switch.asm
│   ├── security/
│   │   └── protect.c
│   ├── sync/
│   │   └── sync.c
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
├── Makefile
└── README.md
```

Pembagian modul tersebut membantu memisahkan tanggung jawab setiap bagian, seperti driver perangkat keras, pengelolaan task, sinkronisasi, memori, sistem berkas, aplikasi, dan antarmuka pengguna.

AI juga membantu menjelaskan hubungan antarmodul melalui header yang tersedia di `kernel/include/`.

### 2.2 Pengembangan Kernel dan Booting

AI digunakan untuk membantu memahami dan melakukan debugging pada mekanisme dasar sistem operasi x86 32-bit.

Beberapa bagian yang mendapatkan bantuan analisis meliputi:

- **GDT (Global Descriptor Table):** membantu memahami segmentasi dasar dan pengaturan segmen kode serta data kernel.
- **IDT (Interrupt Descriptor Table):** membantu memahami penanganan interrupt dan hubungan antara IDT dengan interrupt service routine.
- **ISR (Interrupt Service Routine):** membantu menganalisis kode Assembly pada `boot/isr.asm` untuk menangani interrupt.
- **PIC:** membantu memahami pengaturan interrupt controller.
- **Context Switching:** membantu menganalisis perpindahan eksekusi antar-task melalui `kernel/sched/switch.asm`.
- **Inisialisasi Kernel:** membantu memahami urutan inisialisasi modul pada `kernel/main.c`.

Urutan inisialisasi utama pada `kernel_main()` meliputi:

1. Inisialisasi tampilan VGA.
2. Inisialisasi GDT dan IDT.
3. Inisialisasi memori.
4. Inisialisasi timer dan keyboard.
5. Inisialisasi thread dan task.
6. Inisialisasi sinkronisasi dan proteksi.
7. Inisialisasi VFS dan deteksi perangkat ATA.
8. Inisialisasi aplikasi WOWIT Kas.
9. Inisialisasi Round Robin.
10. Inisialisasi CLI dan pengaktifan interrupt.

AI membantu menjelaskan fungsi setiap tahap, sedangkan implementasi dan pengujian dilakukan oleh tim.

### 2.3 Pengembangan Scheduler dan Thread

AI membantu proses analisis dan debugging pada modul pengelolaan task dan thread yang berada di `kernel/sched/`.

Area yang dibantu meliputi:

- Pengelolaan task melalui Task Control Block (TCB).
- Pengaturan status task, seperti READY, RUNNING, WAITING, dan TERMINATED.
- Pembuatan dan pengelolaan thread.
- Mekanisme context switching.
- Penjadwalan menggunakan algoritma Round Robin.
- Pengaturan quantum untuk menentukan batas waktu eksekusi task.
- Pengujian preemptive scheduling menggunakan interrupt timer.

AI juga membantu menjelaskan hubungan antara timer, scheduler, dan context switching agar mekanisme perpindahan task dapat dipahami dan diuji.

### 2.4 Sinkronisasi dan Penanganan Deadlock

AI digunakan untuk membantu memahami permasalahan concurrency dan sinkronisasi ketika beberapa thread mengakses resource yang sama.

Area pembahasan meliputi:

- Race condition akibat akses resource secara bersamaan.
- Penggunaan mutex untuk melindungi critical section.
- Pengelolaan antrean thread yang menunggu mutex.
- Mekanisme perpindahan kepemilikan mutex ketika dilepaskan.
- Deteksi deadlock menggunakan wait-for graph.
- Pencegahan deadlock melalui resource ordering.
- Pendekatan trylock dan backoff.

Implementasi sinkronisasi terdapat pada `kernel/sync/sync.c`.

Pengujian juga dikaitkan dengan aplikasi WOWIT Kas, misalnya ketika thread pencatatan transaksi dan thread backup mengakses data keuangan serta RAMDisk secara bersamaan.

### 2.5 Manajemen Memori

AI membantu menganalisis pengelolaan memori dinamis pada `kernel/mem/memory.c`.

Pembahasan mencakup:

- Inisialisasi heap.
- Alokasi memori dinamis.
- Pelepasan memori.
- Pengelolaan blok memori yang tersedia.
- Penggabungan blok kosong yang bersebelahan.
- Penanganan kondisi ketika alokasi memori gagal.

Bantuan AI digunakan untuk memahami alur pengelolaan heap dan menemukan kemungkinan kesalahan pada proses alokasi maupun pelepasan memori.

### 2.6 Virtual File System dan Penyimpanan

AI membantu memahami implementasi Virtual File System (VFS) yang terdapat pada `kernel/fs/vfs.c`.

Pembahasan meliputi:

- Pembuatan berkas.
- Pembacaan berkas.
- Pembaruan isi berkas.
- Penghapusan berkas.
- Pengecekan keberadaan berkas.
- Pengelolaan data pada RAMDisk.

Selain itu, AI membantu menganalisis driver ATA PIO pada `drivers/ata.c` untuk memahami hubungan antara kernel dengan media penyimpanan.

Sistem menyediakan RAMDisk sebagai penyimpanan berbasis memori. Apabila perangkat ATA tersedia, aplikasi dapat menggunakan penyimpanan disk untuk mempertahankan data.

### 2.7 Proteksi dan Pengaturan Hak Akses

AI membantu menganalisis modul proteksi pada `kernel/security/protect.c`.

Area yang dibahas meliputi:

- Pengaturan User Mode dan Kernel Mode.
- Pemeriksaan izin operasi.
- Pengaturan hak akses pengguna.
- Pembatasan operasi berdasarkan izin.
- Pencatatan aktivitas terkait proteksi.

Pengaturan izin operasi pada aplikasi mencakup:

1. Tambah.
2. Lihat.
3. Ubah.
4. Hapus.
5. Simpan.

Perlu diperhatikan bahwa mekanisme User Mode dan Kernel Mode pada proyek ini merupakan pengaturan mode dan hak akses pada tingkat perangkat lunak. Mekanisme tersebut bukan isolasi privilege hardware menggunakan Ring 3 dan Ring 0.

### 2.8 Antarmuka Pengguna dan Aplikasi WOWIT Kas

AI membantu proses pengembangan dan perbaikan antarmuka pengguna yang berada pada folder `ui/`.

Area yang dibahas meliputi:

- Tampilan menu utama.
- Command Line Interface (CLI).
- Navigasi User Mode dan Kernel Mode.
- Tampilan informasi sistem.
- Menu pengelolaan fitur kernel.
- Pengaturan izin akses.

AI juga digunakan sebagai alat bantu untuk memahami hubungan aplikasi WOWIT Kas dengan modul kernel lainnya.

Aplikasi yang tersedia berada di `apps/kas/`, meliputi:

- `finance.c`: pengelolaan data dan transaksi keuangan.
- `logbook.c`: pengelolaan catatan atau log aktivitas keuangan.

Aplikasi tersebut menjadi salah satu contoh penggunaan fitur sistem operasi, khususnya manajemen berkas, sinkronisasi, dan penyimpanan data.

### 2.9 Penyusunan Test Harness

AI membantu menyusun dan menganalisis skenario pengujian yang terdapat pada `tests/tests.c`.

Beberapa area pengujian meliputi:

- Race condition pada akses data keuangan.
- Penggunaan mutex untuk menjaga konsistensi data.
- Deteksi deadlock menggunakan wait-for graph.
- Pencegahan deadlock melalui resource ordering.
- Penggunaan trylock dan backoff.
- Pengujian proteksi dan hak akses.
- Pengujian alokasi memori.
- Pengujian operasi Virtual File System.

Hasil pengujian digunakan untuk membandingkan perilaku sistem dengan kondisi yang diharapkan.

## 3. Verifikasi dan Validasi oleh Tim

Setiap saran, potongan kode, maupun hasil analisis dari AI harus diperiksa kembali sebelum digunakan.

Proses validasi dilakukan melalui beberapa tahapan:

1. **Pemeriksaan kode:** anggota tim membaca dan memahami perubahan yang dihasilkan atau disarankan AI.
2. **Build:** melakukan kompilasi menggunakan Makefile untuk memastikan kode dapat dibangun.
3. **Pengujian QEMU:** menjalankan kernel pada emulator QEMU untuk memeriksa proses booting dan perilaku sistem.
4. **Pengujian fitur:** menjalankan fitur yang tersedia melalui menu dan CLI.
5. **Pemeriksaan hasil:** membandingkan keluaran program dengan kondisi yang diharapkan.
6. **Evaluasi:** memperbaiki kesalahan yang ditemukan selama proses pengujian.

Perintah dasar yang digunakan untuk proses build dan pengujian:

```bash
make clean
make
make run
```

Untuk membuat ulang disk image kosong:

```bash
make disk
```

**Catatan:** Perintah `make disk` menghapus `disk.img` sebelumnya dan membuat disk image baru. Data yang tersimpan pada disk image lama dapat hilang.

## 4. Batasan Penggunaan AI

Dalam pengembangan WOWIT OS, terdapat beberapa batasan penggunaan AI:

- AI digunakan sebagai alat bantu, bukan sebagai pengganti pemahaman anggota tim.
- Kode yang dihasilkan AI tidak langsung dianggap benar sebelum diperiksa.
- AI tidak dapat menggantikan pengujian langsung pada emulator maupun perangkat keras.
- Setiap perubahan harus disesuaikan dengan struktur dan kebutuhan proyek.
- Penjelasan teknis dari AI perlu dipahami kembali agar anggota tim mampu mempertanggungjawabkan implementasinya.
- Keputusan akhir mengenai desain, implementasi, dan penerimaan fitur tetap berada pada tim pengembang.

## 5. Kesimpulan

Penggunaan AI membantu mempercepat proses pengembangan WOWIT OS, terutama dalam memahami konsep sistem operasi, menganalisis kode C dan Assembly, melakukan debugging, menyusun skenario pengujian, serta memperbarui dokumentasi.

Meskipun demikian, seluruh implementasi tetap memerlukan pemeriksaan, pemahaman, dan validasi oleh anggota tim. Dengan demikian, AI berperan sebagai alat pendukung selama proses pengembangan, sementara tanggung jawab atas kode dan hasil akhir proyek tetap berada pada tim pengembang.
