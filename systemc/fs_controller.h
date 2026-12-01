/*
 * fs_controller.h - Module điều khiển file system.
 *
 * Có một SC_THREAD: lấy lệnh từ FIFO req_in, thực thi bằng lõi SFS (../sfs.c),
 * trả kết quả vào FIFO resp_out. Lõi SFS truy cập đĩa qua sfs_blockdev_t; ở
 * đây các callback của sfs_blockdev_t được nối vào sc_port<block_if> dev, nên
 * mỗi lần SFS đọc/ghi block là một lần gọi sang module BlockDevice.
 */
#ifndef FS_CONTROLLER_H
#define FS_CONTROLLER_H

#include "interfaces.h"

SC_MODULE(FsController) {
    sc_fifo_in<FsRequest>   req_in;
    sc_fifo_out<FsResponse> resp_out;
    sc_port<block_if>       dev;
    sc_out<bool>            busy;

    uint64_t n_cmd = 0;

    SC_HAS_PROCESS(FsController);
    FsController(sc_module_name name, sc_time t_cmd = sc_time(2, SC_US));

private:
    void run();                                   /* SC_THREAD */
    FsResponse execute(const FsRequest &r);

    /* Cầu nối C (sfs_blockdev_t) -> SystemC (sc_port<block_if>) */
    static int bd_read(sfs_blockdev_t *d, uint32_t blk, void *buf);
    static int bd_write(sfs_blockdev_t *d, uint32_t blk, const void *buf);
    static int bd_sync(sfs_blockdev_t *d);

    sfs_blockdev_t bdev_{};
    sfs_t          fs_{};
    bool           mounted_ = false;
    sc_time        t_cmd_;                        /* thời gian xử lý mỗi lệnh */
};

#endif
