/* ramdisk.c - Block device chạy trên RAM, dùng để test trên PC. */
#include "blockdev.h"
#include <string.h>

static int rd_read(sfs_blockdev_t *dev, uint32_t block, void *buf)
{
    if (block >= dev->block_count) return -1;
    memcpy(buf, (uint8_t *)dev->ctx + (size_t)block * SFS_BLOCK_SIZE, SFS_BLOCK_SIZE);
    return 0;
}

static int rd_write(sfs_blockdev_t *dev, uint32_t block, const void *buf)
{
    if (block >= dev->block_count) return -1;
    memcpy((uint8_t *)dev->ctx + (size_t)block * SFS_BLOCK_SIZE, buf, SFS_BLOCK_SIZE);
    return 0;
}

void ramdisk_init(sfs_blockdev_t *dev, void *mem, uint32_t block_count)
{
    dev->block_count = block_count;
    dev->read = rd_read;
    dev->write = rd_write;
    dev->sync = NULL;
    dev->ctx = mem;
}
