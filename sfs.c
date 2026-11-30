/* sfs.c - Simple File System. Xem sfs.h để biết layout và giới hạn. */
#include "sfs.h"
#include <string.h>

#define SFS_MAGIC        0x31534653u   /* "SFS1" */
#define INODES_PER_BLOCK (SFS_BLOCK_SIZE / sizeof(sfs_inode_t))
#define DIRENT_SIZE      ((uint32_t)sizeof(sfs_dirent_t))
#define PTRS_PER_BLOCK   (SFS_BLOCK_SIZE / sizeof(uint16_t))
#define BITS_PER_BLOCK   (SFS_BLOCK_SIZE * 8u)
#define MAX_FILE_BLOCKS  (SFS_NDIRECT + PTRS_PER_BLOCK)
#define MAX_FILE_SIZE    ((uint32_t)MAX_FILE_BLOCKS * SFS_BLOCK_SIZE)

_Static_assert(sizeof(sfs_inode_t) == 32, "inode phai 32 byte");
_Static_assert(sizeof(sfs_dirent_t) == 32, "dirent phai 32 byte");
_Static_assert(sizeof(sfs_super_t) <= SFS_BLOCK_SIZE, "superblock qua lon");

/* ================= Truy cập block ================= */

static int blk_read(sfs_t *fs, uint32_t b, void *buf)
{
    return fs->dev->read(fs->dev, b, buf) ? SFS_EIO : SFS_OK;
}

static int blk_write(sfs_t *fs, uint32_t b, const void *buf)
{
    return fs->dev->write(fs->dev, b, buf) ? SFS_EIO : SFS_OK;
}

static int blk_zero(sfs_t *fs, uint32_t b)
{
    uint8_t buf[SFS_BLOCK_SIZE];
    memset(buf, 0, sizeof buf);
    return blk_write(fs, b, buf);
}

/* ================= Bitmap ================= */

/* Tìm bit 0 đầu tiên, đặt thành 1, trả về chỉ số trong *out. */
static int bitmap_alloc(sfs_t *fs, uint16_t start, uint16_t nblocks,
                        uint32_t nbits, uint32_t *out)
{
    uint8_t buf[SFS_BLOCK_SIZE];
    for (uint32_t b = 0; b < nblocks; b++) {
        int r = blk_read(fs, start + b, buf);
        if (r) return r;
        for (uint32_t i = 0; i < SFS_BLOCK_SIZE; i++) {
            if (buf[i] == 0xFF) continue;
            for (uint32_t bit = 0; bit < 8; bit++) {
                uint32_t idx = b * BITS_PER_BLOCK + i * 8 + bit;
                if (idx >= nbits) return SFS_ENOSPC;
                if (!(buf[i] & (1u << bit))) {
                    buf[i] |= (uint8_t)(1u << bit);
                    r = blk_write(fs, start + b, buf);
                    if (r) return r;
                    *out = idx;
                    return SFS_OK;
                }
            }
        }
    }
    return SFS_ENOSPC;
}

static int bitmap_set(sfs_t *fs, uint16_t start, uint32_t idx, int value)
{
    uint8_t buf[SFS_BLOCK_SIZE];
    uint32_t blk = start + idx / BITS_PER_BLOCK;
    uint32_t byte = (idx % BITS_PER_BLOCK) / 8, bit = idx % 8;
    int r = blk_read(fs, blk, buf);
    if (r) return r;
    if (value) buf[byte] |= (uint8_t)(1u << bit);
    else       buf[byte] &= (uint8_t)~(1u << bit);
    return blk_write(fs, blk, buf);
}

static int bitmap_count_free(sfs_t *fs, uint16_t start, uint16_t nblocks,
                             uint32_t nbits, uint32_t *out)
{
    uint8_t buf[SFS_BLOCK_SIZE];
    uint32_t n = 0;
    for (uint32_t b = 0; b < nblocks; b++) {
        int r = blk_read(fs, start + b, buf);
        if (r) return r;
        for (uint32_t i = 0; i < BITS_PER_BLOCK; i++) {
            uint32_t idx = b * BITS_PER_BLOCK + i;
            if (idx >= nbits) break;
            if (!(buf[i / 8] & (1u << (i % 8)))) n++;
        }
    }
    *out = n;
    return SFS_OK;
}

