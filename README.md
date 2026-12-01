# SFS: Simple File System cho hệ nhúng (C11 + mô hình SystemC)

> **Mô hình SystemC** (Host ↔ FsController ↔ BlockDevice) nằm trong thư mục
> [`systemc/`](systemc/README.md). Thư mục gốc là lõi file system viết bằng C,
> được mô hình SystemC dùng lại.

File system nhỏ, không dùng `malloc`, chạy trên bất kỳ thiết bị khối 512 byte nào.

## Build và chạy test trên Linux

```sh
make test     # build + chạy test trên RAM disk 1 MB
make asan     # build với AddressSanitizer/UBSan
```

## Các file

| File | Vai trò |
|---|---|
| `blockdev.h` | Giao diện thiết bị khối: `read`, `write`, `sync` |
| `ramdisk.c` | Driver RAM disk để test trên PC |
| `sfs.h` / `sfs.c` | File system (~600 dòng) |
| `test_sfs.c` | Test: tạo/ghi/đọc, append, file lớn, file thưa, remount, lỗi, đầy đĩa |

## Layout trên đĩa

```
| 0: superblock | inode bitmap | data bitmap | inode table | data blocks ... |
```

- **Inode** 32 byte: `size`, `type`, 10 con trỏ trực tiếp, 1 con trỏ gián tiếp
  (256 con trỏ 16 bit). File tối đa (10 + 256) × 512 = **136 KB**.
- **Thư mục** là file chứa entry 32 byte: `inode` (2 byte) + tên (tối đa 29 ký tự).
- Inode 0 là thư mục gốc `/`.
- Con trỏ block 16 bit nên đĩa tối đa 65535 block (~32 MB).

## API

```c
sfs_format(&dev, so_inode);   sfs_mount(&fs, &dev);   sfs_unmount(&fs);
fd = sfs_open(&fs, "/a/b.txt", SFS_O_RDWR | SFS_O_CREAT | SFS_O_TRUNC | SFS_O_APPEND);
sfs_read / sfs_write / sfs_seek / sfs_close
sfs_mkdir, sfs_remove, sfs_stat, sfs_listdir, sfs_statfs
```

Mọi hàm trả mã lỗi âm (`SFS_ENOENT`, `SFS_ENOSPC`...), dùng `sfs_strerror()` để in.

## Đưa lên MCU

Viết 3 hàm cho phần cứng của bạn rồi gán vào `sfs_blockdev_t`:

```c
static int my_read(sfs_blockdev_t *d, uint32_t blk, void *buf)        { /* đọc 512 byte */ }
static int my_write(sfs_blockdev_t *d, uint32_t blk, const void *buf) { /* ghi 512 byte */ }
static int my_sync(sfs_blockdev_t *d)                                 { /* flush cache */ }
```

- **SD card / eMMC**: sector 512 byte, map thẳng được.
- **NOR/NAND flash (SPI flash)**: phải xoá (erase) sector 4 KB trước khi ghi, và
  block metadata (bitmap, inode) bị ghi lại rất nhiều lần nên sẽ mòn nhanh.
  Cần thêm lớp FTL / wear-leveling, hoặc đổi sang thiết kế log-structured.
- Stack: mỗi hàm dùng buffer 512 byte trên stack, sâu nhất khoảng 2 KB.

## Giới hạn hiện tại (hướng phát triển tiếp)

- Chưa an toàn khi mất điện giữa lúc ghi (chưa có journal / copy-on-write).
- Chưa có cache block, mỗi thao tác đọc/ghi trực tiếp thiết bị.
- Chưa có rename, chưa có `.`/`..`, chưa có thời gian tạo/sửa file.
- Giả định CPU little-endian.
