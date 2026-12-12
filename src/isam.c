#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "bf.h"
#include "block_records.h"
#include "hp_file.h"
#include "record.h"
#include "isam.h"
#include "block_isam.h"
#include <math.h>

long long estimate_external_sort_ios(int N, int B) {
    int fanin = B - 1;
    /* Ακέραιος υπολογισμός της οροφής ceil(N / (B - 1)) */
    int initial_runs = (N + fanin - 1) / fanin;

    int merge_passes = 0;
    if (initial_runs > 1) {
        merge_passes = (int)ceil(log((double)initial_runs) / log((double)fanin));
    }

    int total_passes = 1 + merge_passes;
    return 2LL * N * total_passes;
}


ISAM_ErrorCode res = ISAM_OK;
int total_runs = 0;
int total_merges = 0;

typedef struct {
    bool is_open;
    int fileDesc;
    ISAM_INFO *info;
    BF_Block *metadata_block;
    int current_block;
    int current_position;
    char search_id[25];
    bool iterator_active;
    int last_operation;
} OpenFile;

static OpenFile open_files[BF_MAX_OPEN_FILES] = {0};

static int first_slot(int fd) {
    for (int i = 0; i < BF_MAX_OPEN_FILES; i++) {
        if (open_files[i].is_open && open_files[i].fileDesc == fd) {
            return i;
        }
    }
    return -1;
}

static void cleanup(BF_Block **block, int filedesc, int type) {
    BF_ErrorCode err;

    if (type == 3) {
        err = BF_UnpinBlock(*block);
        if (err != BF_OK) BF_PrintError(err);
    }
    if (type >= 2) {
        BF_Block_Destroy(block);
    }
    if (filedesc >= 0) {
        err = BF_CloseFile(filedesc);
        if (err != BF_OK) BF_PrintError(err);
    }
}

static bool attr_name_to_type(const char *attrName, TYPE_OF_INDEX *out_type) {
    if (strcmp(attrName, "id") == 0)        { *out_type = ON_ID; return true; }
    if (strcmp(attrName, "firstname") == 0) { *out_type = ON_FNAME; return true; }
    if (strcmp(attrName, "lastname") == 0)  { *out_type = ON_LNAME; return true; }
    if (strcmp(attrName, "postcode") == 0)  { *out_type = ON_POSTCODE; return true; }
    if (strcmp(attrName, "city") == 0)      { *out_type = ON_CITY; return true; }
    return false;
}

static int cmp_keys(const char *k1, const char *k2, const ISAM_INFO *info) {
    if (info->type == ON_ID || info->type == ON_POSTCODE) {
        int a, b;
        memcpy(&a, k1, sizeof(int));
        memcpy(&b, k2, sizeof(int));
        return (a > b) - (a < b);
    }
    return strncmp(k1, k2, (size_t)info->attrLength);
}

static int cmp_entries(const ISAM_ENTRY *a, const ISAM_ENTRY *b, const ISAM_INFO *info) {
    int c = cmp_keys(a->key, b->key, info);
    if (c != 0) return c;
    return (a->blockID > b->blockID) - (a->blockID < b->blockID);
}

static bool matches_op(int cmp, int op) {
    return (op == 1 && cmp == 0) ||
           (op == 2 && cmp < 0)  ||
           (op == 3 && cmp > 0);
}

ISAM_ErrorCode ISAM_CreateIndex(const char *fileName, const char *attrName, const int attrLen) {
    BF_Block *block;
    BF_Block_Init(&block);
    int filedesc = -1;
    ISAM_INFO info = {0};

    if (!attr_name_to_type(attrName, &info.type)) {
        cleanup(&block, filedesc, 2);
        return (res = ISAM_ERROR);
    }

    snprintf(info.filename, sizeof(info.filename), "%s-%s.isam", fileName, attrName);
    info.attrLength = attrLen;
    info.lastBlockID = 0;
    info.isSorted = false;
    info.magic = ISAM_MAGIC;

    BF_ErrorCode err = BF_CreateFile(info.filename);
    if (err != BF_OK) { BF_PrintError(err); cleanup(&block, filedesc, 2); return (res = ISAM_ERROR); }

    err = BF_OpenFile(info.filename, &filedesc);
    if (err != BF_OK) { BF_PrintError(err); cleanup(&block, filedesc, 2); return (res = ISAM_ERROR); }

    err = BF_AllocateBlock(filedesc, block);
    if (err != BF_OK) { BF_PrintError(err); cleanup(&block, filedesc, 2); return (res = ISAM_ERROR); }

    memcpy(BF_Block_GetData(block), &info, sizeof(ISAM_INFO));
    BF_Block_SetDirty(block);
    cleanup(&block, filedesc, 3);
    return (res = ISAM_OK);
}

