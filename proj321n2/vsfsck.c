#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include "vsfs.h"

// Global data structures to track file system state
uint8_t *fs_image = NULL;
uint8_t inode_bitmap[BLOCK_SIZE];
uint8_t data_bitmap[BLOCK_SIZE];
bool data_block_refs[TOTAL_BLOCKS];  // Tracks which blocks are referenced by inodes
int errors_found = 0;
int errors_fixed = 0;

// Utility functions
void *get_block(int block_num) {
    if (block_num < 0 || block_num >= TOTAL_BLOCKS) {
        printf("Error: Block number %d out of range\n", block_num);
        return NULL;
    }
    return fs_image + (block_num * BLOCK_SIZE);
}

superblock_t *get_superblock() {
    return (superblock_t *)get_block(SUPERBLOCK_BLOCK);
}

inode_t *get_inode(int inode_num) {
    if (inode_num < 0 || inode_num >= INODE_COUNT) {
        printf("Error: Inode number %d out of range\n", inode_num);
        return NULL;
    }
    
    superblock_t *sb = get_superblock();
    uint8_t *inode_table = get_block(sb->inode_table_start);
    return (inode_t *)(inode_table + (inode_num * INODE_SIZE));
}

bool is_bitmap_bit_set(uint8_t *bitmap, int bit_index) {
    int byte_index = bit_index / 8;
    int bit_offset = bit_index % 8;
    return (bitmap[byte_index] & (1 << bit_offset)) != 0;
}

void set_bitmap_bit(uint8_t *bitmap, int bit_index) {
    int byte_index = bit_index / 8;
    int bit_offset = bit_index % 8;
    bitmap[byte_index] |= (1 << bit_offset);
}

void clear_bitmap_bit(uint8_t *bitmap, int bit_index) {
    int byte_index = bit_index / 8;
    int bit_offset = bit_index % 8;
    bitmap[byte_index] &= ~(1 << bit_offset);
}

bool is_valid_inode(inode_t *inode) {
    return inode->links_count > 0 && inode->dtime == 0;
}

void report_error(error_type_t error, int block_or_inode, bool fixed) {
    errors_found++;
    if (fixed) errors_fixed++;

    char *status = fixed ? "FIXED" : "UNFIXED";
    
    switch (error) {
        case ERR_SUPERBLOCK_MAGIC:
            printf("ERROR: Invalid superblock magic number %x\n", block_or_inode);
            break;
        case ERR_SUPERBLOCK_BLOCKSIZE:
            printf("ERROR: Invalid block size %d\n", block_or_inode);
            break;
        case ERR_SUPERBLOCK_BLOCKCOUNT:
            printf("ERROR: Invalid block count %d\n", block_or_inode);
            break;
        case ERR_SUPERBLOCK_POINTERS:
            printf("ERROR: Invalid block pointers in superblock\n");
            break;
        case ERR_SUPERBLOCK_INODESIZE:
            printf("ERROR: Invalid inode size %d\n", block_or_inode);
            break;
        case ERR_DATA_BITMAP_UNREF:
            printf("ERROR: Block %d marked as used in data bitmap but not referenced by any inode (%s)\n", 
                   block_or_inode, status);
            break;
        case ERR_DATA_BITMAP_MISSING:
            printf("ERROR: Block %d referenced by inode but not marked in data bitmap (%s)\n", 
                   block_or_inode, status);
            break;
        case ERR_INODE_BITMAP_INVALID:
            printf("ERROR: Inode %d marked as used but invalid (%s)\n", 
                   block_or_inode, status);
            break;
        case ERR_INODE_BITMAP_MISSING:
            printf("ERROR: Valid inode %d not marked in inode bitmap (%s)\n", 
                   block_or_inode, status);
            break;
        case ERR_DUPLICATE_BLOCK:
            printf("ERROR: Block %d referenced by multiple inodes (%s)\n", 
                   block_or_inode, status);
            break;
        case ERR_BAD_BLOCK_INDEX:
            printf("ERROR: Bad block index %d out of valid range (%s)\n", 
                   block_or_inode, status);
            break;
        default:
            printf("ERROR: Unknown error type for block/inode %d\n", block_or_inode);
    }
}

