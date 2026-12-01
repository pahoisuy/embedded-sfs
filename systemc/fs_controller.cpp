#include "fs_controller.h"

FsController::FsController(sc_module_name name, sc_time t_cmd)
    : sc_module(name), t_cmd_(t_cmd)
{
    bdev_.read  = &FsController::bd_read;
    bdev_.write = &FsController::bd_write;
    bdev_.sync  = &FsController::bd_sync;
    bdev_.ctx   = this;
    SC_THREAD(run);
}

int FsController::bd_read(sfs_blockdev_t *d, uint32_t blk, void *buf)
{
    auto *self = static_cast<FsController *>(d->ctx);
    return self->dev->read_block(blk, static_cast<uint8_t *>(buf));
}

int FsController::bd_write(sfs_blockdev_t *d, uint32_t blk, const void *buf)
{
    auto *self = static_cast<FsController *>(d->ctx);
    return self->dev->write_block(blk, static_cast<const uint8_t *>(buf));
}

int FsController::bd_sync(sfs_blockdev_t *d)
{
    return static_cast<FsController *>(d->ctx)->dev->sync();
}

static int collect_entry(const char *name, const sfs_stat_t *st, void *ctx)
{
    static_cast<std::vector<FsDirEntry> *>(ctx)->push_back({ name, *st });
    return 0;
}

void FsController::run()
{
    busy.write(false);
    bdev_.block_count = dev->block_count();   /* port đã bind xong khi thread chạy */
    for (;;) {
        FsRequest r = req_in.read();          /* chờ lệnh từ Host */
        busy.write(true);
        wait(t_cmd_);                         /* giải mã lệnh */
        FsResponse resp = execute(r);
        n_cmd++;
        busy.write(false);
        resp_out.write(resp);
    }
}

FsResponse FsController::execute(const FsRequest &r)
{
    FsResponse o;
    sfs_t *fs = &fs_;
    if (!mounted_ && r.op != FS_FORMAT && r.op != FS_MOUNT) {
        o.ret = SFS_EINVAL;                   /* chưa mount */
        return o;
    }
    switch (r.op) {
    case FS_FORMAT:
        o.ret = mounted_ ? SFS_EBUSY : sfs_format(&bdev_, static_cast<uint16_t>(r.flags));
        break;
    case FS_MOUNT:
        o.ret = sfs_mount(fs, &bdev_);
        mounted_ = (o.ret == SFS_OK);
        break;
    case FS_UNMOUNT:
        o.ret = sfs_unmount(fs);
        mounted_ = false;
        break;
    case FS_OPEN:   o.ret = sfs_open(fs, r.path.c_str(), r.flags); break;
    case FS_READ:
        o.data.resize(r.len);
        o.ret = sfs_read(fs, r.fd, o.data.data(), r.len);
        o.data.resize(o.ret > 0 ? static_cast<size_t>(o.ret) : 0);
        break;
    case FS_WRITE:
        o.ret = sfs_write(fs, r.fd, r.data.data(), static_cast<uint32_t>(r.data.size()));
        break;
    case FS_SEEK:   o.ret = sfs_seek(fs, r.fd, r.offset, r.flags); break;
    case FS_CLOSE:  o.ret = sfs_close(fs, r.fd); break;
    case FS_MKDIR:  o.ret = sfs_mkdir(fs, r.path.c_str()); break;
    case FS_REMOVE: o.ret = sfs_remove(fs, r.path.c_str()); break;
    case FS_STAT:   o.ret = sfs_stat(fs, r.path.c_str(), &o.st); break;
    case FS_LISTDIR:
        o.ret = sfs_listdir(fs, r.path.c_str(), collect_entry, &o.entries);
        break;
    case FS_STATFS: o.ret = sfs_statfs(fs, &o.free_blocks, &o.free_inodes); break;
    }
    return o;
}
