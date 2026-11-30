/* test_sfs.c - Test SFS trên RAM disk 1 MB. Build: make && ./test_sfs */
#include "sfs.h"
#include <stdio.h>
#include <string.h>

#define DISK_BLOCKS 2048                     /* 2048 * 512 = 1 MB */
static uint8_t disk_mem[DISK_BLOCKS * SFS_BLOCK_SIZE];
static uint8_t big_w[140000], big_r[140000];

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)
#define CHECK_EQ(a, b) do { long _a = (long)(a), _b = (long)(b); if (_a != _b) { \
    printf("  FAIL %s:%d: %s = %ld (%s), mong doi %ld\n", __FILE__, __LINE__, #a, _a, \
           _a < 0 ? sfs_strerror((int)_a) : "", _b); failures++; } } while (0)

static int print_entry(const char *name, const sfs_stat_t *st, void *ctx)
{
    (void)ctx;
    printf("    %-4s %-20s %6u byte\n", st->type == SFS_TYPE_DIR ? "DIR" : "FILE",
           name, (unsigned)st->size);
    return 0;
}

int main(void)
{
    sfs_blockdev_t dev;
    sfs_t fs;
    sfs_stat_t st;
    uint32_t free0, ifree0, freeb, freei;
    char buf[128];
    int fd;

    ramdisk_init(&dev, disk_mem, DISK_BLOCKS);

    printf("[1] format + mount\n");
    CHECK_EQ(sfs_format(&dev, 64), SFS_OK);
    CHECK_EQ(sfs_mount(&fs, &dev), SFS_OK);
    CHECK_EQ(sfs_statfs(&fs, &free0, &ifree0), SFS_OK);
    printf("    data_start=%u, free blocks=%u, free inodes=%u\n",
           fs.sb.data_start, (unsigned)free0, (unsigned)ifree0);

    printf("[2] mkdir + tao file + ghi/doc\n");
    CHECK_EQ(sfs_mkdir(&fs, "/etc"), SFS_OK);
    CHECK_EQ(sfs_mkdir(&fs, "/etc"), SFS_EEXIST);
    fd = sfs_open(&fs, "/etc/config.txt", SFS_O_RDWR | SFS_O_CREAT);
    CHECK(fd >= 0);
    const char *msg = "baudrate=115200\nmode=8N1\n";
    CHECK_EQ(sfs_write(&fs, fd, msg, (uint32_t)strlen(msg)), strlen(msg));
    CHECK_EQ(sfs_seek(&fs, fd, 0, SFS_SEEK_SET), 0);
    memset(buf, 0, sizeof buf);
    CHECK_EQ(sfs_read(&fs, fd, buf, sizeof buf), strlen(msg));
    CHECK(strcmp(buf, msg) == 0);
    CHECK_EQ(sfs_close(&fs, fd), SFS_OK);

    printf("[3] append\n");
    fd = sfs_open(&fs, "/etc/config.txt", SFS_O_WRONLY | SFS_O_APPEND);
    CHECK_EQ(sfs_write(&fs, fd, "parity=none\n", 12), 12);
    sfs_close(&fs, fd);
    CHECK_EQ(sfs_stat(&fs, "/etc/config.txt", &st), SFS_OK);
    CHECK_EQ(st.size, strlen(msg) + 12);

    printf("[4] file lon (dung block gian tiep) + ghi qua gioi han\n");
    for (size_t i = 0; i < sizeof big_w; i++) big_w[i] = (uint8_t)(i * 7 + (i >> 9));
    fd = sfs_open(&fs, "/log.bin", SFS_O_RDWR | SFS_O_CREAT | SFS_O_TRUNC);
    CHECK(fd >= 0);
    /* max = (10 + 256) * 512 = 136192, ghi 140000 -> chỉ ghi được 136192 */
    CHECK_EQ(sfs_write(&fs, fd, big_w, sizeof big_w), 136192);
    CHECK_EQ(sfs_write(&fs, fd, big_w, 1), SFS_EFBIG);
    CHECK_EQ(sfs_seek(&fs, fd, 0, SFS_SEEK_SET), 0);
    CHECK_EQ(sfs_read(&fs, fd, big_r, sizeof big_r), 136192);
    CHECK(memcmp(big_w, big_r, 136192) == 0);
    /* đọc giữa chừng, không thẳng hàng block */
    CHECK_EQ(sfs_seek(&fs, fd, 5000, SFS_SEEK_SET), 5000);
    CHECK_EQ(sfs_read(&fs, fd, big_r, 1234), 1234);
    CHECK(memcmp(big_w + 5000, big_r, 1234) == 0);
    sfs_close(&fs, fd);

    printf("[5] file thua (sparse): seek xa roi ghi, phan giua doc ra 0\n");
    fd = sfs_open(&fs, "/sparse", SFS_O_RDWR | SFS_O_CREAT);
    CHECK_EQ(sfs_seek(&fs, fd, 3000, SFS_SEEK_SET), 3000);
    CHECK_EQ(sfs_write(&fs, fd, "X", 1), 1);
    CHECK_EQ(sfs_seek(&fs, fd, 1000, SFS_SEEK_SET), 1000);
    memset(buf, 0xAA, sizeof buf);
    CHECK_EQ(sfs_read(&fs, fd, buf, 10), 10);
    CHECK(buf[0] == 0 && buf[9] == 0);
    sfs_close(&fs, fd);

    printf("[6] liet ke thu muc\n");
    printf("  /\n");
    CHECK_EQ(sfs_listdir(&fs, "/", print_entry, NULL), SFS_OK);
    printf("  /etc\n");
    CHECK_EQ(sfs_listdir(&fs, "/etc", print_entry, NULL), SFS_OK);

    printf("[7] remount: du lieu con nguyen\n");
    CHECK_EQ(sfs_unmount(&fs), SFS_OK);
    CHECK_EQ(sfs_mount(&fs, &dev), SFS_OK);
    fd = sfs_open(&fs, "/etc/config.txt", SFS_O_RDONLY);
    memset(buf, 0, sizeof buf);
    CHECK_EQ(sfs_read(&fs, fd, buf, sizeof buf), strlen(msg) + 12);
    CHECK(strncmp(buf, msg, strlen(msg)) == 0);
    sfs_close(&fs, fd);

    printf("[8] cac truong hop loi\n");
    CHECK_EQ(sfs_open(&fs, "/khong_co", SFS_O_RDONLY), SFS_ENOENT);
    CHECK_EQ(sfs_open(&fs, "/etc", SFS_O_RDONLY), SFS_EISDIR);
    CHECK_EQ(sfs_open(&fs, "/etc/config.txt/x", SFS_O_RDONLY), SFS_ENOTDIR);
    CHECK_EQ(sfs_remove(&fs, "/etc"), SFS_ENOTEMPTY);
    CHECK_EQ(sfs_open(&fs, "/ten_file_nay_dai_hon_29_ky_tu_nhe", SFS_O_RDWR | SFS_O_CREAT),
             SFS_ENAMETOOLONG);
    fd = sfs_open(&fs, "/log.bin", SFS_O_RDONLY);
    CHECK_EQ(sfs_remove(&fs, "/log.bin"), SFS_EBUSY);
    CHECK_EQ(sfs_write(&fs, fd, "x", 1), SFS_EBADF);   /* mở RDONLY */
    sfs_close(&fs, fd);

    printf("[9] xoa het -> block/inode tra ve dung nhu ban dau\n");
    CHECK_EQ(sfs_remove(&fs, "/etc/config.txt"), SFS_OK);
    CHECK_EQ(sfs_remove(&fs, "/etc"), SFS_OK);
    CHECK_EQ(sfs_remove(&fs, "/log.bin"), SFS_OK);
    CHECK_EQ(sfs_remove(&fs, "/sparse"), SFS_OK);
    CHECK_EQ(sfs_stat(&fs, "/log.bin", &st), SFS_ENOENT);
    CHECK_EQ(sfs_statfs(&fs, &freeb, &freei), SFS_OK);
    /* thư mục gốc giữ lại 1 block cho các entry đã trống */
    CHECK_EQ(freeb, free0 - 1);
    CHECK_EQ(freei, ifree0);

    printf("[10] lam day dia -> ENOSPC\n");
    int nfiles = 0;
    for (;;) {
        char name[32];
        snprintf(name, sizeof name, "/f%d", nfiles);
        fd = sfs_open(&fs, name, SFS_O_WRONLY | SFS_O_CREAT);
        if (fd < 0) { CHECK_EQ(fd, SFS_ENOSPC); break; }
        int32_t n = sfs_write(&fs, fd, big_w, 136192);
        sfs_close(&fs, fd);
        nfiles++;
        if (n < 136192) break;                 /* hết block */
    }
    printf("    da ghi %d file truoc khi day dia\n", nfiles);
    CHECK_EQ(sfs_statfs(&fs, &freeb, &freei), SFS_OK);
    CHECK_EQ(freeb, 0);

    printf("\n%s (%d loi)\n", failures ? "TEST THAT BAI" : "TAT CA TEST PASS", failures);
    return failures ? 1 : 0;
}