static uint32_t data_block_count(const sfs_t *fs)
{
    return fs->sb.block_count - fs->sb.data_start;
}

/* Cấp 1 data block, ghi toàn 0 lên nó. */
static int data_alloc(sfs_t *fs, uint16_t *blk)
{
    uint32_t idx;
    int r = bitmap_alloc(fs, fs->sb.data_bitmap_start, fs->sb.data_bitmap_blocks,
                         data_block_count(fs), &idx);
    if (r) return r;
    *blk = (uint16_t)(fs->sb.data_start + idx);
    return blk_zero(fs, *blk);
}

static int data_free(sfs_t *fs, uint16_t blk)
{
    return bitmap_set(fs, fs->sb.data_bitmap_start, blk - fs->sb.data_start, 0);
}

/* ================= Inode ================= */

static int inode_read(sfs_t *fs, uint16_t inum, sfs_inode_t *ino)
{
    uint8_t buf[SFS_BLOCK_SIZE];
    if (inum >= fs->sb.inode_count) return SFS_EINVAL;
    int r = blk_read(fs, fs->sb.inode_table_start + inum / INODES_PER_BLOCK, buf);
    if (r) return r;
    memcpy(ino, buf + (inum % INODES_PER_BLOCK) * sizeof *ino, sizeof *ino);
    return SFS_OK;
}

static int inode_write(sfs_t *fs, uint16_t inum, const sfs_inode_t *ino)
{
    uint8_t buf[SFS_BLOCK_SIZE];
    uint32_t blk = fs->sb.inode_table_start + inum / INODES_PER_BLOCK;
    if (inum >= fs->sb.inode_count) return SFS_EINVAL;
    int r = blk_read(fs, blk, buf);
    if (r) return r;
    memcpy(buf + (inum % INODES_PER_BLOCK) * sizeof *ino, ino, sizeof *ino);
    return blk_write(fs, blk, buf);
}

static int inode_alloc(sfs_t *fs, uint16_t type, uint16_t *inum)
{
    uint32_t idx;
    int r = bitmap_alloc(fs, fs->sb.inode_bitmap_start, fs->sb.inode_bitmap_blocks,
                         fs->sb.inode_count, &idx);
    if (r) return r;
    sfs_inode_t ino;
    memset(&ino, 0, sizeof ino);
    ino.type = type;
    *inum = (uint16_t)idx;
    return inode_write(fs, *inum, &ino);
}

/* Đổi số thứ tự block trong file -> block vật lý. Nếu alloc != 0 thì cấp
 * block khi chưa có. *out = 0 nghĩa là "lỗ" (đọc ra toàn 0). */
static int bmap(sfs_t *fs, sfs_inode_t *ino, uint32_t n, int alloc, uint16_t *out)
{
    int r;
    if (n < SFS_NDIRECT) {
        if (!ino->direct[n] && alloc) {
            r = data_alloc(fs, &ino->direct[n]);
            if (r) return r;
        }
        *out = ino->direct[n];
        return SFS_OK;
    }
    n -= SFS_NDIRECT;
    if (n >= PTRS_PER_BLOCK) return SFS_EFBIG;
    if (!ino->indirect) {
        if (!alloc) { *out = 0; return SFS_OK; }
        r = data_alloc(fs, &ino->indirect);
        if (r) return r;
    }
    uint16_t ptrs[PTRS_PER_BLOCK];
    r = blk_read(fs, ino->indirect, ptrs);
    if (r) return r;
    if (!ptrs[n] && alloc) {
        r = data_alloc(fs, &ptrs[n]);
        if (r) return r;
        r = blk_write(fs, ino->indirect, ptrs);
        if (r) return r;
    }
    *out = ptrs[n];
    return SFS_OK;
}

