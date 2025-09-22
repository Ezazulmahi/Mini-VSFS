#define _FILE_OFFSET_BITS 64
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>   
#include <string.h>   
#include <errno.h>   
#include <time.h>    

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
      
    uint64_t inode_crc;   // low 4 bytes store crc32 of bytes [0..119]; high 4 bytes 0

} inode_t;
#pragma pack(pop)
_Static_assert(sizeof(inode_t)==INODE_SIZE, "inode size mismatch");

#pragma pack(push,1)
typedef struct {
    uint8_t type;
    char name[58];
    uint32_t inode_no;
    

    uint8_t  checksum; // XOR of bytes 0..62
} dirent64_t;
#pragma pack(pop)
_Static_assert(sizeof(dirent64_t)==64, "dirent size mismatch");


// ==========================DO NOT CHANGE THIS PORTION=========================
// These functions are there for your help. You should refer to the specifications to see how you can use them.
// ====================================CRC32====================================
void print_usage() {
    printf("Usage: ./mkfs_adder --input <input.img> --output <output.img> --file <file_to_add>\n");
}
int read_block(FILE *fp, uint64_t block_num, void *data) {
    if(fseek(fp, block_num*BS, SEEK_SET) != 0) return -1;
    return fread(data, BS, 1, fp) == 1 ? 0 : -1;
}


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
    for (int i = 0; i < 63; i++) x ^= p[i];   // covers ino(4) + type(1) + name(58)
    de->checksum = x;
}
int write_block(FILE*fp,uint64_t block_num,const void *data){
 if (fseek(fp, block_num * BS, SEEK_SET) != 0) {
        return -1;
    }
 return fwrite(data,BS,1,fp)==1?0:-1;   

}


int bit_free(const uint8_t *bitmap, uint64_t bit_index){
 uint8_t bit_offset=bit_index%8;
 uint64_t byte_index=bit_index/8;
 return (bitmap[byte_index]&(1<<bit_offset))!=0;
 
} 

void set_bit(uint8_t *bitmap, uint64_t bit_index){
 uint8_t bit_offset=bit_index%8;
 uint64_t byte_index=bit_index/8;
 bitmap[byte_index] |= (1 << bit_offset);
}
uint64_t find_free_inode(const uint8_t *in_bit, uint64_t in_count) {
    for (uint64_t ind = 0; ind < in_count; ind++) 
    {   int used=bit_free(in_bit,ind);
        if (!used) {
            return ind + 1; 
        }
    }
    return 0;
}
uint64_t free_data_block(const uint8_t *data_bitmap, uint64_t total_blocks){
   for (uint64_t blk= 0; blk<total_blocks ; blk++) 
    {   int used=bit_free(data_bitmap,blk);
        if (!used) {
            return blk; 
        }
    }
    return UINT64_MAX; 
  
}

