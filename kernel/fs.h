// On-disk file system format.
// Both the kernel and user programs use this header file.


#define ROOTINO  1   // root i-number
#define BSIZE 1024  // block size

// Disk layout:
// [ boot block | super block | log | inode blocks |
//                                          free bit map | data blocks]
//
// mkfs computes the super block and builds an initial file system. The
// super block describes the disk layout:
struct superblock {
  uint magic;        // Must be FSMAGIC
  uint size;         // Size of file system image (blocks)
  uint nblocks;      // Number of data blocks
  uint ninodes;      // Number of inodes.
  uint nlog;         // Number of log blocks
  uint logstart;     // Block number of first log block
  uint inodestart;   // Block number of first inode block
  uint bmapstart;    // Block number of first free map block
};

#define FSMAGIC 0x10203040

// [6.S081 LAB fs · 大文件] 原来 12 个直接块 + 1 个一级间接块,最多 12+256=268 块。
// 现在腾出一个直接块槽位,新增一个"二级间接块":
//   11 个直接块 + 1 个一级间接块(256) + 1 个二级间接块(256*256=65536)
// 一级间接:块里存 256 个数据块地址;二级间接:块里存 256 个"一级间接块"地址。
#define NDIRECT 11
#define NINDIRECT (BSIZE / sizeof(uint))            // 256
#define NDINDIRECT (NINDIRECT * NINDIRECT)          // 65536
#define MAXFILE (NDIRECT + NINDIRECT + NDINDIRECT)  // 65803

// On-disk inode structure
struct dinode {
  short type;           // File type
  short major;          // Major device number (T_DEVICE only)
  short minor;          // Minor device number (T_DEVICE only)
  short nlink;          // Number of links to inode in file system
  uint size;            // Size of file (bytes)
  // [6.S081 LAB fs] addrs[0..NDIRECT-1] 直接块;addrs[NDIRECT] 一级间接;addrs[NDIRECT+1] 二级间接。
  uint addrs[NDIRECT+2];   // Data block addresses
};

// Inodes per block.
#define IPB           (BSIZE / sizeof(struct dinode))

// Block containing inode i
#define IBLOCK(i, sb)     ((i) / IPB + sb.inodestart)

// Bitmap bits per block
#define BPB           (BSIZE*8)

// Block of free map containing bit for block b
#define BBLOCK(b, sb) ((b)/BPB + sb.bmapstart)

// Directory is a file containing a sequence of dirent structures.
#define DIRSIZ 14

struct dirent {
  ushort inum;
  char name[DIRSIZ];
};

