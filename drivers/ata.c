#include "ata.h"
#include "io.h"
#include <stdint.h>

/* Port I/O ATA primer (master). */
#define ATA_DATA        0x1F0
#define ATA_ERROR       0x1F1
#define ATA_SECCOUNT    0x1F2
#define ATA_LBA0        0x1F3
#define ATA_LBA1        0x1F4
#define ATA_LBA2        0x1F5
#define ATA_DRIVE       0x1F6
#define ATA_STATUS      0x1F7
#define ATA_COMMAND     0x1F7
#define ATA_ALT_STATUS  0x3F6

#define ATA_CMD_READ    0x20
#define ATA_CMD_WRITE   0x30
#define ATA_CMD_FLUSH   0xE7
#define ATA_CMD_IDENTIFY 0xEC

#define ATA_SR_ERR  0x01
#define ATA_SR_DRQ  0x08
#define ATA_SR_DF   0x20
#define ATA_SR_BSY  0x80

#define ATA_TIMEOUT 1000000u

static int disk_present = 0;

/* Beri jeda ~400 ns setelah memilih drive (baca status alternatif 4x). */
static void ata_delay400(void) {
    for (int i = 0; i < 4; i++) (void)inb(ATA_ALT_STATUS);
}

static int ata_wait_not_busy(uint32_t limit) {
    for (uint32_t i = 0; i < limit; i++) {
        uint8_t st = inb(ATA_STATUS);
        if (!(st & ATA_SR_BSY)) return 0;
    }
    return -1;
}

static int ata_wait_drq(uint32_t limit) {
    for (uint32_t i = 0; i < limit; i++) {
        uint8_t st = inb(ATA_STATUS);
        if (st & (ATA_SR_ERR | ATA_SR_DF)) return -1;
        if (!(st & ATA_SR_BSY) && (st & ATA_SR_DRQ)) return 0;
    }
    return -1;
}

int ata_init(void) {
    disk_present = 0;

    outb(ATA_DRIVE, 0xA0);          /* master, LBA */
    ata_delay400();
    outb(ATA_SECCOUNT, 0);
    outb(ATA_LBA0, 0);
    outb(ATA_LBA1, 0);
    outb(ATA_LBA2, 0);
    outb(ATA_COMMAND, ATA_CMD_IDENTIFY);
    ata_delay400();

    if (inb(ATA_STATUS) == 0) return -1;       /* tidak ada drive */
    if (ata_wait_not_busy(ATA_TIMEOUT) != 0) return -1;

    /* Drive non-ATA (mis. ATAPI) punya LBA1/LBA2 != 0. */
    if (inb(ATA_LBA1) != 0 || inb(ATA_LBA2) != 0) return -1;
    if (ata_wait_drq(ATA_TIMEOUT) != 0) return -1;

    /* Kosongkan 256 word data IDENTIFY. */
    for (int i = 0; i < 256; i++) (void)inw(ATA_DATA);

    disk_present = 1;
    return 0;
}

int ata_present(void) {
    return disk_present;
}

int ata_read_sector(uint32_t lba, void *buf) {
    if (!disk_present || !buf || lba > 0x0FFFFFFFu) return -1;

    if (ata_wait_not_busy(ATA_TIMEOUT) != 0) return -1;

    outb(ATA_DRIVE, (uint8_t)(0xE0 | ((lba >> 24) & 0x0F)));
    ata_delay400();
    outb(ATA_SECCOUNT, 1);
    outb(ATA_LBA0, (uint8_t)(lba & 0xFF));
    outb(ATA_LBA1, (uint8_t)((lba >> 8) & 0xFF));
    outb(ATA_LBA2, (uint8_t)((lba >> 16) & 0xFF));
    outb(ATA_COMMAND, ATA_CMD_READ);

    if (ata_wait_drq(ATA_TIMEOUT) != 0) return -1;
    insw(ATA_DATA, buf, ATA_SECTOR_SIZE / 2);
    ata_delay400();
    return 0;
}

int ata_write_sector(uint32_t lba, const void *buf) {
    if (!disk_present || !buf || lba > 0x0FFFFFFFu) return -1;

    if (ata_wait_not_busy(ATA_TIMEOUT) != 0) return -1;

    outb(ATA_DRIVE, (uint8_t)(0xE0 | ((lba >> 24) & 0x0F)));
    ata_delay400();
    outb(ATA_SECCOUNT, 1);
    outb(ATA_LBA0, (uint8_t)(lba & 0xFF));
    outb(ATA_LBA1, (uint8_t)((lba >> 8) & 0xFF));
    outb(ATA_LBA2, (uint8_t)((lba >> 16) & 0xFF));
    outb(ATA_COMMAND, ATA_CMD_WRITE);

    if (ata_wait_drq(ATA_TIMEOUT) != 0) return -1;
    outsw(ATA_DATA, buf, ATA_SECTOR_SIZE / 2);
    ata_delay400();

    outb(ATA_COMMAND, ATA_CMD_FLUSH);
    if (ata_wait_not_busy(ATA_TIMEOUT) != 0) return -1;
    return 0;
}

/* ---- Format & payload kas ----------------------------------------------- */

typedef struct {
    char magic[8];
    uint32_t version;
    uint32_t count;
    uint32_t payload_bytes;
    uint32_t checksum;
    uint8_t reserved[488];
} ata_kas_header_t;