ISAM_ErrorCode ISAM_DestroyIndex(const char *IndexFileName) {
    for (int i = 0; i < BF_MAX_OPEN_FILES; i++) {
        if (open_files[i].is_open && open_files[i].info != NULL &&
            strcmp(open_files[i].info->filename, IndexFileName) == 0) {
            return (res = ISAM_ERROR);
        }
    }
    if (remove(IndexFileName) != 0) {
        perror("Error deleting file");
        return (res = ISAM_ERROR);
    }
    return (res = ISAM_OK);
}

ISAM_ErrorCode ISAM_OpenIndexFile(const char *IndexFileName, int *IndexFileDesc) {
    int slot = -1;
    for (int i = 0; i < BF_MAX_OPEN_FILES; i++) {
        if (!open_files[i].is_open) { slot = i; break; }
    }
    if (slot < 0) return (res = ISAM_ERROR);

    BF_ErrorCode err = BF_OpenFile(IndexFileName, IndexFileDesc);
    if (err != BF_OK) { BF_PrintError(err); return (res = ISAM_ERROR); }

    BF_Block *block;
    BF_Block_Init(&block);
    err = BF_GetBlock(*IndexFileDesc, 0, block);
    if (err != BF_OK) {
        BF_PrintError(err);
        cleanup(&block, *IndexFileDesc, 2);
        return (res = ISAM_ERROR);
    }

    ISAM_INFO *info = (ISAM_INFO *)BF_Block_GetData(block);
    if (info->magic != ISAM_MAGIC) {
        cleanup(&block, *IndexFileDesc, 3);
        return (res = ISAM_ERROR);
    }

    open_files[slot] = (OpenFile){
        .is_open = true,
        .fileDesc = *IndexFileDesc,
        .info = info,
        .metadata_block = block,
        .current_block = 1,
        .current_position = 0,
        .iterator_active = false,
        .last_operation = 0
    };
    return (res = ISAM_OK);
}

ISAM_ErrorCode ISAM_CloseIndexFile(int IndexFileDesc) {
    int slot = first_slot(IndexFileDesc);
    if (slot < 0) return (res = ISAM_ERROR);

    BF_Block *block = open_files[slot].metadata_block;
    BF_ErrorCode err = BF_UnpinBlock(block);
    if (err != BF_OK) { BF_PrintError(err); return (res = ISAM_ERROR); }

    BF_Block_Destroy(&block);
    open_files[slot].is_open = false;
    open_files[slot].info = NULL;
    open_files[slot].metadata_block = NULL;

    err = BF_CloseFile(IndexFileDesc);
    if (err != BF_OK) { BF_PrintError(err); return (res = ISAM_ERROR); }
    return (res = ISAM_OK);
}

ISAM_ErrorCode ISAM_InsertEntry(int IndexFileDesc, void *entryValue, void *entryBlockID) {
    int slot = first_slot(IndexFileDesc);
    if (slot < 0) return (res = ISAM_ERROR);

    ISAM_INFO *info = open_files[slot].info;
    if (info->isSorted) return (res = ISAM_ERROR);

    int epb = isam_entries_per_block(info->attrLength);
    BF_Block *block;
    BF_Block_Init(&block);

    ISAM_ENTRY entry = { .key = (char *)entryValue, .blockID = *(int *)entryBlockID };
    bool need_new = (info->lastBlockID == 0 || info->numeric_id == epb);

    BF_ErrorCode err = need_new
        ? BF_AllocateBlock(open_files[slot].fileDesc, block)
        : BF_GetBlock(open_files[slot].fileDesc, info->lastBlockID, block);
    if (err != BF_OK) {
        BF_Block_Destroy(&block);
        return (res = ISAM_ERROR);
    }

    int target_slot = need_new ? 0 : info->numeric_id;
    if (blockSetISAMentryLen(block, target_slot, entry, info->attrLength) != 0) {
        cleanup(&block, -1, need_new ? 2 : 3);
        return (res = ISAM_ERROR);
    }

    if (need_new) {
        info->lastBlockID++;
        info->numeric_id = 1;
    } else {
        info->numeric_id++;
    }

    BF_Block_SetDirty(open_files[slot].metadata_block);
    cleanup(&block, -1, 3);
    return (res = ISAM_OK);
}

