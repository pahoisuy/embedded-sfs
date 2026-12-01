/*
 * main.cpp - sc_main: tạo các module, nối kênh, bật trace VCD và chạy mô phỏng.
 *
 *   +--------+  req  (sc_fifo)  +--------------+  sc_port<block_if>  +-------------+
 *   |  Host  | ---------------> | FsController | ------------------> | BlockDevice |
 *   |  (CPU) | <--------------- |  (lõi SFS)   |                     |  (RAM 1MB)  |
 *   +--------+  resp (sc_fifo)  +--------------+                     +-------------+
 */
#include "host.h"
#include "fs_controller.h"
#include "block_device.h"
#include <cstring>

int sc_main(int argc, char *argv[])
{
    const uint32_t DISK_BLOCKS = 2048;       /* 2048 * 512 = 1 MB */

    /* Kênh truyền */
    sc_fifo<FsRequest>  req_ch("req_ch", 4);
    sc_fifo<FsResponse> resp_ch("resp_ch", 4);
    sc_signal<bool>     ctrl_busy("ctrl_busy"), disk_busy("disk_busy");

    /* Module */
    Host         host("host");
    FsController ctrl("fs_ctrl", sc_time(2, SC_US));
    BlockDevice  disk("disk", DISK_BLOCKS,
                      sc_time(25, SC_US),    /* đọc 1 block  */
                      sc_time(100, SC_US),   /* ghi 1 block  */
                      sc_time(10, SC_US));   /* sync         */

    for (int i = 1; i < argc; i++)
        if (std::strcmp(argv[i], "-v") == 0) host.verbose = true;

    /* Nối port */
    host.req_out(req_ch);
    host.resp_in(resp_ch);
    ctrl.req_in(req_ch);
    ctrl.resp_out(resp_ch);
    ctrl.dev(disk);              /* sc_port<block_if> -> module cài đặt block_if */
    ctrl.busy(ctrl_busy);
    disk.busy(disk_busy);

    /* Dạng sóng */
    sc_trace_file *tf = sc_create_vcd_trace_file("sfs_wave");
    tf->set_time_unit(1, SC_US);
    sc_trace(tf, ctrl_busy, "ctrl_busy");
    sc_trace(tf, disk_busy, "disk_busy");

    sc_start();
    sc_close_vcd_trace_file(tf);

    std::cout << "\n===== Thong ke =====\n"
              << "Thoi gian mo phong : " << sc_time_stamp() << "\n"
              << "So lenh FS da xu ly: " << ctrl.n_cmd << "\n"
              << "Block doc / ghi    : " << disk.n_read << " / " << disk.n_write
              << " (sync " << disk.n_sync << ")\n";
    std::cout << "\n" << (host.failures ? "TEST THAT BAI" : "TAT CA TEST PASS")
              << " (" << host.failures << " loi)\n";
    return host.failures ? 1 : 0;
}
