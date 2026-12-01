# Mô hình SystemC của SFS (Simple File System)

Mô hình hóa file system nhúng ở mức hệ thống bằng SystemC: hệ thống gồm 3 module
giao tiếp với nhau qua kênh (channel) và interface, giống cách làm trong tutorial.
Lõi xử lý file system dùng lại `../sfs.c` (C11), được bọc trong module điều khiển.

## Kiến trúc

```
 +--------+  req  sc_fifo<FsRequest>   +--------------+  sc_port<block_if>  +-------------+
 |  Host  | ---------------------->    | FsController | -----------------> | BlockDevice |
 |  (CPU) | <----------------------    |  (lõi SFS)   |   read/write/sync  |  (RAM 1 MB) |
 +--------+  resp sc_fifo<FsResponse>  +--------------+                    +-------------+
                                          | busy                              | busy
                                          v                                   v
                                     sc_signal<bool> ctrl_busy     sc_signal<bool> disk_busy  -> sfs_wave.vcd
```

| Module | File | Vai trò |
|---|---|---|
| `Host` | `host.h`, `host.cpp` | CPU/ứng dụng. `SC_THREAD` chạy kịch bản test: đóng gói lệnh (`FsRequest`) gửi qua `sc_fifo_out`, chờ kết quả (`FsResponse`) từ `sc_fifo_in`. |
| `FsController` | `fs_controller.h`, `fs_controller.cpp` | Bộ điều khiển file system. `SC_THREAD` lấy lệnh từ FIFO, thực thi bằng lõi SFS, trả kết quả. Truy cập đĩa qua `sc_port<block_if>`. |
| `BlockDevice` | `block_device.h` | Thiết bị lưu trữ (kiểu SD card). Cài đặt `block_if`, mỗi lần đọc/ghi block dùng `wait()` để mô hình độ trễ. |
| — | `interfaces.h` | `block_if` (kế thừa `sc_interface`), định nghĩa gói tin `FsRequest` / `FsResponse`. |
| `sc_main` | `main.cpp` | Khởi tạo module, nối port với kênh, bật trace VCD, chạy mô phỏng, in thống kê. |

### Cơ chế giao tiếp

1. **Host ↔ FsController: message passing qua `sc_fifo`** (độ sâu 4). Host gọi
   `req_out.write()` rồi `resp_in.read()` (blocking), giống CPU gửi lệnh cho
   một khối phần cứng và chờ ngắt báo xong.
2. **FsController → BlockDevice: interface method call qua `sc_port<block_if>`.**
   `BlockDevice` kế thừa `block_if` nên port bind thẳng vào module
   (`ctrl.dev(disk)`). Lõi SFS (code C) gọi các callback của `sfs_blockdev_t`,
   callback chuyển tiếp sang `dev->read_block()` / `dev->write_block()`.
   Hàm được thực thi trong thread của FsController nên `wait()` bên trong
   BlockDevice làm thời gian mô phỏng trôi đúng theo số block truy cập.
3. **Tín hiệu `busy`** (`sc_out<bool>` → `sc_signal<bool>`) của controller và
   đĩa được ghi ra `sfs_wave.vcd`, mở bằng GTKWave để xem lúc nào đĩa bận.

### Thông số thời gian (sửa trong `main.cpp`)

| Thông số | Mặc định |
|---|---|
| FsController giải mã 1 lệnh | 2 us |
| Đọc 1 block 512 byte | 25 us |
| Ghi 1 block 512 byte | 100 us |
| Sync | 10 us |
| Host xử lý kết quả mỗi lệnh | 1 us |

## Build và chạy

Cần SystemC 2.3.x (đã test với 2.3.4) và g++ hỗ trợ C++17.

```sh
cd systemc
make SYSTEMC_HOME=/đường/dẫn/tới/systemc     # ví dụ /usr/local/systemc-2.3.3
./sfs_sim          # chạy kịch bản test
./sfs_sim -v       # in thêm từng lệnh Host gửi đi kèm thời điểm mô phỏng
gtkwave sfs_wave.vcd
```

`SYSTEMC_HOME` là thư mục chứa `include/systemc.h` và `lib/` (hoặc `lib-linux64/`).
Có thể `export SYSTEMC_HOME=...` một lần để khỏi gõ lại.

Nếu chưa cài SystemC:

```sh
git clone --depth 1 --branch 2.3.4 https://github.com/accellera-official/systemc.git
cd systemc && mkdir build && cd build
cmake .. -DCMAKE_INSTALL_PREFIX=$HOME/systemc -DCMAKE_CXX_STANDARD=17
make -j && make install
# sau đó: make SYSTEMC_HOME=$HOME/systemc
```

## Kịch bản test (Host)

Giống test C gốc, nhưng chạy qua mô hình hệ thống:

1. Gọi lệnh khi chưa mount → `EINVAL`; format + mount
2. `mkdir`, tạo file, ghi/đọc
3. Append
4. File lớn dùng block gián tiếp, ghi vượt 136 KB → `EFBIG`
5. File thưa (sparse)
6. Liệt kê thư mục
7. Unmount + mount lại, dữ liệu còn nguyên
8. Các trường hợp lỗi (`ENOENT`, `EISDIR`, `ENOTDIR`, `ENOTEMPTY`, `ENAMETOOLONG`, `EBUSY`, `EBADF`)
9. Xoá hết, số block/inode trống trở về như ban đầu
10. Ghi đến khi đầy đĩa → `ENOSPC`

Mỗi bước in ra thời điểm mô phỏng và thời gian mà bước đó tốn. Cuối cùng in
thống kê, ví dụ:

```
===== Thong ke =====
Thoi gian mo phong : 1089026 us
So lenh FS da xu ly: 77
Block doc / ghi    : 5601 / 9486 (sync 17)

TAT CA TEST PASS (0 loi)
```

## Hướng mở rộng

- Thay `sc_fifo` + `sc_port` bằng TLM-2.0 (`tlm_initiator_socket` /
  `tlm_target_socket`, `b_transport`) để mô hình bus.
- Thêm module cache block giữa FsController và BlockDevice, so sánh số lần
  truy cập đĩa và thời gian mô phỏng.
- Thêm nhiều Host cùng dùng chung FsController (cần arbiter).
