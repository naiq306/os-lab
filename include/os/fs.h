#ifndef __INCLUDE_OS_FS_H__
#define __INCLUDE_OS_FS_H__

#include <type.h>

/* macros of file system */
#define SUPERBLOCK_MAGIC 0xDF4C4459
#define NUM_FDESCS 16

#define SECTOR_SIZE 512
#define BLOCK_SIZE 4096
#define SECTORS_PER_BLOCK (BLOCK_SIZE / SECTOR_SIZE)

#define N_DIRECT 6
#define N_INDIRECT 3
#define N_D_INDIRECT 1

#define MAX_NAME_LEN 27 // 预留1字节给结束符 '\0'
#define MAX_PATH_LEN 256

#define ROOT_INO 0

#define S_IFREG 0x8000
#define S_IFDIR 0x4000

/* ls option flags */
#define LS_OPT_LONG 0x1
#define LS_OPT_ALL  0x2

/* data structures of file system */
typedef struct superblock {
    // TODO [P6-task1]: Implement the data structure of superblock
    uint32_t magic;             // 必须是 SUPERBLOCK_MAGIC
    uint32_t fs_size;           // 文件系统大小
    uint32_t start_sector;      // 文件系统在 SD 卡的起始扇区号

    uint32_t block_map_offset;  // Block Map 起始偏移 (相对于 start_sector)
    uint32_t inode_map_offset;  // Inode Map 起始偏移
    uint32_t inode_offset;      // Inode Table 起始偏移
    uint32_t data_offset;       // Data Region 起始偏移

    uint32_t total_inode_num;   // 总 Inode 数量
    uint32_t total_block_num;   // 总数据块数量

    uint32_t sz_inode;          // Inode 大小（64 B）
    uint32_t sz_dentry;         // Dentry 大小（32 B）
    
    uint8_t  pad[512 - 4 * 11]; // 剩余填充字节，保证占据 512 字节
} superblock_t;

typedef struct dentry {
    // TODO [P6-task1]: Implement the data structure of directory entry
    uint32_t ino;               // 该文件名对应的 inode 编号
    char     name[MAX_NAME_LEN + 1]; // 文件名 (以 \0 结尾)
} dentry_t;

typedef struct inode { 
    // TODO [P6-task1]: Implement the data structure of inode
    uint16_t mode;        // 文件类型和权限 (rwx, file/dir)
    uint16_t nlinks;      // 硬链接数
    uint32_t size;        // 文件大小（字节数）
    uint32_t atime;       // 访问时间
    uint32_t mtime;       // 修改时间
    uint32_t ctime;       // 创建时间
    uint32_t blocks;      // 占用的块数

    // 数据块索引
    uint32_t direct[N_DIRECT]; // 直接指向数据块
    uint32_t indirect[N_INDIRECT];  // 指向一个存满块号的 Block
    uint32_t doubly_indirect[N_D_INDIRECT]; // 指向一个存满 "Indirect Block块号" 的 Block
} inode_t;

typedef struct fdesc {
    // TODO [P6-task2]: Implement the data structure of file descriptor
    int used;         // 是否正在被使用
    int flags;        // O_RDONLY / O_WRONLY / O_RDWR
    uint32_t ino;     // 关联的 inode 编号
    uint32_t roffset; // 当前读偏移（字节）
    uint32_t woffset; // 当前写偏移（字节）
} fdesc_t;

/* modes of do_open */
#define O_RDONLY 1  /* read only open */
#define O_WRONLY 2  /* write only open */
#define O_RDWR   3  /* read/write open */

/* whence of do_lseek */
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

/* fs function declarations */
extern int do_mkfs(void);
extern int do_statfs(void);
extern int do_cd(char *path);
extern int do_mkdir(char *path);
extern int do_rmdir(char *path);
extern int do_ls(char *path, int option);
extern int do_pwd(void);
extern int do_open(char *path, int mode);
extern int do_read(int fd, char *buff, int length);
extern int do_write(int fd, char *buff, int length);
extern int do_close(int fd);
extern int do_ln(char *src_path, char *dst_path);
extern int do_rm(char *path);
extern int do_lseek(int fd, int offset, int whence);

#endif