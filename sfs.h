/*
 * sfs.h - Simple File System: file system nhỏ cho hệ nhúng.
 *
 * Layout trên đĩa (block 512 byte):
 *
 *   | block 0    | inode bitmap | data bitmap | inode table | data blocks ... |
 *   | superblock |
 *
 * - Không dùng malloc. Mọi trạng thái nằm trong sfs_t (bạn tự cấp phát tĩnh).
 * - Mỗi inode 32 byte: 10 con trỏ trực tiếp + 1 con trỏ gián tiếp
 *   => file tối đa (10 + 256) * 512 = 136192 byte.
 * - Thư mục là file chứa các entry 32 byte (tên tối đa 29 ký tự).
 * - Hỗ trợ thư mục con, đường dẫn dạng "/a/b/c.txt".
 * - Số block tối đa 65535 (con trỏ block 16 bit) => đĩa tối đa ~32 MB.
 * - Giả định CPU little-endian (ARM Cortex-M, x86 đều OK).
 */
#ifndef SFS_H
#define SFS_H

#include <stdint.h>
#include "blockdev.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SFS_NAME_MAX   29     /* độ dài tên file tối đa */
#define SFS_NDIRECT    10     /* số con trỏ block trực tiếp trong inode */
#define SFS_MAX_OPEN   8      /* số file mở cùng lúc */
#define SFS_ROOT_INO   0

/* Mã lỗi (luôn âm) */
enum {
    SFS_OK           = 0,
    SFS_EIO          = -1,  /* lỗi đọc/ghi thiết bị */
    SFS_ENOENT       = -2,  /* không tìm thấy */
    SFS_EEXIST       = -3,  /* đã tồn tại */
    SFS_ENOSPC       = -4,  /* hết block hoặc hết inode */
    SFS_ENOTDIR      = -5,
    SFS_EISDIR       = -6,
    SFS_ENOTEMPTY    = -7,
    SFS_EINVAL       = -8,
    SFS_EBADF        = -9,
    SFS_EMFILE       = -10, /* quá nhiều file đang mở */
    SFS_EFBIG        = -11, /* file vượt kích thước tối đa */
    SFS_ENAMETOOLONG = -12,
    SFS_EBUSY        = -13, /* file đang mở, không xoá được */
    SFS_ECORRUPT     = -14  /* superblock sai magic */
};

/* Cờ cho sfs_open */
#define SFS_O_RDONLY  0x01
#define SFS_O_WRONLY  0x02
#define SFS_O_RDWR    (SFS_O_RDONLY | SFS_O_WRONLY)
#define SFS_O_CREAT   0x04
#define SFS_O_TRUNC   0x08
#define SFS_O_APPEND  0x10

#define SFS_SEEK_SET  0
#define SFS_SEEK_CUR  1
#define SFS_SEEK_END  2

#define SFS_TYPE_FREE 0
#define SFS_TYPE_FILE 1
#define SFS_TYPE_DIR  2

/* ---------- Cấu trúc trên đĩa ---------- */
typedef struct {
    uint32_t magic;
    uint32_t block_count;
    uint16_t inode_count;
    uint16_t inode_bitmap_start, inode_bitmap_blocks;
    uint16_t data_bitmap_start,  data_bitmap_blocks;
    uint16_t inode_table_start,  inode_table_blocks;
    uint16_t data_start;
} sfs_super_t;

typedef struct {
    uint32_t size;
    uint16_t type;
    uint16_t reserved0;
    uint16_t direct[SFS_NDIRECT];
    uint16_t indirect;
    uint16_t reserved1;
} sfs_inode_t;                      /* 32 byte */

typedef struct {
    uint16_t inode;
    char     name[SFS_NAME_MAX + 1]; /* name[0] == 0 nghĩa là entry trống */
} sfs_dirent_t;                     /* 32 byte */

/* ---------- Trạng thái trong RAM ---------- */
typedef struct {
    uint8_t  used;
    uint8_t  flags;
    uint16_t inum;
    uint32_t pos;
} sfs_file_t;

typedef struct {
    sfs_blockdev_t *dev;
    sfs_super_t     sb;
    sfs_file_t      fd[SFS_MAX_OPEN];
} sfs_t;

typedef struct {
    uint16_t inum;
    uint16_t type;
    uint32_t size;
} sfs_stat_t;

/* ---------- API ---------- */
int     sfs_format(sfs_blockdev_t *dev, uint16_t inode_count);
int     sfs_mount(sfs_t *fs, sfs_blockdev_t *dev);
int     sfs_unmount(sfs_t *fs);

int     sfs_open(sfs_t *fs, const char *path, int flags);   /* trả fd >= 0 */
int32_t sfs_read(sfs_t *fs, int fd, void *buf, uint32_t len);
int32_t sfs_write(sfs_t *fs, int fd, const void *buf, uint32_t len);
int32_t sfs_seek(sfs_t *fs, int fd, int32_t off, int whence);
int     sfs_close(sfs_t *fs, int fd);

int     sfs_mkdir(sfs_t *fs, const char *path);
int     sfs_remove(sfs_t *fs, const char *path);   /* file hoặc thư mục rỗng */
int     sfs_stat(sfs_t *fs, const char *path, sfs_stat_t *st);

typedef int (*sfs_dir_cb)(const char *name, const sfs_stat_t *st, void *ctx);
int     sfs_listdir(sfs_t *fs, const char *path, sfs_dir_cb cb, void *ctx);

int     sfs_statfs(sfs_t *fs, uint32_t *free_blocks, uint32_t *free_inodes);

const char *sfs_strerror(int err);

#ifdef __cplusplus
}
#endif

#endif
