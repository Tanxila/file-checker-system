#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define BLOCK_SIZE 4096
#define TOTAL_BLOCKS 64
#define INODE_SIZE 256
#define INODE_COUNT 80
#define DATA_BLOCK_COUNT 56
#define MAGIC_NUMBER 0xD34D

typedef struct {
    uint16_t magic;          // Magic number (0xD34D)
    uint32_t block_size;     // Block size (4096)
    uint32_t total_blocks;   // Total blocks (64)
    uint32_t inode_bitmap;   // Block number of inode bitmap (1)
    uint32_t data_bitmap;    // Block number of data bitmap (2)
    uint32_t inode_table;    // Start block of inode table (3)
    uint32_t data_blocks;    // First data block (8)
    uint32_t inode_size;     // Size of inode (256)
    uint32_t inode_count;    // Number of inodes
    char reserved[4058];     // Reserved space
} superblock_t;

typedef struct {
    uint32_t mode;           // File mode
    uint32_t uid;            // User ID
    uint32_t gid;            // Group ID
    uint32_t size;           // File size in bytes
    uint32_t atime;          // Last access time
    uint32_t ctime;          // Creation time
    uint32_t mtime;          // Last modification time
    uint32_t dtime;          // Deletion time (0 if not deleted)
    uint32_t links_count;    // Number of hard links
    uint32_t blocks_count;   // Number of data blocks
    uint32_t direct_blocks;  // Direct block pointers
    uint32_t single_indirect; // Single indirect block pointer
    uint32_t double_indirect; // Double indirect block pointer
    uint32_t triple_indirect; // Triple indirect block pointer
    char reserved[156];      // Reserved space
} inode_t;

int main() {
    FILE *fp = fopen("fs_image.bin", "wb");
    if (!fp) {
        perror("Error creating file system image");
        return 1;
    }

    // Allocate buffer for the entire file system
    unsigned char *fs_image = calloc(TOTAL_BLOCKS, BLOCK_SIZE);
    if (!fs_image) {
        perror("Memory allocation failed");
        fclose(fp);
        return 1;
    }

    // Initialize superblock (block 0)
    superblock_t superblock = {
        .magic = MAGIC_NUMBER,
        .block_size = BLOCK_SIZE,
        .total_blocks = TOTAL_BLOCKS,
        .inode_bitmap = 1,
        .data_bitmap = 2,
        .inode_table = 3,
        .data_blocks = 8,
        .inode_size = INODE_SIZE,
        .inode_count = INODE_COUNT
    };
    memcpy(fs_image, &superblock, sizeof(superblock_t));

    // Initialize inode bitmap (block 1, all free)
    unsigned char inode_bitmap[BLOCK_SIZE] = {0};

    // Initialize data bitmap (block 2, all free)
    unsigned char data_bitmap[BLOCK_SIZE] = {0};

    // Initialize inode table (blocks 3-7, all inodes unused)
    inode_t inode = {0}; // All fields zero (invalid inode)
    for (int i = 0; i < INODE_COUNT; i++) {
        int block = 3 + (i * INODE_SIZE) / BLOCK_SIZE;
        int offset = (i * INODE_SIZE) % BLOCK_SIZE;
        memcpy(fs_image + (block * BLOCK_SIZE) + offset, &inode, INODE_SIZE);
    }

    // Write the file system image
    fwrite(fs_image, BLOCK_SIZE, TOTAL_BLOCKS, fp);

    // Clean up
    free(fs_image);
    fclose(fp);
    printf("File system image created: fs_image.bin\n");
    return 0;
}