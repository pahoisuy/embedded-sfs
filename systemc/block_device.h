/*
 * block_device.h - Module thiết bị lưu trữ (giống SD card / eMMC).
 * Cài đặt block_if. Mỗi lần đọc/ghi một block 512 byte tốn một khoảng thời gian
 * mô phỏng (wait), và bật tín hiệu busy để quan sát trên dạng sóng VCD.
 */
#ifndef BLOCK_DEVICE_H
#define BLOCK_DEVICE_H

#include "interfaces.h"
#include <cstring>

SC_MODULE(BlockDevice), public block_if {
    sc_out<bool> busy;                 /* = 1 khi đang đọc/ghi */

    /* Thống kê */
    uint64_t n_read = 0, n_write = 0, n_sync = 0;

    BlockDevice(sc_module_name name, uint32_t blocks,
                sc_time t_read  = sc_time(25, SC_US),
                sc_time t_write = sc_time(100, SC_US),
                sc_time t_sync  = sc_time(10, SC_US))
        : sc_module(name), mem_(static_cast<size_t>(blocks) * SFS_BLOCK_SIZE, 0),
          blocks_(blocks), t_read_(t_read), t_write_(t_write), t_sync_(t_sync) {}

    int read_block(uint32_t blk, uint8_t *buf) override
    {
        if (blk >= blocks_) return -1;
        busy.write(true);
        wait(t_read_);
        std::memcpy(buf, &mem_[static_cast<size_t>(blk) * SFS_BLOCK_SIZE], SFS_BLOCK_SIZE);
        busy.write(false);
        n_read++;
        return 0;
    }

    int write_block(uint32_t blk, const uint8_t *buf) override
    {
        if (blk >= blocks_) return -1;
        busy.write(true);
        wait(t_write_);
        std::memcpy(&mem_[static_cast<size_t>(blk) * SFS_BLOCK_SIZE], buf, SFS_BLOCK_SIZE);
        busy.write(false);
        n_write++;
        return 0;
    }

    int sync() override
    {
        busy.write(true);
        wait(t_sync_);
        busy.write(false);
        n_sync++;
        return 0;
    }

    uint32_t block_count() const override { return blocks_; }

private:
    std::vector<uint8_t> mem_;
    uint32_t blocks_;
    sc_time  t_read_, t_write_, t_sync_;
};

#endif
