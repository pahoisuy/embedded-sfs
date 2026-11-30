/*
 * blockdev.h - Lớp trừu tượng thiết bị khối (block device).
 *
 * File system chỉ nói chuyện với phần cứng qua struct này. Trên PC ta dùng
 * RAM disk (ramdisk.c). Trên MCU bạn chỉ cần viết 3 hàm read/write/sync
 * cho SD card, SPI flash, EEPROM... là chạy được.
 */
#ifndef BLOCKDEV_H
#define BLOCKDEV_H

#include <stdint.h>

#define SFS_BLOCK_SIZE 512u

typedef struct sfs_blockdev {
    uint32_t block_count;                 /* tổng số block của thiết bị */
    /* Trả 0 nếu OK, khác 0 nếu lỗi. buf luôn dài SFS_BLOCK_SIZE byte. */
    int (*read)(struct sfs_blockdev *dev, uint32_t block, void *buf);
    int (*write)(struct sfs_blockdev *dev, uint32_t block, const void *buf);
    int (*sync)(struct sfs_blockdev *dev); /* có thể NULL */
    void *ctx;                            /* dữ liệu riêng của driver */
} sfs_blockdev_t;

/* RAM disk: mem phải có ít nhất block_count * SFS_BLOCK_SIZE byte. */
void ramdisk_init(sfs_blockdev_t *dev, void *mem, uint32_t block_count);

#endif
