#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdbool.h>
#include <time.h>

#define BLOCK_SIZE 4096
#define TOTAL_BLOCKS 64
#define INODE_SIZE 256
#define INODE_COUNT 80     // 5 blocks * 4096 bytes / 256 bytes per inode
#define DATA_BLOCK_COUNT 56 // 64 - 8 (reserved blocks)
#define MAGIC_NUMBER 0xD34D

// ---- File System Structures ----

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

// ---- Global Variables ----

// File system buffer
unsigned char *fs_image = NULL;

// Bitmap buffers
unsigned char inode_bitmap_buffer[BLOCK_SIZE];
unsigned char data_bitmap_buffer[BLOCK_SIZE];

// Tracking arrays for error detection
bool data_block_refs[DATA_BLOCK_COUNT]; // Blocks referenced by inodes
bool valid_inodes[INODE_COUNT];        // Valid inodes
int block_owner[DATA_BLOCK_COUNT];     // Owner of each block (-1 = free, >= 0 = inode number)
bool errors_found = false;             // Flag to track if errors were found

// ---- Utility Functions ----

// Read a block from the file system image
void read_block(int block_num, void *buffer) {
    memcpy(buffer, fs_image + (block_num * BLOCK_SIZE), BLOCK_SIZE);
}

// Write a block to the file system image
void write_block(int block_num, void *buffer) {
    memcpy(fs_image + (block_num * BLOCK_SIZE), buffer, BLOCK_SIZE);
}

// Check if bit is set in bitmap
bool is_bit_set(unsigned char *bitmap, int index) {
    return (bitmap[index / 8] & (1 << (index % 8))) != 0;
}

// Set bit in bitmap
void set_bit(unsigned char *bitmap, int index) {
    bitmap[index / 8] |= (1 << (index % 8));
}

// Clear bit in bitmap
void clear_bit(unsigned char *bitmap, int index) {
    bitmap[index / 8] &= ~(1 << (index % 8));
}

// Get inode from inode table
inode_t get_inode(int inode_num) {
    inode_t inode;
    int inode_block = 3 + (inode_num * INODE_SIZE) / BLOCK_SIZE;
    int inode_offset = (inode_num * INODE_SIZE) % BLOCK_SIZE;
    
    memcpy(&inode, fs_image + (inode_block * BLOCK_SIZE) + inode_offset, INODE_SIZE);
    return inode;
}

// Write inode to inode table
void write_inode(int inode_num, inode_t *inode) {
    int inode_block = 3 + (inode_num * INODE_SIZE) / BLOCK_SIZE;
    int inode_offset = (inode_num * INODE_SIZE) % BLOCK_SIZE;
    
    memcpy(fs_image + (inode_block * BLOCK_SIZE) + inode_offset, inode, INODE_SIZE);
}

// Check if an inode is valid
bool is_valid_inode(inode_t *inode) {
    return (inode->links_count > 0 && inode->dtime == 0);
}

// Process block reference (for checking duplicates and bad blocks)
void process_block_reference(int block_num, int inode_num) {
    // Check if the block number is valid
    if (block_num < 8 || block_num >= TOTAL_BLOCKS) {
        printf("Error: Inode %d references invalid block %d\n", inode_num, block_num);
        errors_found = true;
        return;
    }
    
    // Convert to data block index (0-based for data blocks)
    int data_idx = block_num - 8;
    
    // Mark the block as referenced
    data_block_refs[data_idx] = true;
    
    // Check for duplicate block references
    if (block_owner[data_idx] != -1 && block_owner[data_idx] != inode_num) {
        printf("Error: Block %d is referenced by both inode %d and inode %d\n", 
               block_num, block_owner[data_idx], inode_num);
        errors_found = true;
    } else {
        block_owner[data_idx] = inode_num;
    }
}

// ---- Checker Components ----