int main(int argc, char *argv[]) {
    crc32_init();
    // WRITE YOUR DRIVER CODE HERE
    char *file_name=NULL;
    char *output_name=NULL;
    char *input_name=NULL;
    
    
    
    // PARSE YOUR CLI PARAMETERS
    for(int i=1;i<argc;i++){
      if(strcmp(argv[i], "--input") == 0 && i + 1 < argc){
         input_name = argv[++i];
} 
     else if(strcmp(argv[i], "--output") == 0 && i + 1 < argc){
        output_name = argv[++i];
} 
     else if(strcmp(argv[i], "--file") == 0 && i + 1 < argc){
       file_name = argv[++i];
}

    }
     if (!input_name || !output_name || !file_name) {
        print_usage();
        return 1;
    }
    crc32_init();
    FILE *input_fp = fopen(input_name, "rb");
    if(!input_fp){
    printf("Error: Cannot open input image %s: %s\n",
           input_name, strerror(errno));
    return 1;  
}
    
    uint8_t *sb_block = malloc(BS);
	if (read_block(input_fp, 0, sb_block) != 0) {
	    fprintf(stderr, "Error reading superblock\n");
	    free(sb_block);
	    fclose(input_fp);
	    return 1;
	}
	superblock_t *sb = (superblock_t *)sb_block;
    
    if (sb->magic!=0x4D565346){
      printf("Error: Invalid filesystem magic number\n");
      free(sb_block);
      fclose(input_fp);
      return 1;
    
    }
    
    
    FILE *file_fp=fopen(file_name,"rb");
    if(!file_fp){
    printf("Error: Cannot open file\n");
      free(sb_block);
      fclose(input_fp);
      return 1;
      
    
    }
    
    fseek(file_fp,0,SEEK_END);
    long file_size=ftell(file_fp);
    fseek(file_fp,0,SEEK_SET);
    
    if(file_size<0){
     printf("Error: invalid file size\n");
     free(sb_block);
     fclose(input_fp);
     fclose(file_fp);
     return 1;
       
    }
    
    uint64_t total_blocks_needed;
    total_blocks_needed=(file_size+BS-1)/BS;
    if(total_blocks_needed>DIRECT_MAX){
      printf("Error:FILE too Large\n");
      free(sb_block);
      fclose(input_fp);
      fclose(file_fp);
      return 1;
    
    }
    
    uint8_t *inode_bitmap = malloc(sb->inode_bitmap_blocks * BS);
    uint8_t *data_bitmap = malloc(sb->data_bitmap_blocks * BS);

    if(read_block(input_fp,sb->inode_bitmap_start,inode_bitmap)!=0 || read_block(input_fp, sb->data_bitmap_start, data_bitmap) != 0){
      free(sb_block);
      free(inode_bitmap);
      
      free(data_bitmap);
      fclose(input_fp);
       fclose(file_fp);
      return 1;
    
    }
    
   uint64_t   free_inode_num=find_free_inode(inode_bitmap,sb->inode_count);
   if(free_inode_num==0){
      free(sb_block);
      free(inode_bitmap);
      
      free(data_bitmap);
      fclose(input_fp);
      fclose(file_fp);
      return 1;
   
   }
uint32_t data_blocks[DIRECT_MAX] = {0};
    for (uint64_t i = 0; i < total_blocks_needed; i++) {
        uint64_t free_block = free_data_block(data_bitmap, sb->data_region_blocks);
        if (free_block == UINT64_MAX) {
            printf("Error: No free data blocks available\n");
            free(inode_bitmap);
            free(data_bitmap);
            free(sb_block);
            fclose(file_fp);
            fclose(input_fp);
            return 1;
        }
        data_blocks[i] = sb->data_region_start + free_block;
        set_bit(data_bitmap, free_block);
    }
    
    
        
inode_t new={0};
new.mode = 0100000; // file mode (octal)
new.links = 1;
new.uid = 0;
new.gid = 0;
new.size_bytes = file_size;
new.atime = time(NULL);
new.mtime = new.atime;
new.ctime = new.atime;    
for (int i = 0; i < DIRECT_MAX; i++) {
    new.direct[i] = data_blocks[i];
}
new.reserved_0 = 0;
new.reserved_1 = 0;
new.reserved_2 = 0;
new.proj_id = 10;
new.uid16_gid16 = 0;
new.xattr_ptr = 0;

inode_crc_finalize(&new);

set_bit(inode_bitmap,free_inode_num-1);

uint8_t *root_data=malloc(BS);

if(read_block(input_fp,sb->data_region_start,root_data) != 0){
        free(root_data);
        free(inode_bitmap);
        free(data_bitmap);
        free(sb_block);
        fclose(file_fp);
        fclose(input_fp);
        return 1;
      return 1;
    
    }
    
dirent64_t *dirents=((dirent64_t *)root_data);
int entries = BS / sizeof(dirent64_t);
int free_slot = -1;

for (int i = 0; i < entries; i++) {
    if (dirents[i].inode_no == 0) {
        free_slot = i;
        break;
    }
}  
 
    
if (free_slot==-1){
 printf( "Error: No free directory entry slots available in root directory\n");
    free(root_data);
    free(inode_bitmap);
    free(data_bitmap);
    free(sb_block);
    fclose(file_fp);
    return 1;
}

dirent64_t new_entry={0};
new_entry.inode_no=free_inode_num;
new_entry.type=1;
strncpy(new_entry.name,file_name,57);
new_entry.name[57]='\0';
dirent_checksum_finalize(&new_entry);
dirents[free_slot]=new_entry;

uint64_t root_inode_block=sb->inode_table_start;
uint8_t *root_inode_data=malloc(BS);
if (read_block(input_fp, root_inode_block, root_inode_data) != 0) {
        printf( "Error reading root inode\n");
        free(root_inode_data);
        free(root_data);
        free(inode_bitmap);
        free(data_bitmap);
        free(sb_block);
        fclose(file_fp);
        fclose(input_fp);
        return 1;
    }

inode_t *root_inode;
root_inode=(inode_t *)root_inode_data;
root_inode->links++;
root_inode->size_bytes+=sizeof(dirent64_t);
root_inode->mtime=time(NULL);
inode_crc_finalize(root_inode);

 FILE *output_fp = fopen(output_name, "wb");
    if (!output_fp) {
        printf("Error: Cannot create output file \n");
        free(root_inode_data);
        free(root_data);
        free(inode_bitmap);
        free(data_bitmap);
        free(sb_block);
        fclose(file_fp);
        return 1;
    }
FILE *input_copy = fopen(input_name, "rb");
    if (!input_copy) {
        printf("Error: Cannot create input file \n");
        free(root_inode_data);
        free(root_data);
        free(inode_bitmap);
        free(data_bitmap);
        free(sb_block);
        fclose(file_fp);
        return 1;
    }
uint8_t *copy_buf=malloc(BS);
for(uint64_t i=0;i<sb->total_blocks;i++){
    if (read_block(input_copy, i, copy_buf) == 0) {
        write_block(output_fp, i, copy_buf);
    }

}    
free(copy_buf);
fclose(input_copy);

write_block(output_fp,0,sb_block);

write_block(output_fp,sb->inode_bitmap_start,inode_bitmap);
write_block(output_fp,sb->data_bitmap_start,data_bitmap);

write_block(output_fp,root_inode_block,root_inode_data);


uint64_t new_inode_block=sb->inode_table_start + ((free_inode_num - 1) * INODE_SIZE) / BS;
uint64_t inode_offset = ((free_inode_num - 1) * INODE_SIZE) % BS;

uint8_t *inode_block_data=malloc(BS);

if (read_block(output_fp, new_inode_block, inode_block_data) != 0) {
    memset(inode_block_data, 0, BS);
}

memcpy(inode_block_data + inode_offset, &new, sizeof(inode_t));
write_block(output_fp, new_inode_block, inode_block_data);
free(inode_block_data);

write_block(output_fp,sb->data_region_start, root_data);

uint8_t *file_buffer = malloc(BS);

for(uint64_t i=0;i<total_blocks_needed;i++){

   memset(file_buffer, 0, BS);
   size_t bytes_to_read = BS; // default: read a full block

	if (i == total_blocks_needed - 1 && file_size % BS != 0) {
	    bytes_to_read = file_size % BS; // last block may be partial
	}

   if (fread(file_buffer, 1, bytes_to_read, file_fp) != bytes_to_read && i < total_blocks_needed - 1){
        printf("Error reading the file\n");
        free(file_buffer); 
        free(root_inode_data);
        free(root_data);
        free(inode_bitmap);
        free(data_bitmap);
        free(sb_block);
        fclose(file_fp);
        return 1;
    }
   write_block(output_fp, data_blocks[i], file_buffer);
   }
printf("Successfully added file %s to filesystem\n", file_name);
printf("File size: %ld bytes, Blocks used: %llu, Inode: %llu\n",
       file_size, (unsigned long long)total_blocks_needed, (unsigned long long)free_inode_num);




    
    // THEN ADD THE SPECIFIED FILE TO YOUR FILE SYSTEM
    // UPDATE THE .IMG FILE ON DISK
    free(file_buffer);
    free(root_inode_data);
    free(root_data);
    free(inode_bitmap);
    free(data_bitmap);
    free(sb_block);
    fclose(file_fp);
    fclose(output_fp);
    return 0;
}