/* Giải phóng toàn bộ block của inode, đưa size về 0 (chưa ghi inode). */
static int inode_truncate(sfs_t *fs, sfs_inode_t *ino)
{
    int r;
    for (int i = 0; i < SFS_NDIRECT; i++) {
        if (ino->direct[i]) {
            r = data_free(fs, ino->direct[i]);
            if (r) return r;
            ino->direct[i] = 0;
        }
    }
    if (ino->indirect) {
        uint16_t ptrs[PTRS_PER_BLOCK];
        r = blk_read(fs, ino->indirect, ptrs);
        if (r) return r;
        for (uint32_t i = 0; i < PTRS_PER_BLOCK; i++) {
            if (ptrs[i]) {
                r = data_free(fs, ptrs[i]);
                if (r) return r;
            }
        }
        r = data_free(fs, ino->indirect);
        if (r) return r;
        ino->indirect = 0;
    }
    ino->size = 0;
    return SFS_OK;
}

/* Đọc/ghi dữ liệu của một inode (dùng chung cho file và thư mục). */
static int32_t inode_rw(sfs_t *fs, uint16_t inum, sfs_inode_t *ino, uint32_t off,
                        void *buf, uint32_t len, int write)
{
    uint8_t blk[SFS_BLOCK_SIZE];
    uint32_t done = 0;
    int r = SFS_OK;

    if (!write) {
        if (off >= ino->size) return 0;
        if (len > ino->size - off) len = ino->size - off;
    } else if (off >= MAX_FILE_SIZE && len) {
        return SFS_EFBIG;
    }

    while (done < len) {
        uint32_t pos = off + done;
        uint32_t bo = pos % SFS_BLOCK_SIZE;
        uint32_t chunk = SFS_BLOCK_SIZE - bo;
        if (chunk > len - done) chunk = len - done;
        uint16_t phys;

        r = bmap(fs, ino, pos / SFS_BLOCK_SIZE, write, &phys);
        if (r) break;

        if (write) {
            if (chunk != SFS_BLOCK_SIZE) {          /* ghi một phần block */
                r = blk_read(fs, phys, blk);
                if (r) break;
            }
            memcpy(blk + bo, (const uint8_t *)buf + done, chunk);
            r = blk_write(fs, phys, blk);
            if (r) break;
        } else if (phys == 0) {
            memset((uint8_t *)buf + done, 0, chunk);
        } else {
            r = blk_read(fs, phys, blk);
            if (r) break;
            memcpy((uint8_t *)buf + done, blk + bo, chunk);
        }
        done += chunk;
    }

    if (write) {
        if (off + done > ino->size) ino->size = off + done;
        int r2 = inode_write(fs, inum, ino);
        if (r2 && !r) r = r2;
    }
    if (done > 0) return (int32_t)done;   /* ghi được một phần vẫn trả số byte */
    return r;
}

/* ================= Thư mục ================= */

/* Tìm name trong thư mục. Trả inode con và vị trí entry (byte offset). */
static int dir_lookup(sfs_t *fs, uint16_t dinum, sfs_inode_t *dir, const char *name,
                      uint16_t *child, uint32_t *entry_off)
{
    sfs_dirent_t de;
    if (dir->type != SFS_TYPE_DIR) return SFS_ENOTDIR;
    for (uint32_t off = 0; off < dir->size; off += DIRENT_SIZE) {
        int32_t n = inode_rw(fs, dinum, dir, off, &de, DIRENT_SIZE, 0);
        if (n < 0) return (int)n;
        if (de.name[0] && strncmp(de.name, name, SFS_NAME_MAX + 1) == 0) {
            *child = de.inode;
            if (entry_off) *entry_off = off;
            return SFS_OK;
        }
    }
    return SFS_ENOENT;
}