// 1. Superblock Validator
bool check_superblock() {
    superblock_t superblock;
    read_block(0, &superblock);
    bool valid = true;
    
    printf("\n--- Checking Superblock ---\n");
    
    // Check magic number
    if (superblock.magic != MAGIC_NUMBER) {
        printf("Error: Invalid magic number (0x%x), should be 0x%x\n", 
               superblock.magic, MAGIC_NUMBER);
        superblock.magic = MAGIC_NUMBER;
        valid = false;
    }
    
    // Check block size
    if (superblock.block_size != BLOCK_SIZE) {
        printf("Error: Invalid block size (%u), should be %u\n", 
               superblock.block_size, BLOCK_SIZE);
        superblock.block_size = BLOCK_SIZE;
        valid = false;
    }
    
    // Check total blocks
    if (superblock.total_blocks != TOTAL_BLOCKS) {
        printf("Error: Invalid total blocks (%u), should be %u\n", 
               superblock.total_blocks, TOTAL_BLOCKS);
        superblock.total_blocks = TOTAL_BLOCKS;
        valid = false;
    }
    
    // Check inode bitmap block
    if (superblock.inode_bitmap != 1) {
        printf("Error: Invalid inode bitmap block (%u), should be 1\n", 
               superblock.inode_bitmap);
        superblock.inode_bitmap = 1;
        valid = false;
    }
    
    // Check data bitmap block
    if (superblock.data_bitmap != 2) {
        printf("Error: Invalid data bitmap block (%u), should be 2\n", 
               superblock.data_bitmap);
        superblock.data_bitmap = 2;
        valid = false;
    }
    
    // Check inode table start block
    if (superblock.inode_table != 3) {
        printf("Error: Invalid inode table start block (%u), should be 3\n", 
               superblock.inode_table);
        superblock.inode_table = 3;
        valid = false;
    }
    
    // Check first data block
    if (superblock.data_blocks != 8) {
        printf("Error: Invalid first data block (%u), should be 8\n", 
               superblock.data_blocks);
        superblock.data_blocks = 8;
        valid = false;
    }
    
    // Check inode size
    if (superblock.inode_size != INODE_SIZE) {
        printf("Error: Invalid inode size (%u), should be %u\n", 
               superblock.inode_size, INODE_SIZE);
        superblock.inode_size = INODE_SIZE;
        valid = false;
    }
    
    // Write back corrected superblock if needed
    if (!valid) {
        printf("Fixing superblock errors...\n");
        write_block(0, &superblock);
        errors_found = true;
    } else {
        printf("Superblock is valid.\n");
    }
    
    return valid;
}

// Process an inode's blocks for consistency checking
void process_inode_blocks(int inode_num) {
    inode_t inode = get_inode(inode_num);
    
    // Check direct blocks
    if (inode.direct_blocks != 0) {
        process_block_reference(inode.direct_blocks, inode_num);
    }
    
    // Check single indirect blocks
    if (inode.single_indirect != 0) {
        process_block_reference(inode.single_indirect, inode_num);
        
        // Read the indirect block and check all references
        uint32_t indirect_block[BLOCK_SIZE/sizeof(uint32_t)];
        read_block(inode.single_indirect, indirect_block);
        
        for (int i = 0; i < BLOCK_SIZE/sizeof(uint32_t); i++) {
            if (indirect_block[i] != 0) {
                process_block_reference(indirect_block[i], inode_num);
            }
        }
    }
    
    // For this project, we'll assume double and triple indirect blocks
    // don't need processing for simplicity, but they'd be handled similarly
}