static uint32_t ata_checksum(const uint8_t *data, uint32_t len) {
    uint32_t sum = 0;
    for (uint32_t i = 0; i < len; i++) {
        sum = (sum << 5) - sum + data[i];   /* sum * 31 + byte */
    }
    return sum;
}

int ata_format_kas(void) {
    if (!disk_present) return -1;

    uint8_t header[ATA_SECTOR_SIZE];
    uint8_t zero[ATA_SECTOR_SIZE];

    for (int i = 0; i < ATA_SECTOR_SIZE; i++) {
        header[i] = 0;
        zero[i] = 0;
    }

    ata_kas_header_t *h = (ata_kas_header_t *)header;
    const char *m = ATA_KAS_MAGIC;
    for (int i = 0; i < 8 && m[i]; i++) h->magic[i] = m[i];
    h->version = ATA_KAS_VERSION;
    h->count = 0;
    h->payload_bytes = 0;
    h->checksum = 0;

    /* Payload dikosongkan lebih dulu, header terakhir. */
    if (ata_write_sector(ATA_KAS_PAYLOAD_LBA, zero) != 0) return -1;
    if (ata_write_sector(ATA_KAS_PAYLOAD_LBA + 1, zero) != 0) return -1;
    return ata_write_sector(0, header);
}

int ata_read_kas(void *payload, uint32_t max_bytes, uint32_t *out_count) {
    if (!disk_present || !payload) return -1;

    uint8_t header[ATA_SECTOR_SIZE];
    if (ata_read_sector(0, header) != 0) return -1;

    ata_kas_header_t *h = (ata_kas_header_t *)header;
    const char *m = ATA_KAS_MAGIC;
    for (int i = 0; i < 8; i++) {
        if (h->magic[i] != m[i]) return -2;
    }
    if (h->version != ATA_KAS_VERSION) return -2;

    uint32_t bytes = h->payload_bytes;
    if (bytes == 0) {                       /* disk baru diformat */
        if (out_count) *out_count = 0;
        return 0;
    }
    if (bytes > max_bytes || bytes > ATA_KAS_MAX_PAYLOAD) return -3;

    uint32_t sectors = (bytes + ATA_SECTOR_SIZE - 1) / ATA_SECTOR_SIZE;
    uint8_t *dst = (uint8_t *)payload;
    for (uint32_t s = 0; s < sectors; s++) {
        uint8_t sector[ATA_SECTOR_SIZE];
        if (ata_read_sector(ATA_KAS_PAYLOAD_LBA + s, sector) != 0) {
            return -1;
        }
        uint32_t offset = s * ATA_SECTOR_SIZE;
        uint32_t remain = bytes - offset;
        uint32_t chunk = remain > ATA_SECTOR_SIZE ? ATA_SECTOR_SIZE : remain;
        for (uint32_t i = 0; i < chunk; i++) dst[offset + i] = sector[i];
    }

    if (ata_checksum(dst, bytes) != h->checksum) return -4;
    if (out_count) *out_count = h->count;
    return 0;
}

int ata_write_kas(const void *payload, uint32_t bytes, uint32_t count) {
    if (!disk_present || !payload) return -1;
    if (bytes == 0 || bytes > ATA_KAS_MAX_PAYLOAD) return -3;

    uint32_t sectors = (bytes + ATA_SECTOR_SIZE - 1) / ATA_SECTOR_SIZE;
    const uint8_t *src = (const uint8_t *)payload;

    /* Payload dulu agar header lama tetap menunjuk data yang valid
     * bila penulisan terputus di tengah jalan. */
    for (uint32_t s = 0; s < sectors; s++) {
        uint8_t sector[ATA_SECTOR_SIZE];
        for (int i = 0; i < ATA_SECTOR_SIZE; i++) sector[i] = 0;

        uint32_t offset = s * ATA_SECTOR_SIZE;
        uint32_t remain = bytes - offset;
        uint32_t chunk = remain > ATA_SECTOR_SIZE ? ATA_SECTOR_SIZE : remain;
        for (uint32_t i = 0; i < chunk; i++) sector[i] = src[offset + i];

        if (ata_write_sector(ATA_KAS_PAYLOAD_LBA + s, sector) != 0) return -1;
    }

    /* Sisa sektor payload (bila payload menyusut) dinolkan. */
    for (uint32_t s = sectors; s < ATA_KAS_MAX_PAYLOAD / ATA_SECTOR_SIZE; s++) {
        uint8_t zero[ATA_SECTOR_SIZE];
        for (int i = 0; i < ATA_SECTOR_SIZE; i++) zero[i] = 0;
        if (ata_write_sector(ATA_KAS_PAYLOAD_LBA + s, zero) != 0) return -1;
    }

    uint8_t header[ATA_SECTOR_SIZE];
    for (int i = 0; i < ATA_SECTOR_SIZE; i++) header[i] = 0;

    ata_kas_header_t *h = (ata_kas_header_t *)header;
    const char *m = ATA_KAS_MAGIC;
    for (int i = 0; i < 8 && m[i]; i++) h->magic[i] = m[i];
    h->version = ATA_KAS_VERSION;
    h->count = count;
    h->payload_bytes = bytes;
    h->checksum = ata_checksum(src, bytes);

    return ata_write_sector(0, header);
}
