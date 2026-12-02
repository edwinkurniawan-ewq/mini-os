#ifndef ATA_H
#define ATA_H

#include <stdint.h>

/* Disk ATA PIO 28-bit untuk penyimpanan permanen buku kas.
 * Layout disk.img (1 MB):
 *   sektor 0      : header (magic, versi, jumlah, ukuran, checksum)
 *   sektor 1..2   : payload kas_store_t
 */
#define ATA_SECTOR_SIZE      512
#define ATA_KAS_MAGIC        "WOWITKAS"
#define ATA_KAS_VERSION      1u
#define ATA_KAS_MAX_PAYLOAD  1024u
#define ATA_KAS_PAYLOAD_LBA  1u

/* 0 = disk ada, -1 = tidak ada / tidak merespons. */
int ata_init(void);
int ata_present(void);

/* PIO 28-bit. 0 = sukses, -1 = timeout/error. */
int ata_read_sector(uint32_t lba, void *buf);
int ata_write_sector(uint32_t lba, const void *buf);

/* Tulis header kosong yang valid (magic/versi/jumlah/checksum). */
int ata_format_kas(void);

/* 0 = sukses. Kode negatif: -1 I/O, -2 magic/versi, -3 ukuran,
 * -4 checksum. */
int ata_read_kas(void *payload, uint32_t max_bytes, uint32_t *out_count);
int ata_write_kas(const void *payload, uint32_t bytes, uint32_t count);

#endif /* ATA_H */
