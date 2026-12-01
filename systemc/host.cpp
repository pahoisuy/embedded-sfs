#include "host.h"
#include <cstdio>
#include <cstring>

static uint8_t big_w[140000], big_r[140000];

#define CHECK(cond) do { if (!(cond)) { \
    std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)
#define CHECK_EQ(a, b) do { long _a = (long)(a), _b = (long)(b); if (_a != _b) { \
    std::printf("  FAIL %s:%d: %s = %ld (%s), mong doi %ld\n", __FILE__, __LINE__, #a, _a, \
                _a < 0 ? sfs_strerror((int)_a) : "", _b); failures++; } } while (0)

/* ---------------- Giao tiếp với FsController ---------------- */
FsResponse Host::call(const FsRequest &r)
{
    if (verbose)
        std::cout << "  @" << sc_time_stamp() << " " << name() << " -> " << r << std::endl;
    req_out.write(r);           /* blocking nếu FIFO đầy */
    FsResponse o = resp_in.read();   /* chờ FsController trả lời */
    wait(1, SC_US);             /* CPU xử lý kết quả trước khi gửi lệnh tiếp */
    return o;
}

int Host::fs_format(int inodes) { FsRequest r; r.op = FS_FORMAT; r.flags = inodes; return call(r).ret; }
int Host::fs_mount()   { FsRequest r; r.op = FS_MOUNT;   return call(r).ret; }
int Host::fs_unmount() { FsRequest r; r.op = FS_UNMOUNT; return call(r).ret; }

int Host::fs_open(const std::string &path, int flags)
{
    FsRequest r; r.op = FS_OPEN; r.path = path; r.flags = flags;
    return call(r).ret;
}

int32_t Host::fs_read(int fd, void *buf, uint32_t len)
{
    FsRequest r; r.op = FS_READ; r.fd = fd; r.len = len;
    FsResponse o = call(r);
    if (o.ret > 0) std::memcpy(buf, o.data.data(), o.data.size());
    return o.ret;
}

int32_t Host::fs_write(int fd, const void *buf, uint32_t len)
{
    FsRequest r; r.op = FS_WRITE; r.fd = fd;
    const uint8_t *p = static_cast<const uint8_t *>(buf);
    r.data.assign(p, p + len);
    return call(r).ret;
}

int32_t Host::fs_seek(int fd, int32_t off, int whence)
{
    FsRequest r; r.op = FS_SEEK; r.fd = fd; r.offset = off; r.flags = whence;
    return call(r).ret;
}

int Host::fs_close(int fd) { FsRequest r; r.op = FS_CLOSE; r.fd = fd; return call(r).ret; }
int Host::fs_mkdir(const std::string &p)  { FsRequest r; r.op = FS_MKDIR;  r.path = p; return call(r).ret; }
int Host::fs_remove(const std::string &p) { FsRequest r; r.op = FS_REMOVE; r.path = p; return call(r).ret; }

int Host::fs_stat(const std::string &path, sfs_stat_t *st)
{
    FsRequest r; r.op = FS_STAT; r.path = path;
    FsResponse o = call(r);
    if (st) *st = o.st;
    return o.ret;
}

int Host::fs_listdir(const std::string &path, std::vector<FsDirEntry> *out)
{
    FsRequest r; r.op = FS_LISTDIR; r.path = path;
    FsResponse o = call(r);
    if (out) *out = o.entries;
    return o.ret;
}

int Host::fs_statfs(uint32_t *fb, uint32_t *fi)
{
    FsRequest r; r.op = FS_STATFS;
    FsResponse o = call(r);
    if (fb) *fb = o.free_blocks;
    if (fi) *fi = o.free_inodes;
    return o.ret;
}

void Host::step(const char *title)
{
    sc_time now = sc_time_stamp();
    if (t_step_ != SC_ZERO_TIME || now != SC_ZERO_TIME)
        std::cout << "    (buoc truoc mat " << (now - t_step_) << ")\n";
    t_step_ = now;
    std::cout << "@" << now << " " << title << std::endl;
}

static void print_dir(const std::vector<FsDirEntry> &v)
{
    for (const auto &e : v)
        std::printf("    %-4s %-20s %6u byte\n", e.st.type == SFS_TYPE_DIR ? "DIR" : "FILE",
                    e.name.c_str(), (unsigned)e.st.size);
}