static int dir_add(sfs_t *fs, uint16_t dinum, sfs_inode_t *dir, const char *name,
                   uint16_t child)
{
    sfs_dirent_t de;
    uint32_t off;
    for (off = 0; off < dir->size; off += DIRENT_SIZE) {   /* tìm slot trống */
        int32_t n = inode_rw(fs, dinum, dir, off, &de, DIRENT_SIZE, 0);
        if (n < 0) return (int)n;
        if (!de.name[0]) break;
    }
    memset(&de, 0, sizeof de);
    de.inode = child;
    strncpy(de.name, name, SFS_NAME_MAX);
    int32_t n = inode_rw(fs, dinum, dir, off, &de, DIRENT_SIZE, 1);
    if (n < 0) return (int)n;
    return n == (int32_t)DIRENT_SIZE ? SFS_OK : SFS_ENOSPC;
}

static int dir_is_empty(sfs_t *fs, uint16_t dinum, sfs_inode_t *dir)
{
    sfs_dirent_t de;
    for (uint32_t off = 0; off < dir->size; off += DIRENT_SIZE) {
        int32_t n = inode_rw(fs, dinum, dir, off, &de, DIRENT_SIZE, 0);
        if (n < 0) return (int)n;
        if (de.name[0]) return 0;
    }
    return 1;
}

/* ================= Đường dẫn ================= */

/* Lấy thành phần kế tiếp của path. Trả độ dài (0 = hết). */
static int next_component(const char **p, char *name)
{
    const char *s = *p;
    int len = 0;
    while (*s == '/') s++;
    while (*s && *s != '/') {
        if (len >= SFS_NAME_MAX) return SFS_ENAMETOOLONG;
        name[len++] = *s++;
    }
    name[len] = '\0';
    *p = s;
    return len;
}

/* Đi tới thư mục cha của thành phần cuối. name = thành phần cuối
 * ("" nếu path là "/"). */
static int resolve_parent(sfs_t *fs, const char *path, uint16_t *parent, char *name)
{
    char comp[SFS_NAME_MAX + 1], next[SFS_NAME_MAX + 1];
    uint16_t cur = SFS_ROOT_INO;
    const char *p = path;

    if (!path || path[0] != '/') return SFS_EINVAL;
    int len = next_component(&p, comp);
    if (len < 0) return len;

    for (;;) {
        int nlen = next_component(&p, next);
        if (nlen < 0) return nlen;
        if (nlen == 0) break;
        /* comp là thư mục trung gian */
        sfs_inode_t dir;
        int r = inode_read(fs, cur, &dir);
        if (r) return r;
        uint16_t child;
        r = dir_lookup(fs, cur, &dir, comp, &child, NULL);
        if (r) return r;
        cur = child;
        memcpy(comp, next, sizeof comp);
    }
    *parent = cur;
    memcpy(name, comp, SFS_NAME_MAX + 1);
    return SFS_OK;
}

static int resolve(sfs_t *fs, const char *path, uint16_t *inum)
{
    char name[SFS_NAME_MAX + 1];
    uint16_t parent;
    int r = resolve_parent(fs, path, &parent, name);
    if (r) return r;
    if (!name[0]) { *inum = SFS_ROOT_INO; return SFS_OK; }
    sfs_inode_t dir;
    r = inode_read(fs, parent, &dir);
    if (r) return r;
    return dir_lookup(fs, parent, &dir, name, inum, NULL);
}

/* ================= Format / Mount ================= */