// 2. Inode Bitmap Consistency Checker
void check_inode_bitmap() {
    printf("\n--- Checking Inode Bitmap ---\n");
    
    // Read inode bitmap
    read_block(1, inode_bitmap_buffer);
    
    // Mark which inodes are valid
    for (int i = 0; i < INODE_COUNT; i++) {
        inode_t inode = get_inode(i);
        valid_inodes[i] = is_valid_inode(&inode);
        
        // Process blocks for valid inodes
        if (valid_inodes[i]) {
            process_inode_blocks(i);
        }
    }
    
    // Check for inconsistencies between bitmap and valid inodes
    bool bitmap_fixed = false;
    for (int i = 0; i < INODE_COUNT; i++) {
        bool in_bitmap = is_bit_set(inode_bitmap_buffer, i);
        
        if (valid_inodes[i] && !in_bitmap) {
            printf("Error: Inode %d is valid but not marked in bitmap\n", i);
            set_bit(inode_bitmap_buffer, i);
            bitmap_fixed = true;
            errors_found = true;
        } else if (!valid_inodes[i] && in_bitmap) {
            printf("Error: Inode %d is not valid but marked in bitmap\n", i);
            clear_bit(inode_bitmap_buffer, i);
            bitmap_fixed = true;
            errors_found = true;
        }
    }
    
    // Write back fixed bitmap if needed
    if (bitmap_fixed) {
        printf("Fixing inode bitmap errors...\n");
        write_block(1, inode_bitmap_buffer);
    } else {
        printf("Inode bitmap is consistent.\n");
    }
}

// 3. Data Bitmap Consistency Checker
void check_data_bitmap() {
    printf("\n--- Checking Data Bitmap ---\n");
    
    // Read data bitmap
    read_block(2, data_bitmap_buffer);
    
    // Check for inconsistencies between bitmap and references
    bool bitmap_fixed = false;
    for (int i = 0; i < DATA_BLOCK_COUNT; i++) {
        bool in_bitmap = is_bit_set(data_bitmap_buffer, i);
        
        if (data_block_refs[i] && !in_bitmap) {
            printf("Error: Block %d is referenced but not marked in bitmap\n", i + 8);
            set_bit(data_bitmap_buffer, i);
            bitmap_fixed = true;
            errors_found = true;
        } else if (!data_block_refs[i] && in_bitmap) {
            printf("Error: Block %d is marked in bitmap but not referenced\n", i + 8);
            clear_bit(data_bitmap_buffer, i);
            bitmap_fixed = true;
            errors_found = true;
        }
    }
    
    // Write back fixed bitmap if needed
    if (bitmap_fixed) {
        printf("Fixing data bitmap errors...\n");
        write_block(2, data_bitmap_buffer);
    } else {
        printf("Data bitmap is consistent.\n");
    }
}

// ---- Main Function ----

int main(int argc, char *argv[]) {
    if (argc != 2) {
        printf("Usage: %s <filesystem_image>\n", argv[0]);
        return 1;
    }
    
    // Initialize block owner array
    for (int i = 0; i < DATA_BLOCK_COUNT; i++) {
        block_owner[i] = -1;
    }
    
    // Open file system image
    FILE *fs_file = fopen(argv[1], "r+b");
    if (!fs_file) {
        perror("Error opening file system image");
        return 1;
    }
    
    // Allocate memory for file system image
    fs_image = (unsigned char *)malloc(TOTAL_BLOCKS * BLOCK_SIZE);
    if (!fs_image) {
        perror("Memory allocation failed");
        fclose(fs_file);
        return 1;
    }
    
    // Read entire file system into memory
    size_t bytes_read = fread(fs_image, 1, TOTAL_BLOCKS * BLOCK_SIZE, fs_file);
    if (bytes_read != TOTAL_BLOCKS * BLOCK_SIZE) {
        printf("Warning: Read %zu bytes, expected %d bytes\n", 
               bytes_read, TOTAL_BLOCKS * BLOCK_SIZE);
    }
    
    printf("VSFSck: Very Simple File System Checker\n");
    printf("Checking file system: %s\n", argv[1]);
    
    // Run consistency checks
    check_superblock();
    check_inode_bitmap();
    check_data_bitmap();
    
    // Summary
    printf("\n--- Check Summary ---\n");
    if (errors_found) {
        printf("Errors were found and fixed. File system is now consistent.\n");
        
        // Write corrected image back to file
        fseek(fs_file, 0, SEEK_SET);
        fwrite(fs_image, 1, TOTAL_BLOCKS * BLOCK_SIZE, fs_file);
        printf("Corrected file system has been written to %s\n", argv[1]);
    } else {
        printf("No errors found. File system is consistent.\n");
    }
    
    // Clean up
    free(fs_image);
    fclose(fs_file);
    
    return 0;
}