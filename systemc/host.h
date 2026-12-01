/*
 * host.h - Module Host (CPU / ứng dụng).
 * SC_THREAD chạy kịch bản kiểm thử: gửi lệnh file system xuống FsController
 * qua FIFO và kiểm tra kết quả. Các hàm fs_open/fs_read/... bên dưới đóng vai
 * "driver" phía CPU: đóng gói FsRequest, gửi đi rồi chờ FsResponse.
 */
#ifndef HOST_H
#define HOST_H

#include "interfaces.h"

SC_MODULE(Host) {
    sc_fifo_out<FsRequest> req_out;
    sc_fifo_in<FsResponse> resp_in;

    int failures = 0;
    bool verbose = false;      /* in từng lệnh gửi đi */

    SC_HAS_PROCESS(Host);
    explicit Host(sc_module_name name) : sc_module(name) { SC_THREAD(run); }

private:
    void run();

    FsResponse call(const FsRequest &r);

    /* API phía CPU */
    int     fs_format(int inodes);
    int     fs_mount();
    int     fs_unmount();
    int     fs_open(const std::string &path, int flags);
    int32_t fs_read(int fd, void *buf, uint32_t len);
    int32_t fs_write(int fd, const void *buf, uint32_t len);
    int32_t fs_seek(int fd, int32_t off, int whence);
    int     fs_close(int fd);
    int     fs_mkdir(const std::string &path);
    int     fs_remove(const std::string &path);
    int     fs_stat(const std::string &path, sfs_stat_t *st);
    int     fs_listdir(const std::string &path, std::vector<FsDirEntry> *out);
    int     fs_statfs(uint32_t *free_blocks, uint32_t *free_inodes);

    void step(const char *title);
    sc_time t_step_;
};

#endif