int sfs_format(sfs_blockdev_t *dev, uint16_t inode_count)
{
    sfs_t fs;
    memset(&fs, 0, sizeof fs);
    fs.dev = dev;

    uint32_t blocks = dev->block_count > 0xFFFF ? 0xFFFF : dev->block_count;
    if (inode_count < 1) return SFS_EINVAL;
    /* làm tròn lên bội số của số inode/block */
    uint32_t ic = ((uint32_t)inode_count + INODES_PER_BLOCK - 1) / INODES_PER_BLOCK
                  * INODES_PER_BLOCK;
    if (ic > 0xFFFF) ic = 0xFFFF / INODES_PER_BLOCK * INODES_PER_BLOCK;

    sfs_super_t *sb = &fs.sb;
    sb->magic = SFS_MAGIC;
    sb->block_count = blocks;
    sb->inode_count = (uint16_t)ic;
    sb->inode_bitmap_start  = 1;
    sb->inode_bitmap_blocks = (uint16_t)((ic + BITS_PER_BLOCK - 1) / BITS_PER_BLOCK);
    sb->data_bitmap_start   = sb->inode_bitmap_start + sb->inode_bitmap_blocks;
    sb->data_bitmap_blocks  = (uint16_t)((blocks + BITS_PER_BLOCK - 1) / BITS_PER_BLOCK);
    sb->inode_table_start   = sb->data_bitmap_start + sb->data_bitmap_blocks;
    sb->inode_table_blocks  = (uint16_t)(ic / INODES_PER_BLOCK);
    sb->data_start          = sb->inode_table_start + sb->inode_table_blocks;
    if ((uint32_t)sb->data_start + 4 > blocks) return SFS_ENOSPC;

    /* xoá vùng metadata */
    for (uint32_t b = 1; b < sb->data_start; b++) {
        int r = blk_zero(&fs, b);
        if (r) return r;
    }

    /* inode 0 = thư mục gốc */
    uint16_t root;
    int r = inode_alloc(&fs, SFS_TYPE_DIR, &root);
    if (r) return r;

    uint8_t buf[SFS_BLOCK_SIZE];
    memset(buf, 0, sizeof buf);
    memcpy(buf, sb, sizeof *sb);
    r = blk_write(&fs, 0, buf);         /* ghi superblock cuối cùng */
    if (r) return r;
    if (dev->sync && dev->sync(dev)) return SFS_EIO;
    return SFS_OK;
}

int sfs_mount(sfs_t *fs, sfs_blockdev_t *dev)
{
    uint8_t buf[SFS_BLOCK_SIZE];
    memset(fs, 0, sizeof *fs);
    fs->dev = dev;
    int r = blk_read(fs, 0, buf);
    if (r) return r;
    memcpy(&fs->sb, buf, sizeof fs->sb);
    if (fs->sb.magic != SFS_MAGIC || fs->sb.block_count > dev->block_count ||
        fs->sb.data_start >= fs->sb.block_count)
        return SFS_ECORRUPT;
    return SFS_OK;
}

int sfs_unmount(sfs_t *fs)
{
    for (int i = 0; i < SFS_MAX_OPEN; i++) fs->fd[i].used = 0;
    if (fs->dev->sync && fs->dev->sync(fs->dev)) return SFS_EIO;
    return SFS_OK;
}

/* ================= File API ================= */

static sfs_file_t *get_fd(sfs_t *fs, int fd)
{
    if (fd < 0 || fd >= SFS_MAX_OPEN || !fs->fd[fd].used) return NULL;
    return &fs->fd[fd];
}

static int is_open(sfs_t *fs, uint16_t inum)
{
    for (int i = 0; i < SFS_MAX_OPEN; i++)
        if (fs->fd[i].used && fs->fd[i].inum == inum) return 1;
    return 0;
}

int sfs_open(sfs_t *fs, const char *path, int flags)
{
    char name[SFS_NAME_MAX + 1];
    uint16_t parent, inum;
    sfs_inode_t dir, ino;

    if (!(flags & SFS_O_RDWR)) return SFS_EINVAL;
    int fd;
    for (fd = 0; fd < SFS_MAX_OPEN && fs->fd[fd].used; fd++) {}
    if (fd == SFS_MAX_OPEN) return SFS_EMFILE;

    int r = resolve_parent(fs, path, &parent, name);
    if (r) return r;
    if (!name[0]) return SFS_EISDIR;
    r = inode_read(fs, parent, &dir);
    if (r) return r;

    r = dir_lookup(fs, parent, &dir, name, &inum, NULL);
    if (r == SFS_ENOENT && (flags & SFS_O_CREAT)) {
        r = inode_alloc(fs, SFS_TYPE_FILE, &inum);
        if (r) return r;
        r = dir_add(fs, parent, &dir, name, inum);
        if (r) {                                   /* hoàn tác inode */
            bitmap_set(fs, fs->sb.inode_bitmap_start, inum, 0);
            return r;
        }
    } else if (r) {
        return r;
    }

    r = inode_read(fs, inum, &ino);
    if (r) return r;
    if (ino.type == SFS_TYPE_DIR) return SFS_EISDIR;

    if ((flags & SFS_O_TRUNC) && (flags & SFS_O_WRONLY) && ino.size) {
        r = inode_truncate(fs, &ino);
        if (r) return r;
        r = inode_write(fs, inum, &ino);
        if (r) return r;
    }

    fs->fd[fd].used = 1;
    fs->fd[fd].flags = (uint8_t)flags;
    fs->fd[fd].inum = inum;
    fs->fd[fd].pos = 0;
    return fd;
}

