#define _FILE_OFFSET_BITS 64
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <inttypes.h>
#include <errno.h>
#include <time.h>
#include <assert.h>
#include <unistd.h>

#define BS 4096u        
#define INODE_SIZE 128u
#define ROOT_INO 1u
#define DIRECT_MAX 12


#pragma pack(push, 1)
typedef struct {
    uint32_t magic;         
    uint32_t version;
    uint32_t block_size;
    uint64_t total_blocks;
    uint64_t inode_count;
    uint64_t inode_bitmap_start;
    uint64_t inode_bitmap_blocks;
    uint64_t data_bitmap_start;  
    uint64_t data_bitmap_blocks;
    uint64_t inode_table_start;
    uint64_t inode_table_blocks;
    uint64_t data_region_start; 
    uint64_t data_region_blocks;
    uint64_t root_inode;
    uint64_t mtime_epoch;
    uint32_t flags;      
    uint32_t checksum;   
} superblock_t;
#pragma pack(pop)
_Static_assert(sizeof(superblock_t) == 116, "superblock must fit in one block");

#pragma pack(push,1)
typedef struct {
    uint16_t mode; 
    uint16_t links;
    uint32_t uid;  
    uint32_t gid;  
    uint64_t size_bytes; 
    uint64_t atime;  
    uint64_t mtime;  
    uint64_t ctime;  
    uint32_t direct[12];
    uint32_t reserved_0;
    uint32_t reserved_1; 
    uint32_t reserved_2;
    uint32_t proj_id;   
    uint32_t uid16_gid16;
    uint64_t xattr_ptr;  
    uint64_t inode_crc;  
} inode_t;
#pragma pack(pop)
_Static_assert(sizeof(inode_t)==INODE_SIZE, "inode size mismatch");

#pragma pack(push,1)
typedef struct {
    uint32_t inode_no;  
    uint8_t  type;      
    char     name[58];  
    uint8_t  checksum;  
} dirent64_t;
#pragma pack(pop)
_Static_assert(sizeof(dirent64_t)==64, "dirent size mismatch");


// ==========================DO NOT CHANGE THIS PORTION=========================
// These functions are there for your help. You should refer to the specifications to see how you can use them.
// ====================================CRC32====================================
uint32_t CRC32_TAB[256];
void crc32_init(void){
    for (uint32_t i=0;i<256;i++){
        uint32_t c=i;
        for(int j=0;j<8;j++) c = (c&1)?(0xEDB88320u^(c>>1)):(c>>1);
        CRC32_TAB[i]=c;
    }
}
uint32_t crc32(const void* data, size_t n){
    const uint8_t* p=(const uint8_t*)data; uint32_t c=0xFFFFFFFFu;
    for(size_t i=0;i<n;i++) c = CRC32_TAB[(c^p[i])&0xFF] ^ (c>>8);
    return c ^ 0xFFFFFFFFu;
}
// ====================================CRC32====================================

// WARNING: CALL THIS ONLY AFTER ALL OTHER SUPERBLOCK ELEMENTS HAVE BEEN FINALIZED
static uint32_t superblock_crc_finalize(superblock_t *sb) {
    sb->checksum = 0;
    uint32_t s = crc32((void *) sb, BS - 4);
    sb->checksum = s;
    return s;
}

// WARNING: CALL THIS ONLY AFTER ALL OTHER SUPERBLOCK ELEMENTS HAVE BEEN FINALIZED
void inode_crc_finalize(inode_t* ino){
    uint8_t tmp[INODE_SIZE]; memcpy(tmp, ino, INODE_SIZE);
    // zero crc area before computing
    memset(&tmp[120], 0, 8);
    uint32_t c = crc32(tmp, 120);
    ino->inode_crc = (uint64_t)c; // low 4 bytes carry the crc
}

// WARNING: CALL THIS ONLY AFTER ALL OTHER SUPERBLOCK ELEMENTS HAVE BEEN FINALIZED
void dirent_checksum_finalize(dirent64_t* de) {
    const uint8_t* p = (const uint8_t*)de;
    uint8_t x = 0;
    for (int i = 0; i < 63; i++) x ^= p[i];
    de->checksum = x;
}