/* --- Sorting & External Merge Helpers --- */

static int read_buf_entry(BF_Block **bufs, int k, int attr_len, char *key_out, int *bid_out) {
    int epb = isam_entries_per_block(attr_len);
    ISAM_ENTRY e = { .key = key_out, .blockID = 0 };
    int rc = blockGetISAMentryLen(bufs[k / epb], k % epb, &e, attr_len);
    if (rc == 0) *bid_out = e.blockID;
    return rc;
}

static int write_buf_entry(BF_Block **bufs, int k, int attr_len, char *key_in, int bid_in) {
    int epb = isam_entries_per_block(attr_len);
    ISAM_ENTRY e = { .key = key_in, .blockID = bid_in };
    return blockSetISAMentryLen(bufs[k / epb], k % epb, e, attr_len);
}

static void sort_in_place(BF_Block **bufs, int n, const ISAM_INFO *info) {
    int attr_len = info->attrLength;
    char tmp_key[25] = {0}, cur_key[25] = {0};
    int tmp_bid = 0, cur_bid = 0;

    for (int k = 1; k < n; k++) {
        read_buf_entry(bufs, k, attr_len, tmp_key, &tmp_bid);
        ISAM_ENTRY tmp = { .key = tmp_key, .blockID = tmp_bid };

        int j = k - 1;
        while (j >= 0) {
            read_buf_entry(bufs, j, attr_len, cur_key, &cur_bid);
            ISAM_ENTRY cur = { .key = cur_key, .blockID = cur_bid };
            if (cmp_entries(&cur, &tmp, info) <= 0) break;

            write_buf_entry(bufs, j + 1, attr_len, cur_key, cur_bid);
            j--;
        }
        write_buf_entry(bufs, j + 1, attr_len, tmp_key, tmp_bid);
    }
}

static ISAM_ErrorCode sort_runs(int fd, int L, const ISAM_INFO *info) {
    int epb = isam_entries_per_block(info->attrLength);
    BF_Block *bufs[ISAM_BUFFERS_FOR_SORTING];
    for (int j = 0; j < ISAM_BUFFERS_FOR_SORTING; j++) BF_Block_Init(&bufs[j]);

    for (int start = 1; start <= L; start += ISAM_BUFFERS_FOR_SORTING) {
        int m = L - start + 1;
        if (m > ISAM_BUFFERS_FOR_SORTING) m = ISAM_BUFFERS_FOR_SORTING;

        for (int j = 0; j < m; j++) {
            BF_ErrorCode err = BF_GetBlock(fd, start + j, bufs[j]);
            if (err != BF_OK) {
                BF_PrintError(err);
                for (int k = 0; k < j; k++) BF_UnpinBlock(bufs[k]);
                for (int k = 0; k < ISAM_BUFFERS_FOR_SORTING; k++) BF_Block_Destroy(&bufs[k]);
                return (res = ISAM_ERROR);
            }
        }

        int n = (start + m - 1 == L) ? (m - 1) * epb + info->numeric_id : m * epb;
        sort_in_place(bufs, n, info);

        for (int j = 0; j < m; j++) {
            BF_Block_SetDirty(bufs[j]);
            BF_UnpinBlock(bufs[j]);
        }
        total_runs++;
    }

    for (int j = 0; j < ISAM_BUFFERS_FOR_SORTING; j++) BF_Block_Destroy(&bufs[j]);
    return (res = ISAM_OK);
}

#define MERGE_FANIN (ISAM_BUFFERS_FOR_SORTING - 1)
#if ISAM_BUFFERS_FOR_SORTING < 3
#error "Το ISAM_BUFFERS_FOR_SORTING πρέπει να είναι τουλάχιστον 3"
#endif

static void merge_cleanup(BF_Block *in[], bool in_pinned[], BF_Block **out, bool out_pinned) {
    for (int j = 0; j < MERGE_FANIN; j++) {
        if (in_pinned[j]) BF_UnpinBlock(in[j]);
        BF_Block_Destroy(&in[j]);
    }
    if (out_pinned) BF_UnpinBlock(*out);
    BF_Block_Destroy(out);
}