// Check and fix functions
bool check_fix_superblock() {
    superblock_t *sb = get_superblock();
    bool ok = true;
    
    // Check magic number
    if (sb->magic != MAGIC_BYTES) {
        report_error(ERR_SUPERBLOCK_MAGIC, sb->magic, true);
        sb->magic = MAGIC_BYTES;
        ok = false;
    }
    
    // Check block size
    if (sb->block_size != BLOCK_SIZE) {
        report_error(ERR_SUPERBLOCK_BLOCKSIZE, sb->block_size, true);
        sb->block_size = BLOCK_SIZE;
        ok = false;
    }
    
    // Check total blocks
    if (sb->total_blocks != TOTAL_BLOCKS) {
        report_error(ERR_SUPERBLOCK_BLOCKCOUNT, sb->total_blocks, true);
        sb->total_blocks = TOTAL_BLOCKS;
        ok = false;
    }
    
    // Check block pointers
    bool pointers_ok = true;
    
    if (sb->inode_bitmap_block != INODE_BITMAP_BLOCK) {
        pointers_ok = false;
        sb->inode_bitmap_block = INODE_BITMAP_BLOCK;
    }
    
    if (sb->data_bitmap_block != DATA_BITMAP_BLOCK) {
        pointers_ok = false;
        sb->data_bitmap_block = DATA_BITMAP_BLOCK;
    }
    
    if (sb->inode_table_start != INODE_TABLE_START_BLOCK) {
        pointers_ok = false;
        sb->inode_table_start = INODE_TABLE_START_BLOCK;
    }
    
    if (sb->first_data_block != DATA_BLOCK_START) {
        pointers_ok = false;
        sb->first_data_block = DATA_BLOCK_START;
    }
    
    if (!pointers_ok) {
        report_error(ERR_SUPERBLOCK_POINTERS, 0, true);
        ok = false;
    }
    
    // Check inode size and count
    if (sb->inode_size != INODE_SIZE) {
        report_error(ERR_SUPERBLOCK_INODESIZE, sb->inode_size, true);
        sb->inode_size = INODE_SIZE;
        ok = false;
    }

    if (sb->inode_count != INODE_COUNT) {
        report_error(ERR_SUPERBLOCK_INODESIZE, sb->inode_count, true);
        sb->inode_count = INODE_COUNT;
        ok = false;
    }
    
    return ok;
}

void process_block_pointer(int block_num, int *data_block_refs_count) {
    if (block_num == 0) return; // Skip null blocks
    
    if (block_num < DATA_BLOCK_START || block_num >= TOTAL_BLOCKS) {
        report_error(ERR_BAD_BLOCK_INDEX, block_num, false);
        return;
    }
    
    if (data_block_refs[block_num]) {
        report_error(ERR_DUPLICATE_BLOCK, block_num, false);
    }
    
    data_block_refs[block_num] = true;
    (*data_block_refs_count)++;
}

void process_indirect_block(int block_num, int level, int *data_block_refs_count) {
    if (block_num == 0) return;
    
    // First, check if the indirect block itself is valid
    process_block_pointer(block_num, data_block_refs_count);
    
    // Now check all the blocks it points to
    uint32_t *indirect_block = (uint32_t *)get_block(block_num);
    int entries_per_block = BLOCK_SIZE / sizeof(uint32_t);
    
    for (int i = 0; i < entries_per_block; i++) {
        uint32_t entry = indirect_block[i];
        if (entry == 0) continue;
        
        if (level > 1) {
            // If this is a multilevel indirect block, process recursively
            process_indirect_block(entry, level - 1, data_block_refs_count);
        } else {
            // Otherwise, it points directly to data
            process_block_pointer(entry, data_block_refs_count);
        }
    }
}

