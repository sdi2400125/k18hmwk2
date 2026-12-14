#include "bf.h"
#include "io_counter.h"

/* Δες io_counter.h για το πώς ο linker στέλνει τις κλήσεις εδώ */

static long long io_count = 0;

/* Οι πραγματικές συναρτήσεις της libbf.so */
BF_ErrorCode __real_BF_GetBlock(const int file_desc, const int block_num, BF_Block *block);
BF_ErrorCode __real_BF_AllocateBlock(const int file_desc, BF_Block *block);

BF_ErrorCode __wrap_BF_GetBlock(const int file_desc, const int block_num, BF_Block *block) {
    BF_ErrorCode err = __real_BF_GetBlock(file_desc, block_num, block);
    if (err == BF_OK) io_count++;
    return err;
}

BF_ErrorCode __wrap_BF_AllocateBlock(const int file_desc, BF_Block *block) {
    BF_ErrorCode err = __real_BF_AllocateBlock(file_desc, block);
    if (err == BF_OK) io_count++;
    return err;
}

long long IO_GetCount(void) {
    return io_count;
}