static ISAM_ErrorCode merge_pass(int srcFd, int srcBase, int dstFd, int dstBase,
                                 int runLen, int L, int N, const ISAM_INFO *info) {
    BF_Block *in[MERGE_FANIN], *out;
    bool in_pinned[MERGE_FANIN] = {false}, out_pinned = false;
    int lo[MERGE_FANIN], hi[MERGE_FANIN], cur[MERGE_FANIN];

    int attr_len = info->attrLength;
    int epb = isam_entries_per_block(attr_len);
    size_t esz = isam_entry_size(attr_len);

    for (int j = 0; j < MERGE_FANIN; j++) BF_Block_Init(&in[j]);
    BF_Block_Init(&out);

    for (int gstart = 0; gstart < L; gstart += MERGE_FANIN * runLen) {
        int k = 0;
        while (k < MERGE_FANIN) {
            int b0 = gstart + k * runLen;
            if (b0 >= L) break;
            int b1 = b0 + runLen;
            if (b1 > L) b1 = L;

            lo[k] = b0 * epb;
            hi[k] = b1 * epb;
            if (hi[k] > N) hi[k] = N;
            cur[k] = lo[k];

            BF_ErrorCode err = BF_GetBlock(srcFd, srcBase + b0, in[k]);
            if (err != BF_OK) {
                BF_PrintError(err);
                merge_cleanup(in, in_pinned, &out, out_pinned);
                return (res = ISAM_ERROR);
            }
            in_pinned[k++] = true;
        }

        int outIdx = lo[0];
        int remaining = hi[k - 1] - lo[0];

        BF_ErrorCode err = BF_GetBlock(dstFd, dstBase + outIdx / epb, out);
        if (err != BF_OK) {
            BF_PrintError(err);
            merge_cleanup(in, in_pinned, &out, out_pinned);
            return (res = ISAM_ERROR);
        }
        out_pinned = true;

        while (remaining > 0) {
            int best = -1;
            char *best_ptr = NULL;
            ISAM_ENTRY best_entry = {0};

            for (int j = 0; j < k; j++) {
                if (cur[j] >= hi[j]) continue;
                char *p = BF_Block_GetData(in[j]) + (size_t)(cur[j] % epb) * esz;
                ISAM_ENTRY e = { .key = p };
                memcpy(&e.blockID, p + attr_len, sizeof(int));
                if (best < 0 || cmp_entries(&e, &best_entry, info) < 0) {
                    best = j;
                    best_ptr = p;
                    best_entry = e;
                }
            }

            memcpy(BF_Block_GetData(out) + (size_t)(outIdx % epb) * esz, best_ptr, esz);
            outIdx++;
            remaining--;
            cur[best]++;

            if (outIdx % epb == 0 && remaining > 0) {
                BF_Block_SetDirty(out);
                BF_UnpinBlock(out);
                out_pinned = false;
                err = BF_GetBlock(dstFd, dstBase + outIdx / epb, out);
                if (err != BF_OK) {
                    BF_PrintError(err);
                    merge_cleanup(in, in_pinned, &out, out_pinned);
                    return (res = ISAM_ERROR);
                }
                out_pinned = true;
            }

            if (cur[best] >= hi[best]) {
                BF_UnpinBlock(in[best]);
                in_pinned[best] = false;
            } else if (cur[best] % epb == 0) {
                BF_UnpinBlock(in[best]);
                in_pinned[best] = false;
                err = BF_GetBlock(srcFd, srcBase + cur[best] / epb, in[best]);
                if (err != BF_OK) {
                    BF_PrintError(err);
                    merge_cleanup(in, in_pinned, &out, out_pinned);
                    return (res = ISAM_ERROR);
                }
                in_pinned[best] = true;
            }
        }

        BF_Block_SetDirty(out);
        BF_UnpinBlock(out);
        out_pinned = false;
        total_runs++;
        total_merges++;
    }

    merge_cleanup(in, in_pinned, &out, out_pinned);
    return (res = ISAM_OK);
}

static void tmp_cleanup(int tmpFd, const char *tmpName) {
    BF_ErrorCode err = BF_CloseFile(tmpFd);
    if (err != BF_OK) BF_PrintError(err);
    remove(tmpName);
}