int32_t sfs_read(sfs_t *fs, int fd, void *buf, uint32_t len)
{
    sfs_file_t *f = get_fd(fs, fd);
    sfs_inode_t ino;
    if (!f || !(f->flags & SFS_O_RDONLY)) return SFS_EBADF;
    int r = inode_read(fs, f->inum, &ino);
    if (r) return r;
    int32_t n = inode_rw(fs, f->inum, &ino, f->pos, buf, len, 0);
    if (n > 0) f->pos += (uint32_t)n;
    return n;
}

int32_t sfs_write(sfs_t *fs, int fd, const void *buf, uint32_t len)
{
    sfs_file_t *f = get_fd(fs, fd);
    sfs_inode_t ino;
    if (!f || !(f->flags & SFS_O_WRONLY)) return SFS_EBADF;
    int r = inode_read(fs, f->inum, &ino);
    if (r) return r;
    if (f->flags & SFS_O_APPEND) f->pos = ino.size;
    int32_t n = inode_rw(fs, f->inum, &ino, f->pos, (void *)buf, len, 1);
    if (n > 0) f->pos += (uint32_t)n;
    return n;
}

int32_t sfs_seek(sfs_t *fs, int fd, int32_t off, int whence)
{
    sfs_file_t *f = get_fd(fs, fd);
    if (!f) return SFS_EBADF;
    int64_t base;
    if (whence == SFS_SEEK_SET) base = 0;
    else if (whence == SFS_SEEK_CUR) base = f->pos;
    else if (whence == SFS_SEEK_END) {
        sfs_inode_t ino;
        int r = inode_read(fs, f->inum, &ino);
        if (r) return r;
        base = ino.size;
    } else return SFS_EINVAL;
    int64_t np = base + off;
    if (np < 0 || np > (int64_t)MAX_FILE_SIZE) return SFS_EINVAL;
    f->pos = (uint32_t)np;
    return (int32_t)np;
}

int sfs_close(sfs_t *fs, int fd)
{
    sfs_file_t *f = get_fd(fs, fd);
    if (!f) return SFS_EBADF;
    f->used = 0;
    if (fs->dev->sync && fs->dev->sync(fs->dev)) return SFS_EIO;
    return SFS_OK;
}

/* ================= Thư mục API ================= */

int sfs_mkdir(sfs_t *fs, const char *path)
{
    char name[SFS_NAME_MAX + 1];
    uint16_t parent, inum;
    sfs_inode_t dir;
    int r = resolve_parent(fs, path, &parent, name);
    if (r) return r;
    if (!name[0]) return SFS_EEXIST;
    r = inode_read(fs, parent, &dir);
    if (r) return r;
    r = dir_lookup(fs, parent, &dir, name, &inum, NULL);
    if (r == SFS_OK) return SFS_EEXIST;
    if (r != SFS_ENOENT) return r;
    r = inode_alloc(fs, SFS_TYPE_DIR, &inum);
    if (r) return r;
    r = dir_add(fs, parent, &dir, name, inum);
    if (r) bitmap_set(fs, fs->sb.inode_bitmap_start, inum, 0);
    return r;
}

