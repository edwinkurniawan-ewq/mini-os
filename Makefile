CC      = gcc
AS      = nasm
LD      = ld
OBJCOPY = objcopy
QEMU    = qemu-system-i386

# Semua artefak build (object, dependensi, kernel) dikumpulkan di build/
BUILD   = build

# -mno-sse/-mno-mmx: kernel belum mengaktifkan SSE (CR4.OSFXSR), jadi compiler dilarang
# memakai register xmm/mm (mis. untuk menyalin struct). Tanpa ini CPU crash (#UD -> reboot).
CFLAGS  = -m32 -ffreestanding -fno-stack-protector -fno-builtin -Wall -Wextra -Ikernel/include -Idrivers -pipe -MMD -MP -mno-sse -mno-mmx
ASFLAGS = -f win32
LDFLAGS = -m i386pe --image-base 0x100000 -T boot/linker.ld

TARGET_PE  = $(BUILD)/kernel.exe
TARGET_ELF = $(BUILD)/kernel.bin

# Disk ATA 1 MB untuk penyimpanan permanen buku kas.
DISK = disk.img
QEMU_DRIVE = -drive file=$(DISK),format=raw,if=ide

# wildcard: semua file sumber ikut otomatis, jadi tidak ada yang lupa didaftarkan.
ASM_SOURCES = $(wildcard boot/*.asm) \
              $(wildcard kernel/sched/*.asm)

C_SOURCES   = $(wildcard drivers/*.c) \
              $(wildcard kernel/*.c) \
              $(wildcard kernel/*/*.c) \
              $(wildcard apps/*/*.c) \
              $(wildcard ui/*.c) \
              $(wildcard tests/*.c)

OBJS = $(addprefix $(BUILD)/,$(ASM_SOURCES:.asm=.o) $(C_SOURCES:.c=.o))
DEPS = $(OBJS:.o=.d)

all: $(TARGET_ELF)

$(TARGET_PE): $(OBJS)
	$(LD) $(LDFLAGS) -o $@ $(OBJS)

$(TARGET_ELF): $(TARGET_PE)
	$(OBJCOPY) -O elf32-i386 $< $@

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: %.asm
	@mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) $< -o $@

run: $(TARGET_ELF) $(DISK)
	$(QEMU) -kernel $(TARGET_ELF) $(QEMU_DRIVE)

$(DISK):
	dd if=/dev/zero of=$(DISK) bs=1M count=1

# Paksa disk baru kosong (menghapus data kas sebelumnya).
disk:
	rm -f $(DISK)
	$(MAKE) $(DISK)

clean:
	rm -rf $(BUILD)

-include $(DEPS)

.PHONY: all run clean disk