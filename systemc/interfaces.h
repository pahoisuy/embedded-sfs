/*
 * interfaces.h - Các interface (sc_interface) và gói tin giữa các module.
 *
 *   Host (CPU) --sc_fifo<FsRequest>-->  FsController --sc_port<block_if>--> BlockDevice
 *              <--sc_fifo<FsResponse>--
 */
#ifndef INTERFACES_H
#define INTERFACES_H

#include <systemc.h>
#include <cstdint>
#include <string>
#include <vector>
#include <iostream>
#include "../sfs.h"

/* ------------------------------------------------------------------ */
/* Interface thiết bị khối: FsController gọi qua sc_port<block_if>.    */
/* Các hàm là blocking, BlockDevice dùng wait() để mô hình độ trễ.     */
/* ------------------------------------------------------------------ */
class block_if : virtual public sc_interface {
public:
    virtual int      read_block(uint32_t blk, uint8_t *buf) = 0;        /* 0 = OK */
    virtual int      write_block(uint32_t blk, const uint8_t *buf) = 0; /* 0 = OK */
    virtual int      sync() = 0;
    virtual uint32_t block_count() const = 0;
};

/* ------------------------------------------------------------------ */
/* Lệnh từ Host gửi xuống FsController                                */
/* ------------------------------------------------------------------ */
enum FsOp {
    FS_FORMAT, FS_MOUNT, FS_UNMOUNT,
    FS_OPEN, FS_READ, FS_WRITE, FS_SEEK, FS_CLOSE,
    FS_MKDIR, FS_REMOVE, FS_STAT, FS_LISTDIR, FS_STATFS
};

inline const char *fs_op_name(FsOp op)
{
    static const char *n[] = { "FORMAT", "MOUNT", "UNMOUNT", "OPEN", "READ", "WRITE",
                               "SEEK", "CLOSE", "MKDIR", "REMOVE", "STAT", "LISTDIR",
                               "STATFS" };
    return n[op];
}

struct FsRequest {
    FsOp                 op = FS_STATFS;
    std::string          path;      /* OPEN, MKDIR, REMOVE, STAT, LISTDIR */
    int                  fd = -1;   /* READ, WRITE, SEEK, CLOSE */
    int                  flags = 0; /* OPEN: SFS_O_*, SEEK: whence, FORMAT: số inode */
    int32_t              offset = 0;/* SEEK */
    uint32_t             len = 0;   /* READ: số byte muốn đọc */
    std::vector<uint8_t> data;      /* WRITE: dữ liệu ghi */
};

struct FsDirEntry {
    std::string name;
    sfs_stat_t  st;
};

struct FsResponse {
    int32_t                 ret = 0;   /* >= 0 OK, < 0 mã lỗi SFS_E* */
    std::vector<uint8_t>    data;      /* READ */
    sfs_stat_t              st{};      /* STAT */
    std::vector<FsDirEntry> entries;   /* LISTDIR */
    uint32_t                free_blocks = 0, free_inodes = 0; /* STATFS */
};

/* sc_fifo<T> cần operator<< để in nội dung kênh */
inline std::ostream &operator<<(std::ostream &os, const FsRequest &r)
{
    return os << fs_op_name(r.op) << "(" << r.path << ", fd=" << r.fd << ")";
}
inline std::ostream &operator<<(std::ostream &os, const FsResponse &r)
{
    return os << "ret=" << r.ret;
}

#endif