int sfs_remove(sfs_t *fs, const char *path)
{
    char name[SFS_NAME_MAX + 1];
    uint16_t parent, inum;
    uint32_t entry_off;
    sfs_inode_t dir, ino;

    int r = resolve_parent(fs, path, &parent, name);
    if (r) return r;
    if (!name[0]) return SFS_EBUSY;                 /* không xoá được "/" */
    r = inode_read(fs, parent, &dir);
    if (r) return r;
    r = dir_lookup(fs, parent, &dir, name, &inum, &entry_off);
    if (r) return r;
    r = inode_read(fs, inum, &ino);
    if (r) return r;

    if (ino.type == SFS_TYPE_DIR) {
        r = dir_is_empty(fs, inum, &ino);
        if (r < 0) return r;
        if (!r) return SFS_ENOTEMPTY;
    }
    if (is_open(fs, inum)) return SFS_EBUSY;

    /* Thứ tự: gỡ entry trước, rồi mới giải phóng. Nếu mất điện giữa chừng
     * thì chỉ rò rỉ block chứ không có entry trỏ vào inode đã free. */
    sfs_dirent_t empty;
    memset(&empty, 0, sizeof empty);
    int32_t n = inode_rw(fs, parent, &dir, entry_off, &empty, DIRENT_SIZE, 1);
    if (n < 0) return (int)n;

    r = inode_truncate(fs, &ino);
    if (r) return r;
    ino.type = SFS_TYPE_FREE;
    r = inode_write(fs, inum, &ino);
    if (r) return r;
    return bitmap_set(fs, fs->sb.inode_bitmap_start, inum, 0);
}

int sfs_stat(sfs_t *fs, const char *path, sfs_stat_t *st)
{
    uint16_t inum;
    sfs_inode_t ino;
    int r = resolve(fs, path, &inum);
    if (r) return r;
    r = inode_read(fs, inum, &ino);
    if (r) return r;
    st->inum = inum;
    st->type = ino.type;
    st->size = ino.size;
    return SFS_OK;
}

int sfs_listdir(sfs_t *fs, const char *path, sfs_dir_cb cb, void *ctx)
{
    uint16_t dinum;
    sfs_inode_t dir, ino;
    sfs_dirent_t de;
    int r = resolve(fs, path, &dinum);
    if (r) return r;
    r = inode_read(fs, dinum, &dir);
    if (r) return r;
    if (dir.type != SFS_TYPE_DIR) return SFS_ENOTDIR;

    for (uint32_t off = 0; off < dir.size; off += DIRENT_SIZE) {
        int32_t n = inode_rw(fs, dinum, &dir, off, &de, DIRENT_SIZE, 0);
        if (n < 0) return (int)n;
        if (!de.name[0]) continue;
        r = inode_read(fs, de.inode, &ino);
        if (r) return r;
        sfs_stat_t st = { de.inode, ino.type, ino.size };
        de.name[SFS_NAME_MAX] = '\0';
        if (cb(de.name, &st, ctx)) break;           /* cb trả != 0 để dừng */
    }
    return SFS_OK;
}

int sfs_statfs(sfs_t *fs, uint32_t *free_blocks, uint32_t *free_inodes)
{
    int r = bitmap_count_free(fs, fs->sb.data_bitmap_start, fs->sb.data_bitmap_blocks,
                              data_block_count(fs), free_blocks);
    if (r) return r;
    return bitmap_count_free(fs, fs->sb.inode_bitmap_start, fs->sb.inode_bitmap_blocks,
                             fs->sb.inode_count, free_inodes);
}

const char *sfs_strerror(int err)
{
    switch (err) {
    case SFS_OK:           return "OK";
    case SFS_EIO:          return "I/O error";
    case SFS_ENOENT:       return "No such file or directory";
    case SFS_EEXIST:       return "Already exists";
    case SFS_ENOSPC:       return "No space left";
    case SFS_ENOTDIR:      return "Not a directory";
    case SFS_EISDIR:       return "Is a directory";
    case SFS_ENOTEMPTY:    return "Directory not empty";
    case SFS_EINVAL:       return "Invalid argument";
    case SFS_EBADF:        return "Bad file descriptor";
    case SFS_EMFILE:       return "Too many open files";
    case SFS_EFBIG:        return "File too large";
    case SFS_ENAMETOOLONG: return "Name too long";
    case SFS_EBUSY:        return "Busy";
    case SFS_ECORRUPT:     return "Corrupted superblock";
    default:               return "Unknown error";
    }
}
