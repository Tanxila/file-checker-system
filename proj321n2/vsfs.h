#ifndef VSFS_H
#define VSFS_H

#include <stdint.h>

#define BLOCK_SIZE 4096
#define TOTAL_BLOCKS 64
#define MAGIC_BYTES 0xD34D
#define INODE_SIZE 256
#define INODE_COUNT 80   // 5 blocks * 4096 bytes / 256 bytes per inode

// Block numbers for key structures
#define SUPERBLOCK_BLOCK 0
#define INODE_BITMAP_BLOCK 1
#define DATA_BITMAP_BLOCK 2
#define INODE_TABLE_START_BLOCK 3
#define DATA_BLOCK_START 8

// Superblock structure
typedef struct {
    uint16_t magic;              // Magic number (0xD34D)
    uint32_t block_size;         // Size of each block (4096 bytes)
    uint32_t total_blocks;       // Total number of blocks (64)
    uint32_t inode_bitmap_block; // Block number of inode bitmap (1)
    uint32_t data_bitmap_block;  // Block number of data bitmap (2)
    uint32_t inode_table_start;  // Starting block of inode table (3)
    uint32_t first_data_block;   // First data block number (8)
    uint32_t inode_size;         // Size of each inode (256 bytes)
    uint32_t inode_count;        // Number of inodes
    uint8_t reserved[4058];      // Reserved space
} superblock_t;

// Inode structure
typedef struct {
    uint32_t mode;               // File mode
    uint32_t uid;                // User ID of owner
    uint32_t gid;                // Group ID of owner
    uint32_t size;               // File size in bytes
    uint32_t atime;              // Last access time
    uint32_t ctime;              // Creation time
    uint32_t mtime;              // Last modification time
    uint32_t dtime;              // Deletion time (0 if not deleted)
    uint32_t links_count;        // Number of hard links to this inode
    uint32_t blocks_count;       // Number of data blocks allocated
    uint32_t direct_blocks[10];  // Direct block pointers
    uint32_t single_indirect;    // Single indirect block pointer
    uint32_t double_indirect;    // Double indirect block pointer
    uint32_t triple_indirect;    // Triple indirect block pointer
    uint8_t reserved[156];       // Reserved space
} inode_t;

// Error types
typedef enum {
    ERR_NONE,
    ERR_SUPERBLOCK_MAGIC,
    ERR_SUPERBLOCK_BLOCKSIZE,
    ERR_SUPERBLOCK_BLOCKCOUNT,
    ERR_SUPERBLOCK_POINTERS,
    ERR_SUPERBLOCK_INODESIZE,
    ERR_DATA_BITMAP_UNREF,
    ERR_DATA_BITMAP_MISSING,
    ERR_INODE_BITMAP_INVALID,
    ERR_INODE_BITMAP_MISSING,
    ERR_DUPLICATE_BLOCK,
    ERR_BAD_BLOCK_INDEX
} error_type_t;

#endif /* VSFS_H */