static ISAM_ErrorCode copy_back(int tmpFd, int fd, int L) {
    BF_Block *src, *dst;
    BF_Block_Init(&src);
    BF_Block_Init(&dst);

    for (int j = 0; j < L; j++) {
        if (BF_GetBlock(tmpFd, j, src) != BF_OK || BF_GetBlock(fd, j + 1, dst) != BF_OK) {
            BF_Block_Destroy(&src);
            BF_Block_Destroy(&dst);
            return (res = ISAM_ERROR);
        }
        memcpy(BF_Block_GetData(dst), BF_Block_GetData(src), BF_BLOCK_SIZE);
        BF_Block_SetDirty(dst);
        BF_UnpinBlock(src);
        BF_UnpinBlock(dst);
    }

    BF_Block_Destroy(&src);
    BF_Block_Destroy(&dst);
    return (res = ISAM_OK);
}

static ISAM_ErrorCode external_merge(int fd, int L, int N, const ISAM_INFO *info) {
    char tmpName[sizeof(info->filename) + 8];
    snprintf(tmpName, sizeof(tmpName), "%s.tmp", info->filename);
    remove(tmpName);

    if (BF_CreateFile(tmpName) != BF_OK) return (res = ISAM_ERROR);
    int tmpFd;
    if (BF_OpenFile(tmpName, &tmpFd) != BF_OK) { remove(tmpName); return (res = ISAM_ERROR); }

    BF_Block *block;
    BF_Block_Init(&block);
    for (int j = 0; j < L; j++) {
        if (BF_AllocateBlock(tmpFd, block) != BF_OK) {
            BF_Block_Destroy(&block);
            tmp_cleanup(tmpFd, tmpName);
            return (res = ISAM_ERROR);
        }
        BF_UnpinBlock(block);
    }
    BF_Block_Destroy(&block);

    int srcFd = fd, srcBase = 1, dstFd = tmpFd, dstBase = 0;
    int runLen = ISAM_BUFFERS_FOR_SORTING;

    while (runLen < L) {
        if (merge_pass(srcFd, srcBase, dstFd, dstBase, runLen, L, N, info) != ISAM_OK) {
            tmp_cleanup(tmpFd, tmpName);
            return (res = ISAM_ERROR);
        }
        int t = srcFd; srcFd = dstFd; dstFd = t;
        t = srcBase; srcBase = dstBase; dstBase = t;
        runLen = (runLen > L / MERGE_FANIN) ? L : runLen * MERGE_FANIN;
    }

    if (srcFd != fd && copy_back(tmpFd, fd, L) != ISAM_OK) {
        tmp_cleanup(tmpFd, tmpName);
        return (res = ISAM_ERROR);
    }

    tmp_cleanup(tmpFd, tmpName);
    return (res = ISAM_OK);
}

static ISAM_ErrorCode build_directory(int fd, int L, ISAM_INFO *info) {
    int count;
    if (BF_GetBlockCounter(fd, &count) != BF_OK || count != L + 1)
        return (res = ISAM_ERROR);

    int attr_len = info->attrLength;
    int epb = isam_entries_per_block(attr_len);
    BF_Block *leaf, *dir;
    BF_Block_Init(&leaf);
    BF_Block_Init(&dir);
    bool dir_pinned = false;
    ISAM_ErrorCode status = ISAM_OK;

    for (int j = 1; j <= L; j++) {
        char first_key[25] = {0};
        ISAM_ENTRY first = { .key = first_key, .blockID = 0 };

        if (BF_GetBlock(fd, j, leaf) != BF_OK) { status = ISAM_ERROR; break; }
        int rc = blockGetISAMentryLen(leaf, 0, &first, attr_len);
        BF_UnpinBlock(leaf);
        if (rc != 0) { status = ISAM_ERROR; break; }

        int slot_in_dir = (j - 1) % epb;
        if (slot_in_dir == 0) {
            if (dir_pinned) { BF_UnpinBlock(dir); dir_pinned = false; }
            if (BF_AllocateBlock(fd, dir) != BF_OK) { status = ISAM_ERROR; break; }
            dir_pinned = true;
        }

        ISAM_ENTRY d = { .key = first_key, .blockID = j };
        if (blockSetISAMentryLen(dir, slot_in_dir, d, attr_len) != 0) {
            status = ISAM_ERROR;
            break;
        }
    }

    if (dir_pinned) BF_UnpinBlock(dir);
    BF_Block_Destroy(&leaf);
    BF_Block_Destroy(&dir);

    if (status == ISAM_OK) {
        info->firstIndexBlock = L + 1;
        info->numIndexBlocks  = (L + epb - 1) / epb;
    }
    return (res = status);
}