void print_usage() {
    printf("Usage: mkfs_builder --image <output.img> --size-kib <180..4096> --inodes <128..512>\n");
}

void set_bit(uint8_t *bitmap, uint64_t bit_index) {
    uint64_t byte_index = bit_index / 8;
    uint8_t bit_offset = bit_index % 8;
    bitmap[byte_index] |= (1 << bit_offset);
}

int write_block(FILE *fp, uint64_t block_num, const void *data) {
    if (fseek(fp, block_num * BS, SEEK_SET) != 0) {
        return -1;
    }
    return fwrite(data, BS, 1, fp) == 1 ? 0 : -1;
}

int main(int argc, char *argv[]) {
    char *image_name = NULL;
    uint64_t size_kib = 0;
    uint64_t inode_count = 0;
    

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--image") == 0 && i + 1 < argc) {
            image_name = argv[++i];
        } else if (strcmp(argv[i], "--size-kib") == 0 && i + 1 < argc) {
            size_kib = strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--inodes") == 0 && i + 1 < argc) {
            inode_count = strtoull(argv[++i], NULL, 10);
        }
    }
    

    if (!image_name || size_kib < 180 || size_kib > 4096 || inode_count < 128 || inode_count > 512 || size_kib % 4 != 0) {
        print_usage();
        return 1;
    }
    
    crc32_init();
    
    // Calculate filesystem layout
    uint64_t total_blocks = (size_kib * 1024) / BS;
    uint64_t inode_table_blocks = (inode_count * INODE_SIZE + BS - 1) / BS;
    
    // Layout: superblock(1) + inode_bitmap(1) + data_bitmap(1) + inode_table + data_region
    uint64_t data_region_start = 3 + inode_table_blocks;
    uint64_t data_region_blocks = total_blocks - data_region_start;
    
    if (data_region_blocks < 1) {
        fprintf(stderr, "Error: Not enough space for data region\n");
        return 1;
    }
    
    // Creating and initializing superblock
    superblock_t sb = {0};
    sb.magic = 0x4D565346;
    sb.version = 1;
    sb.block_size = BS;
    sb.total_blocks = total_blocks;
    sb.inode_count = inode_count;
    sb.inode_bitmap_start = 1;
    sb.inode_bitmap_blocks = 1;
    sb.data_bitmap_start = 2;
    sb.data_bitmap_blocks = 1;
    sb.inode_table_start = 3;
    sb.inode_table_blocks = inode_table_blocks;
    sb.data_region_start = data_region_start;
    sb.data_region_blocks = data_region_blocks;
    sb.root_inode = ROOT_INO;
    sb.mtime_epoch = time(NULL);
    sb.flags = 0;
    
    // Creating root directory inode
    inode_t root_inode = {0};
    root_inode.mode = 040000; 
    root_inode.links = 2;     
    root_inode.uid = 0;
    root_inode.gid = 0;
    root_inode.size_bytes = 2 * sizeof(dirent64_t); // . and .. entries
    root_inode.atime = sb.mtime_epoch;
    root_inode.mtime = sb.mtime_epoch;
    root_inode.ctime = sb.mtime_epoch;
    root_inode.direct[0] = data_region_start; // first data block for root directory
    for (int i = 1; i < DIRECT_MAX; i++) {
        root_inode.direct[i] = 0;
    }
    root_inode.reserved_0 = 0;
    root_inode.reserved_1 = 0;
    root_inode.reserved_2 = 0;
    root_inode.proj_id = 10;
    root_inode.uid16_gid16 = 0;
    root_inode.xattr_ptr = 0;
    
    // Create root directory entries (. and ..)
    dirent64_t root_entries[2] = {0};
    
    // . entry
    root_entries[0].inode_no = ROOT_INO;
    root_entries[0].type = 2; // directory
    strcpy(root_entries[0].name, ".");
    
    // .. entry
    root_entries[1].inode_no = ROOT_INO;
    root_entries[1].type = 2; // directory
    strcpy(root_entries[1].name, "..");
    
    // Create bitmaps
    uint8_t *inode_bitmap = calloc(1, BS);
    uint8_t *data_bitmap = calloc(1, BS);
    
    if (!inode_bitmap || !data_bitmap) {
        fprintf(stderr, "Error: Memory allocation failed\n");
        free(inode_bitmap);
        free(data_bitmap);
        return 1;
    }
    
    // Set bit 0 in inode bitmap (inode 1 is used for root)
    set_bit(inode_bitmap, 0);
    
    // Set bit 0 in data bitmap (first data block is used for root directory)
    set_bit(data_bitmap, 0);
    
    // Open output file
    FILE *fp = fopen(image_name, "wb");
    if (!fp) {
        fprintf(stderr, "Error: Cannot create image file %s: %s\n", 
                image_name, strerror(errno));
        free(inode_bitmap);
        free(data_bitmap);
        return 1;
    }
    
    // Finalize checksums
    superblock_crc_finalize(&sb);
    inode_crc_finalize(&root_inode);
    dirent_checksum_finalize(&root_entries[0]);
    dirent_checksum_finalize(&root_entries[1]);
    
    // Write filesystem to disk
    
    // Write superblock (block 0)
    uint8_t *sb_block = calloc(1, BS);
    memcpy(sb_block, &sb, sizeof(superblock_t));
    if (write_block(fp, 0, sb_block) != 0) {
        fprintf(stderr, "Error writing superblock\n");
        goto cleanup;
    }
    free(sb_block);
    
    // Write inode bitmap (block 1)
    if (write_block(fp, 1, inode_bitmap) != 0) {
        fprintf(stderr, "Error writing inode bitmap\n");
        goto cleanup;
    }
    
    // Write data bitmap (block 2)
    if (write_block(fp, 2, data_bitmap) != 0) {
        fprintf(stderr, "Error writing data bitmap\n");
        goto cleanup;
    }
    
    // Write inode table (starting at block 3)
    uint8_t *inode_block = calloc(1, BS);
    memcpy(inode_block, &root_inode, sizeof(inode_t));
    if (write_block(fp, 3, inode_block) != 0) {
        fprintf(stderr, "Error writing inode table\n");
        free(inode_block);
        goto cleanup;
    }
    free(inode_block);
    
    // Write remaining inode table blocks (empty)
    uint8_t *empty_block = calloc(1, BS);
    for (uint64_t i = 1; i < inode_table_blocks; i++) {
        if (write_block(fp, 3 + i, empty_block) != 0) {
            fprintf(stderr, "Error writing inode table block %llu\n", (unsigned long long)i);
            free(empty_block);
            goto cleanup;
        }
    }
    
    // Write root directory data (first data block)
    uint8_t *root_data_block = calloc(1, BS);
    memcpy(root_data_block, root_entries, 2 * sizeof(dirent64_t));
    if (write_block(fp, data_region_start, root_data_block) != 0) {
        fprintf(stderr, "Error writing root directory data\n");
        free(root_data_block);
        free(empty_block);
        goto cleanup;
    }
    free(root_data_block);
    
    // Write remaining data blocks (empty)
    for (uint64_t i = 1; i < data_region_blocks; i++) {
        if (write_block(fp, data_region_start + i, empty_block) != 0) {
            fprintf(stderr, "Error writing data block %llu\n", (unsigned long long)i);
            free(empty_block);
            goto cleanup;
        }
    }
    free(empty_block);
    
    printf("Successfully created filesystem image: %s\n", image_name);
    printf("Size: %llu KiB, Inodes: %llu, Data blocks: %llu\n", 
           (unsigned long long)size_kib, (unsigned long long)inode_count, (unsigned long long)data_region_blocks);
    
cleanup:
    free(inode_bitmap);
    free(data_bitmap);
    fclose(fp);
    return 0;
}