/* ---------------- Kịch bản kiểm thử ---------------- */
void Host::run()
{
    sfs_stat_t st;
    uint32_t free0, ifree0, freeb, freei;
    char buf[128];
    int fd;
    std::vector<FsDirEntry> dir;

    step("[1] format + mount");
    CHECK_EQ(fs_open("/x", SFS_O_RDONLY), SFS_EINVAL);   /* chưa mount */
    CHECK_EQ(fs_format(64), SFS_OK);
    CHECK_EQ(fs_mount(), SFS_OK);
    CHECK_EQ(fs_statfs(&free0, &ifree0), SFS_OK);
    std::printf("    free blocks=%u, free inodes=%u\n", (unsigned)free0, (unsigned)ifree0);

    step("[2] mkdir + tao file + ghi/doc");
    CHECK_EQ(fs_mkdir("/etc"), SFS_OK);
    CHECK_EQ(fs_mkdir("/etc"), SFS_EEXIST);
    fd = fs_open("/etc/config.txt", SFS_O_RDWR | SFS_O_CREAT);
    CHECK(fd >= 0);
    const char *msg = "baudrate=115200\nmode=8N1\n";
    CHECK_EQ(fs_write(fd, msg, (uint32_t)std::strlen(msg)), std::strlen(msg));
    CHECK_EQ(fs_seek(fd, 0, SFS_SEEK_SET), 0);
    std::memset(buf, 0, sizeof buf);
    CHECK_EQ(fs_read(fd, buf, sizeof buf), std::strlen(msg));
    CHECK(std::strcmp(buf, msg) == 0);
    CHECK_EQ(fs_close(fd), SFS_OK);

    step("[3] append");
    fd = fs_open("/etc/config.txt", SFS_O_WRONLY | SFS_O_APPEND);
    CHECK_EQ(fs_write(fd, "parity=none\n", 12), 12);
    fs_close(fd);
    CHECK_EQ(fs_stat("/etc/config.txt", &st), SFS_OK);
    CHECK_EQ(st.size, std::strlen(msg) + 12);

    step("[4] file lon (dung block gian tiep) + ghi qua gioi han");
    for (size_t i = 0; i < sizeof big_w; i++) big_w[i] = (uint8_t)(i * 7 + (i >> 9));
    fd = fs_open("/log.bin", SFS_O_RDWR | SFS_O_CREAT | SFS_O_TRUNC);
    CHECK(fd >= 0);
    CHECK_EQ(fs_write(fd, big_w, sizeof big_w), 136192);  /* max (10+256)*512 */
    CHECK_EQ(fs_write(fd, big_w, 1), SFS_EFBIG);
    CHECK_EQ(fs_seek(fd, 0, SFS_SEEK_SET), 0);
    CHECK_EQ(fs_read(fd, big_r, sizeof big_r), 136192);
    CHECK(std::memcmp(big_w, big_r, 136192) == 0);
    CHECK_EQ(fs_seek(fd, 5000, SFS_SEEK_SET), 5000);
    CHECK_EQ(fs_read(fd, big_r, 1234), 1234);
    CHECK(std::memcmp(big_w + 5000, big_r, 1234) == 0);
    fs_close(fd);

    step("[5] file thua (sparse)");
    fd = fs_open("/sparse", SFS_O_RDWR | SFS_O_CREAT);
    CHECK_EQ(fs_seek(fd, 3000, SFS_SEEK_SET), 3000);
    CHECK_EQ(fs_write(fd, "X", 1), 1);
    CHECK_EQ(fs_seek(fd, 1000, SFS_SEEK_SET), 1000);
    std::memset(buf, 0xAA, sizeof buf);
    CHECK_EQ(fs_read(fd, buf, 10), 10);
    CHECK(buf[0] == 0 && buf[9] == 0);
    fs_close(fd);

    step("[6] liet ke thu muc");
    std::printf("  /\n");
    CHECK_EQ(fs_listdir("/", &dir), SFS_OK);
    print_dir(dir);
    CHECK_EQ(dir.size(), 3);
    std::printf("  /etc\n");
    CHECK_EQ(fs_listdir("/etc", &dir), SFS_OK);
    print_dir(dir);

    step("[7] unmount + mount lai: du lieu con nguyen");
    CHECK_EQ(fs_unmount(), SFS_OK);
    CHECK_EQ(fs_mount(), SFS_OK);
    fd = fs_open("/etc/config.txt", SFS_O_RDONLY);
    std::memset(buf, 0, sizeof buf);
    CHECK_EQ(fs_read(fd, buf, sizeof buf), std::strlen(msg) + 12);
    CHECK(std::strncmp(buf, msg, std::strlen(msg)) == 0);
    fs_close(fd);

    step("[8] cac truong hop loi");
    CHECK_EQ(fs_open("/khong_co", SFS_O_RDONLY), SFS_ENOENT);
    CHECK_EQ(fs_open("/etc", SFS_O_RDONLY), SFS_EISDIR);
    CHECK_EQ(fs_open("/etc/config.txt/x", SFS_O_RDONLY), SFS_ENOTDIR);
    CHECK_EQ(fs_remove("/etc"), SFS_ENOTEMPTY);
    CHECK_EQ(fs_open("/ten_file_nay_dai_hon_29_ky_tu_nhe", SFS_O_RDWR | SFS_O_CREAT),
             SFS_ENAMETOOLONG);
    fd = fs_open("/log.bin", SFS_O_RDONLY);
    CHECK_EQ(fs_remove("/log.bin"), SFS_EBUSY);
    CHECK_EQ(fs_write(fd, "x", 1), SFS_EBADF);
    fs_close(fd);

    step("[9] xoa het -> block/inode tra ve nhu ban dau");
    CHECK_EQ(fs_remove("/etc/config.txt"), SFS_OK);
    CHECK_EQ(fs_remove("/etc"), SFS_OK);
    CHECK_EQ(fs_remove("/log.bin"), SFS_OK);
    CHECK_EQ(fs_remove("/sparse"), SFS_OK);
    CHECK_EQ(fs_stat("/log.bin", &st), SFS_ENOENT);
    CHECK_EQ(fs_statfs(&freeb, &freei), SFS_OK);
    CHECK_EQ(freeb, free0 - 1);     /* thư mục gốc giữ 1 block */
    CHECK_EQ(freei, ifree0);

    step("[10] lam day dia -> ENOSPC");
    int nfiles = 0;
    for (;;) {
        char name[32];
        std::snprintf(name, sizeof name, "/f%d", nfiles);
        fd = fs_open(name, SFS_O_WRONLY | SFS_O_CREAT);
        if (fd < 0) { CHECK_EQ(fd, SFS_ENOSPC); break; }
        int32_t n = fs_write(fd, big_w, 136192);
        fs_close(fd);
        nfiles++;
        if (n < 136192) break;
    }
    std::printf("    da ghi %d file truoc khi day dia\n", nfiles);
    CHECK_EQ(fs_statfs(&freeb, &freei), SFS_OK);
    CHECK_EQ(freeb, 0);

    step("[11] ket thuc");
    CHECK_EQ(fs_unmount(), SFS_OK);
    sc_stop();
}