ISAM_ErrorCode ISAM_SortAscending(int IndexFileDesc) {
    int slot = first_slot(IndexFileDesc);
    if (slot < 0) return (res = ISAM_ERROR);

    for (int k = 0; k < BF_MAX_OPEN_FILES; k++) {
        if (open_files[k].is_open) open_files[k].iterator_active = false;
    }

    ISAM_INFO *info = open_files[slot].info;
    if (info->isSorted) return (res = ISAM_OK);

    int L = info->lastBlockID;
    if (L == 0) {
        info->isSorted = true;
        BF_Block_SetDirty(open_files[slot].metadata_block);
        return (res = ISAM_OK);
    }

    int epb = isam_entries_per_block(info->attrLength);
    int N = (L - 1) * epb + info->numeric_id;

    if (sort_runs(IndexFileDesc, L, info) != ISAM_OK) return (res = ISAM_ERROR);
    if (L > ISAM_BUFFERS_FOR_SORTING && external_merge(IndexFileDesc, L, N, info) != ISAM_OK)
        return (res = ISAM_ERROR);
    if (build_directory(IndexFileDesc, L, info) != ISAM_OK) return (res = ISAM_ERROR);

    info->isSorted = true;
    BF_Block_SetDirty(open_files[slot].metadata_block);
    long long estimated_IOs = estimate_external_sort_ios(open_files[slot].info->lastBlockID, ISAM_BUFFERS_FOR_SORTING);
    printf("Total runs: %d, Total merges: %d, Estimated_IOs: %lld\n", total_runs, total_merges, estimated_IOs);
    return (res = ISAM_OK);
}

/* --- Search & Scan --- */

static int find_start_block_via_dir(const OpenFile *f) {
    const ISAM_INFO *info = f->info;
    int last_data_block = info->lastBlockID;
    int epb = isam_entries_per_block(info->attrLength);
    int start_block = 1;

    if (f->last_operation == 2) return start_block;

    BF_Block *block;
    BF_Block_Init(&block);

    int seen = 0;
    int end_idx = info->firstIndexBlock + info->numIndexBlocks;
    for (int idx = info->firstIndexBlock; idx < end_idx && seen < last_data_block; idx++) {
        if (BF_GetBlock(f->fileDesc, idx, block) != BF_OK) break;

        bool stop = false;
        for (int pos = 0; pos < epb && seen < last_data_block; pos++) {
            char dir_key[25] = {0};
            ISAM_ENTRY dir_entry = { .key = dir_key, .blockID = 0 };
            if (blockGetISAMentryLen(block, pos, &dir_entry, info->attrLength) != 0) break;
            seen++;

            int cmp = cmp_keys(dir_entry.key, f->search_id, info);
            bool before = (f->last_operation == 1) ? (cmp < 0) : (cmp <= 0);
            if (before) start_block = dir_entry.blockID;
            else { stop = true; break; }
        }
        BF_UnpinBlock(block);
        if (stop) break;
    }

    BF_Block_Destroy(&block);
    return start_block;
}

static ISAM_ErrorCode first_sorted_entry(int slot, int *retBlockID) {
    OpenFile *f = &open_files[slot];
    ISAM_INFO *info = f->info;
    int last_data_block = info->lastBlockID;
    if (last_data_block <= 0 || retBlockID == NULL) return (res = ISAM_EOVAL);

    int epb = isam_entries_per_block(info->attrLength);
    int start_block = find_start_block_via_dir(f);

    BF_Block *block;
    BF_Block_Init(&block);

    for (int b = start_block; b <= last_data_block; b++) {
        if (BF_GetBlock(f->fileDesc, b, block) != BF_OK) {
            BF_Block_Destroy(&block);
            return (res = ISAM_ERROR);
        }

        int num_entries = (b == last_data_block) ? info->numeric_id : epb;
        for (int pos = 0; pos < num_entries; pos++) {
            char key[25] = {0};
            ISAM_ENTRY entry = { .key = key, .blockID = 0 };
            if (blockGetISAMentryLen(block, pos, &entry, info->attrLength) != 0) {
                BF_UnpinBlock(block);
                BF_Block_Destroy(&block);
                return (res = ISAM_ERROR);
            }

            int cmp = cmp_keys(entry.key, f->search_id, info);
            if (matches_op(cmp, f->last_operation)) {
                *retBlockID = entry.blockID;
                if (pos + 1 < num_entries) { f->current_block = b; f->current_position = pos + 1; }
                else { f->current_block = b + 1; f->current_position = 0; }
                BF_UnpinBlock(block);
                BF_Block_Destroy(&block);
                return (res = ISAM_OK);
            }
            if (f->last_operation == 1 && cmp > 0) {
                BF_UnpinBlock(block);
                BF_Block_Destroy(&block);
                return (res = ISAM_EOVAL);
            }
        }
        BF_UnpinBlock(block);
    }

    BF_Block_Destroy(&block);
    return (res = ISAM_EOVAL);
}