void check_data_and_inode_bitmaps() {
    superblock_t *sb = get_superblock();
    int data_block_refs_count = 0;
    
    // Read bitmaps
    memcpy(inode_bitmap, get_block(sb->inode_bitmap_block), BLOCK_SIZE);
    memcpy(data_bitmap, get_block(sb->data_bitmap_block), BLOCK_SIZE);
    
    // Clear data block reference tracking
    memset(data_block_refs, 0, sizeof(data_block_refs));
    
    // Process inode table and track block references
    for (int i = 0; i < sb->inode_count; i++) {
        inode_t *inode = get_inode(i);
        bool bitmap_set = is_bitmap_bit_set(inode_bitmap, i);
        bool inode_valid = is_valid_inode(inode);
        
        // Check inode bitmap consistency
        if (bitmap_set && !inode_valid) {
            report_error(ERR_INODE_BITMAP_INVALID, i, true);
            clear_bitmap_bit(inode_bitmap, i);
        } else if (!bitmap_set && inode_valid) {
            report_error(ERR_INODE_BITMAP_MISSING, i, true);
            set_bitmap_bit(inode_bitmap, i);
        }
        
        // Skip invalid inodes for block checking
        if (!inode_valid) continue;
        
        // Process direct blocks
        for (int j = 0; j < 10; j++) {
            process_block_pointer(inode->direct_blocks[j], &data_block_refs_count);
        }
        
        // Process indirect blocks
        process_indirect_block(inode->single_indirect, 1, &data_block_refs_count);
        process_indirect_block(inode->double_indirect, 2, &data_block_refs_count);
        process_indirect_block(inode->triple_indirect, 3, &data_block_refs_count);
    }
    
    // Write updated inode bitmap back to image
    memcpy(get_block(sb->inode_bitmap_block), inode_bitmap, BLOCK_SIZE);
    
    // Check data bitmap consistency
    for (int i = DATA_BLOCK_START; i < TOTAL_BLOCKS; i++) {
        bool bitmap_set = is_bitmap_bit_set(data_bitmap, i);
        bool block_referenced = data_block_refs[i];
        
        if (bitmap_set && !block_referenced) {
            report_error(ERR_DATA_BITMAP_UNREF, i, true);
            clear_bitmap_bit(data_bitmap, i);
        } else if (!bitmap_set && block_referenced) {
            report_error(ERR_DATA_BITMAP_MISSING, i, true);
            set_bitmap_bit(data_bitmap, i);
        }
    }
    
    // Write updated data bitmap back to image
    memcpy(get_block(sb->data_bitmap_block), data_bitmap, BLOCK_SIZE);
}

// Main function
int main(int argc, char *argv[]) {
    if (argc != 2) {
        printf("Usage: %s <vsfs_image_file>\n", argv[0]);
        return 1;
    }
    
    // Open the file system image
    FILE *img_file = fopen(argv[1], "r+b");
    if (!img_file) {
        perror("Error opening file system image");
        return 1;
    }
    
    // Allocate memory for the file system image
    fs_image = (uint8_t *)malloc(TOTAL_BLOCKS * BLOCK_SIZE);
    if (!fs_image) {
        perror("Error allocating memory");
        fclose(img_file);
        return 1;
    }
    
    // Read the entire file system image into memory
    size_t read_size = fread(fs_image, 1, TOTAL_BLOCKS * BLOCK_SIZE, img_file);
    if (read_size != TOTAL_BLOCKS * BLOCK_SIZE) {
        fprintf(stderr, "Error reading file system image (read %zu bytes, expected %d bytes)\n", 
               read_size, TOTAL_BLOCKS * BLOCK_SIZE);
        free(fs_image);
        fclose(img_file);
        return 1;
    }
    
    printf("Starting VSFS consistency check...\n");
    
    // Run checks and fixes
    check_fix_superblock();
    check_data_and_inode_bitmaps();
    
    // Write the fixed file system image back to disk
    fseek(img_file, 0, SEEK_SET);
    size_t write_size = fwrite(fs_image, 1, TOTAL_BLOCKS * BLOCK_SIZE, img_file);
    if (write_size != TOTAL_BLOCKS * BLOCK_SIZE) {
        fprintf(stderr, "Error writing fixed file system image\n");
        free(fs_image);
        fclose(img_file);
        return 1;
    }
    
    // Summary
    printf("\nConsistency check complete.\n");
    printf("Errors found: %d\n", errors_found);
    printf("Errors fixed: %d\n", errors_fixed);
    
    // Clean up
    free(fs_image);
    fclose(img_file);
    
    return 0;
}