# Status Preemption Round Robin WOWIT OS

## Kesimpulan

Scheduler Round Robin di WOWIT OS **bukan simulasi**. Perpindahan thread
dipicu oleh interupsi timer hardware PIT (IRQ0) melalui IDT/PIC, lalu masuk
ke rutin context switch di `kernel/sched/switch.asm`.

## Bukti jalur kode

1. `kernel/main.c` memanggil `gdt_init()`, `idt_init()`, `timer_init()`, lalu
   menyalakan interupsi dengan `sti` setelah semua subsistem siap.
2. `drivers/timer.c` mengatur PIT channel 0 pada mode 2 (rate generator),
   frekuensi 100 Hz.
3. `kernel/idt.c` melakukan remap PIC 8259: IRQ0 menjadi vektor 32, lalu
   memasang seluruh vektor ke `isr_table` dan meng-unmask IRQ0 saja.
4. `boot/isr.asm` menyimpan register lengkap, memanggil `_irq_dispatch`,
   lalu memulihkan register dan `iretd`.
5. `kernel/idt.c` pada vektor 32 memanggil `timer_tick()`.
6. `drivers/timer.c` menambah tick; setiap `rr_get_quantum()` tick memanggil
   `schedule()`.
7. `kernel/sched/task.c` memilih TCB READY berikutnya secara Round Robin lalu
   memanggil `context_switch()`.
8. `kernel/sched/switch.asm` menyimpan `esp` task lama dan memuat `esp` task
   baru. Stack task baru sudah berisi frame interupsi, sehingga kembali lewat
   `_isr_restore` dan `iretd`.

## Cara menguji

Di Kernel Mode, jalankan `preempt-test` (atau menu Kernel nomor 1). Dua thread
CPU-bound berjalan tanpa `task_yield()` manual. Jika preemption berjalan,
kedua thread selesai dan jejak context switch menunjukkan pergantian T1/T2.

## Catatan kejujuran

Bukti di atas berasal dari pembacaan jalur kode dan build yang lulus.
Pengujian runtime QEMU dicatat terpisah di `LAPORAN_PERUBAHAN.md`.