static ISAM_ErrorCode next_matching_entry(int slot, int *retBlockID, bool stop_on_mismatch) {
    OpenFile *f = &open_files[slot];
    const ISAM_INFO *info = f->info;
    int epb = isam_entries_per_block(info->attrLength);

    BF_Block *block;
    BF_Block_Init(&block);

    while (f->current_block >= 1 && f->current_block <= info->lastBlockID) {
        int entries = (f->current_block == info->lastBlockID) ? info->numeric_id : epb;
        if (f->current_position >= entries) {
            f->current_block++;
            f->current_position = 0;
            continue;
        }

        if (BF_GetBlock(f->fileDesc, f->current_block, block) != BF_OK) {
            BF_Block_Destroy(&block);
            return (res = ISAM_ERROR);
        }

        char key[25] = {0};
        ISAM_ENTRY entry = { .key = key, .blockID = 0 };
        int rc = blockGetISAMentryLen(block, f->current_position, &entry, info->attrLength);
        f->current_position++;
        BF_UnpinBlock(block);

        if (rc != 0) {
            BF_Block_Destroy(&block);
            return (res = ISAM_ERROR);
        }

        int cmp = cmp_keys(entry.key, f->search_id, info);
        if (matches_op(cmp, f->last_operation)) {
            *retBlockID = entry.blockID;
            BF_Block_Destroy(&block);
            return (res = ISAM_OK);
        }

        if (stop_on_mismatch) {
            BF_Block_Destroy(&block);
            f->iterator_active = false;
            return (res = ISAM_EOVAL);
        }
    }

    BF_Block_Destroy(&block);
    f->iterator_active = false;
    return (res = ISAM_EOVAL);
}

ISAM_ErrorCode ISAM_GetNextEntry(int IndexFileDesc, void *value, int operation, int *retBlockID) {
    int slot = first_slot(IndexFileDesc);
    if (slot < 0) return (res = ISAM_ERROR);

    OpenFile *f = &open_files[slot];
    if (value == NULL || retBlockID == NULL || operation < 1 || operation > 3 ||
        f->info->attrLength <= 0 || f->info->attrLength > 25) {
        return (res = ISAM_ERROR);
    }

    char search_key[25] = {0};
    memcpy(search_key, value, (size_t)f->info->attrLength);

    bool filter_changed = !f->iterator_active ||
                          memcmp(search_key, f->search_id, (size_t)f->info->attrLength) != 0 ||
                          operation != f->last_operation;

    ISAM_ErrorCode r;
    if (filter_changed) {
        f->current_block = 1;
        f->current_position = 0;
        f->iterator_active = true;
        memcpy(f->search_id, search_key, sizeof(search_key));
        f->last_operation = operation;

        if (f->info->isSorted) {
            r = first_sorted_entry(slot, retBlockID);
            if (r != ISAM_OK) f->iterator_active = false;
            return (res = r);
        }
    }

    r = next_matching_entry(slot, retBlockID, f->info->isSorted);
    if (r != ISAM_OK) f->iterator_active = false;
    return (res = r);
}

void ISAM_PrintError(char *ErrorString) {
    const char *msg;
    switch (res) {
        case ISAM_OK:    msg = "ISAM operation completed successfully"; break;
        case ISAM_ERROR: msg = "ISAM general error"; break;
        case ISAM_EOVAL: msg = "No more matching entries found (end of values)"; break;
        case ISAM_EOF:   msg = "End of ISAM file reached"; break;
        default:         msg = "Unknown ISAM error"; break;
    }

    if (ErrorString != NULL && ErrorString[0] != '\0')
        fprintf(stderr, "%s: %s\n", ErrorString, msg);
    else
        fprintf(stderr, "%s\n", msg);
}

void ISAM_Close(void) {
}