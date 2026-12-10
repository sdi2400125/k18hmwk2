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

ISAM_ErrorCode res = ISAM_OK;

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
static OpenFile open_files[BF_MAX_OPEN_FILES] = {0};  /* πίνακας με τα metadata των ανοιχτών αρχείων σωρού */

static void cleanup(BF_Block **block, int filedesc, int type) {
    BF_ErrorCode err;

    if (type == 3) {
        err = BF_UnpinBlock(*block);
        if (err != BF_OK) {
            BF_PrintError(err);
        }
    }

    if (type >= 2) {
        BF_Block_Destroy(block);
    }

    if (filedesc >= 0) {
        err = BF_CloseFile(filedesc);
        if (err != BF_OK) {
            BF_PrintError(err);
        }
    }
}

ISAM_ErrorCode ISAM_CreateIndex(const char *fileName, const char *attrName, const int attrLen) {
    BF_Block *block;
    BF_Block_Init(&block);

    int filedesc = -1;
    BF_ErrorCode err;

    ISAM_INFO info = {0};

    if (strcmp(attrName, "id") == 0) {
        info.type = ON_ID;
    } else if (strcmp(attrName, "firstname") == 0) {
        info.type = ON_FNAME;
    } else if (strcmp(attrName, "lastname") == 0) {
        info.type = ON_LNAME;
    } else if (strcmp(attrName, "postcode") == 0) {
        info.type = ON_POSTCODE;
    } else if (strcmp(attrName, "city") == 0) {
        info.type = ON_CITY;
    } else {
        cleanup(&block, filedesc, 2);
        res = ISAM_ERROR;
        return res;
    }

    strcpy(info.filename, fileName);
    strcat(info.filename, "-");
    strcat(info.filename, attrName);
    strcat(info.filename, ".isam");

    info.attrLength = attrLen;
    info.lastBlockID = 0;
    info.isSorted = false;
    info.magic = ISAM_MAGIC; // Ορίζουμε το magic number για να αναγνωρίζουμε το αρχείο ως ISAM

    err = BF_CreateFile(info.filename);
    if (err != BF_OK) {
        BF_PrintError(err);
        cleanup(&block, filedesc, 2);
        res = ISAM_ERROR;
        return res;
    }

    err = BF_OpenFile(info.filename, &filedesc);
    if (err != BF_OK) {
        BF_PrintError(err);
        cleanup(&block, filedesc, 2);
        res = ISAM_ERROR;
        return res;
    }

    err = BF_AllocateBlock(filedesc, block);
    if (err != BF_OK) {
        BF_PrintError(err);
        cleanup(&block, filedesc, 2);
        res = ISAM_ERROR;
        return res;
    }

    void *data = BF_Block_GetData(block);
    memcpy(data, &info, sizeof(ISAM_INFO));

    BF_Block_SetDirty(block);

    cleanup(&block, filedesc, 3);

    res = ISAM_OK;
    return res;
}

ISAM_ErrorCode ISAM_DestroyIndex(const char *IndexFileName) {
    int i;
    for (i = 0; i < BF_MAX_OPEN_FILES; i++) {
        if (open_files[i].is_open && open_files[i].info != NULL && strcmp(open_files[i].info->filename, IndexFileName) == 0) {
            res = ISAM_ERROR;
            return res;
        }
    }
    // Το αρχείο δεν είναι ανοιχτό, μπορούμε να το διαγράψουμε
    if (remove(IndexFileName) != 0) {
        perror("Error deleting file");
        res = ISAM_ERROR;
        return res;
    }
    res = ISAM_OK;
    return res;
}

ISAM_ErrorCode ISAM_OpenIndexFile(const char *IndexFileName, int *IndexFileDesc) {
    int i;
    // Βρίσκουμε ελεύθερη θέση στον πίνακα open_files
    for (i = 0; i < BF_MAX_OPEN_FILES; i++) {
        if (!open_files[i].is_open) {
            break;
        }
    }

    // Αν δεν βρέθηκε ελεύθερη θέση, επιστρέφουμε σφάλμα
    if (i == BF_MAX_OPEN_FILES) {
        res = ISAM_ERROR;
        return res;
    }

    // Ανοίγουμε το αρχείο ISAM
    BF_ErrorCode err = BF_OpenFile(IndexFileName, IndexFileDesc);
    if (err != BF_OK) {
        BF_PrintError(err);
        res = ISAM_ERROR;
        return res;
    }

    BF_Block *block;
    BF_Block_Init(&block);
    err = BF_GetBlock(*IndexFileDesc, 0, block);

    // Αν δεν μπορούμε να πάρουμε το πρώτο μπλοκ, επιστρέφουμε σφάλμα
    if (err != BF_OK) {
        BF_PrintError(err);
        BF_Block_Destroy(&block);
        BF_CloseFile(*IndexFileDesc);
        res = ISAM_ERROR;
        return res;
    }

    ISAM_INFO *info = (ISAM_INFO *)BF_Block_GetData(block);

    // Ελέγχουμε αν το αρχείο είναι έγκυρο ISAM αρχείο μέσω το magic number
    if (info->magic != ISAM_MAGIC) {
        err = BF_UnpinBlock(block);
        if (err != BF_OK) {
            BF_PrintError(err);
        }
        BF_Block_Destroy(&block);
        BF_CloseFile(*IndexFileDesc);
        res = ISAM_ERROR;
        return res;
    }

    open_files[i].is_open = true;
    open_files[i].fileDesc = *IndexFileDesc;
    open_files[i].info = info;
    open_files[i].metadata_block = block;
    open_files[i].iterator_active = false;
    open_files[i].current_block = 1;
    open_files[i].current_position = 0;
    open_files[i].last_operation = 0;

    res = ISAM_OK;
    return res;
}

ISAM_ErrorCode ISAM_CloseIndexFile(int IndexFileDesc) {
    int i;
    for (i = 0; i < BF_MAX_OPEN_FILES; i++) {
        if (open_files[i].is_open &&
            open_files[i].fileDesc == IndexFileDesc) {
            break;
        }
    }

    // Αν δεν βρέθηκε το αρχείο, επιστρέφουμε σφάλμα
    if (i == BF_MAX_OPEN_FILES) {
        res = ISAM_ERROR;
        return res;
    }

    // Απελευθερώνουμε το block 0
    BF_Block *block = open_files[i].metadata_block;
    BF_ErrorCode err = BF_UnpinBlock(open_files[i].metadata_block);

    if (err != BF_OK) {
        BF_PrintError(err);
        res = ISAM_ERROR;
        return res;
    }

    BF_Block_Destroy(&block);

    // Καθαρίζουμε τη θέση στο open_files
    open_files[i].is_open = false;
    open_files[i].info = NULL;
    open_files[i].metadata_block = NULL;
    err = BF_CloseFile(IndexFileDesc);

    // Αν δεν κλείνει το αρχείο, επιστρέφουμε σφάλμα
    if (err != BF_OK) {
        BF_PrintError(err);
        res = ISAM_ERROR;
        return res;
    }

    res = ISAM_OK;
    return res;
}

ISAM_ErrorCode ISAM_InsertEntry(int IndexFileDesc, void *entryValue, void *entryBlockID) {
    int i;
    for (i = 0; i < BF_MAX_OPEN_FILES; i++) {
        if (open_files[i].is_open && open_files[i].fileDesc == IndexFileDesc) {
            break;
        }
    }
    if (i == BF_MAX_OPEN_FILES) {
        res = ISAM_ERROR;
        return res;
    }
    if (open_files[i].info->isSorted) {
        res = ISAM_ERROR;
        return res;
    }

    int attr_len = open_files[i].info->attrLength;
    int epb = isam_entries_per_block(attr_len);
    blockISAMSetAttrLen(attr_len);

    BF_Block *block;
    ISAM_ENTRY entry;
    entry.key = (char *)entryValue;
    entry.blockID = *(int *)entryBlockID;
    if (open_files[i].info->lastBlockID == 0 || open_files[i].info->numeric_id == epb) {
        BF_Block_Init(&block);
        BF_ErrorCode err = BF_AllocateBlock(open_files[i].fileDesc, block);
        if (err != BF_OK) {
            BF_Block_Destroy(&block);
            res = ISAM_ERROR;
            return res;
        }
        int ret = blockSetISAMentry(block, 0, entry);
        if (ret != 0) {
            BF_Block_Destroy(&block);
            res = ISAM_ERROR;
            return res;
        }
        open_files[i].info->lastBlockID++;
        open_files[i].info->numeric_id = 1;
    } else {
        BF_Block_Init(&block);
        BF_ErrorCode err = BF_GetBlock(open_files[i].fileDesc, open_files[i].info->lastBlockID, block);
        if (err != BF_OK) {
            BF_Block_Destroy(&block);
            res = ISAM_ERROR;
            return res;
        }
        int ret = blockSetISAMentry(block, open_files[i].info->numeric_id, entry);
        if (ret != 0) {
            BF_UnpinBlock(block);
            BF_Block_Destroy(&block);
            res = ISAM_ERROR;
            return res;
        }
        open_files[i].info->numeric_id++;
    }
    BF_Block_SetDirty(open_files[i].metadata_block);
    BF_UnpinBlock(block);
    BF_Block_Destroy(&block);
    res = ISAM_OK;
    return res;
}

// HELPER FUNCTIONS

// HELPER 1: Συνάρτηση για σύγκριση δύο εγγραφών ISAM_ENTRY με βάση το κλειδί και το blockID
static int cmp_entries(const ISAM_ENTRY *a, const ISAM_ENTRY *b, const ISAM_INFO *info) {
    int c;
    if (info->type == ON_ID || info->type == ON_POSTCODE) {
        int key_a, key_b;
        memcpy(&key_a, a->key, sizeof(int));
        memcpy(&key_b, b->key, sizeof(int));
        c = (key_a > key_b) - (key_a < key_b);
    } else {
        // Για τα υπόλοιπα attributes, συγκρίνουμε τα κλειδιά ως strings
        c = strncmp(a->key, b->key, info->attrLength);
    }
    if (c != 0) return c;

    // Αν τα κλειδιά είναι ίσα, συγκρίνουμε τα blockID για να αποφύγουμε διπλές εγγραφές
    return (a->blockID > b->blockID) - (a->blockID < b->blockID);
}

// HELPER 2: Συνάρτηση για εύρεση της πρώτης ελεύθερης θέσης στον πίνακα open_files
static int first_slot(int fd) {
    for (int i = 0; i < BF_MAX_OPEN_FILES; i++)
        if (open_files[i].is_open && open_files[i].fileDesc == fd)
            return i;
    return -1;
}

// HELPER 3: Βοηθητικές συναρτήσεις ανάγνωσης/εγγραφής εγγραφής k σε σύνολο μπλοκ με μεταβλητό attrLength
static void read_entry_at(BF_Block **bufs, int k, int attr_len, char *key_out, int *block_id_out) {
    int epb = isam_entries_per_block(attr_len);
    size_t esz = isam_entry_size(attr_len);
    const char *p = (const char *)BF_Block_GetData(bufs[k / epb]) + (size_t)(k % epb) * esz;
    memcpy(key_out, p, (size_t)attr_len);
    memcpy(block_id_out, p + (size_t)attr_len, sizeof(int));
}

static void write_entry_at(BF_Block **bufs, int k, int attr_len, const char *key_in, int block_id_in) {
    int epb = isam_entries_per_block(attr_len);
    size_t esz = isam_entry_size(attr_len);
    char *p = (char *)BF_Block_GetData(bufs[k / epb]) + (size_t)(k % epb) * esz;
    memcpy(p, key_in, (size_t)attr_len);
    memcpy(p + (size_t)attr_len, &block_id_in, sizeof(int));
}

// HELPER 4: Συνάρτηση για ταξινόμηση των εγγραφών σε ένα σύνολο μπλοκ (run) με βάση το κλειδί και το blockID
static void sort_in_place(BF_Block **bufs, int n, const ISAM_INFO *info) {
    int attr_len = info->attrLength;
    char tmp_key[25] = {0}, cur_key[25] = {0};
    int tmp_bid = 0, cur_bid = 0;

    for (int k = 1; k < n; k++) {
        read_entry_at(bufs, k, attr_len, tmp_key, &tmp_bid);
        ISAM_ENTRY tmp = { .key = tmp_key, .blockID = tmp_bid };

        int j = k - 1;
        while (j >= 0) {
            read_entry_at(bufs, j, attr_len, cur_key, &cur_bid);
            ISAM_ENTRY cur = { .key = cur_key, .blockID = cur_bid };
            if (cmp_entries(&cur, &tmp, info) <= 0) break;

            write_entry_at(bufs, j + 1, attr_len, cur_key, cur_bid);
            j--;
        }
        write_entry_at(bufs, j + 1, attr_len, tmp_key, tmp_bid);
    }
}

// HELPER 5: Συνάρτηση για κατασκευή του directory του αρχείου ISAM μετά την ταξινόμηση των εγγραφών
static ISAM_ErrorCode build_directory(int fd, int L, ISAM_INFO *info) {
    int count;
    BF_ErrorCode err = BF_GetBlockCounter(fd, &count);
    if (err != BF_OK) {
        BF_PrintError(err);
        res = ISAM_ERROR;
        return res;
    }
    if (count != L + 1) {
        res = ISAM_ERROR;
        return res;
    }

    int attr_len = info->attrLength;
    int epb = isam_entries_per_block(attr_len);
    blockISAMSetAttrLen(attr_len);

    BF_Block *leaf, *dir;
    BF_Block_Init(&leaf);
    BF_Block_Init(&dir);
    int idx = 0;
    bool dir_pinned = false;
    res = ISAM_OK;

    for (int j = 1; j <= L; j++) {
        char first_key[25] = {0};
        ISAM_ENTRY first = { .key = first_key, .blockID = 0 };

        err = BF_GetBlock(fd, j, leaf);
        if (err != BF_OK) {
            BF_PrintError(err);
            res = ISAM_ERROR;
            break;
        }
        int ret = blockGetISAMentry(leaf, 0, &first);
        err = BF_UnpinBlock(leaf);
        if (err != BF_OK) {
            BF_PrintError(err);
            res = ISAM_ERROR;
            break;
        }
        if (ret != 0) {
            res = ISAM_ERROR;
            break;
        }

        if (idx % epb == 0) {
            if (dir_pinned) {
                err = BF_UnpinBlock(dir);
                dir_pinned = false;
                if (err != BF_OK) {
                    BF_PrintError(err);
                    res = ISAM_ERROR;
                    break;
                }
            }
            err = BF_AllocateBlock(fd, dir);
            if (err != BF_OK) {
                BF_PrintError(err);
                res = ISAM_ERROR;
                break;
            }
            dir_pinned = true;
        }

        char d_key[25] = {0};
        ISAM_ENTRY d = { .key = d_key, .blockID = j };
        memcpy(d.key, first.key, (size_t)attr_len);
        if (blockSetISAMentry(dir, idx % epb, d) != 0) {
            res = ISAM_ERROR;
            break;
        }
        idx++;
    }

    if (dir_pinned) {
        err = BF_UnpinBlock(dir);
        if (err != BF_OK) {
            BF_PrintError(err);
            res = ISAM_ERROR;
        }
    }
    BF_Block_Destroy(&leaf);
    BF_Block_Destroy(&dir);

    if (res == ISAM_OK) {
        info->firstIndexBlock = L + 1;
        info->numIndexBlocks  = (L + epb - 1) / epb;
    }
    return res;
}

// HELPER 6: Συνάρτηση για ταξινόμηση των εγγραφών σε runs και συγχώνευση τους σε ένα ταξινομημένο αρχείο ISAM
static ISAM_ErrorCode sort_runs(int fd, int L, int total_entries, const ISAM_INFO *info) {
    (void)total_entries;
    int epb = isam_entries_per_block(info->attrLength);

    BF_Block *bufs[ISAM_BUFFERS_FOR_SORTING];
    for (int j = 0; j < ISAM_BUFFERS_FOR_SORTING; j++)
        BF_Block_Init(&bufs[j]);

    for (int start = 1; start <= L; start += ISAM_BUFFERS_FOR_SORTING) {
        int m = L - start + 1;
        if (m > ISAM_BUFFERS_FOR_SORTING) m = ISAM_BUFFERS_FOR_SORTING;

        for (int j = 0; j < m; j++) {
            BF_ErrorCode err = BF_GetBlock(fd, start + j, bufs[j]);
            if (err != BF_OK) {
                BF_PrintError(err);
                for (int k = 0; k < j; k++) {
                    BF_UnpinBlock(bufs[k]);
                    BF_Block_Destroy(&bufs[k]);
                }
                for (int k = j; k < ISAM_BUFFERS_FOR_SORTING; k++) {
                    BF_Block_Destroy(&bufs[k]);
                }
                res = ISAM_ERROR;
                return res;
            }
        }

        int n = m * epb;
        if (start + m - 1 == L)
            n = (m - 1) * epb + info->numeric_id;

        sort_in_place(bufs, n, info);

        for (int j = 0; j < m; j++) {
            BF_Block_SetDirty(bufs[j]);
            BF_UnpinBlock(bufs[j]);
        }
    }

    for (int j = 0; j < ISAM_BUFFERS_FOR_SORTING; j++)
        BF_Block_Destroy(&bufs[j]);

    res = ISAM_OK;
    return res;
}

// ---------------------------------------------------------------------------
// EXTERNAL MERGE
// ---------------------------------------------------------------------------

#define MERGE_FANIN (ISAM_BUFFERS_FOR_SORTING - 1)

#if ISAM_BUFFERS_FOR_SORTING < 3
#error "Το ISAM_BUFFERS_FOR_SORTING πρέπει να είναι τουλάχιστον 3 (2 είσοδοι + 1 έξοδος)"
#endif

// HELPER 7: Καθαρισμός της merge_pass
static void merge_cleanup(BF_Block *in[], bool in_pinned[], BF_Block **out, bool out_pinned) {
    BF_ErrorCode err;
    for (int j = 0; j < MERGE_FANIN; j++) {
        if (in_pinned[j]) {
            err = BF_UnpinBlock(in[j]);
            if (err != BF_OK) {
                BF_PrintError(err);
            }
        }
        BF_Block_Destroy(&in[j]);
    }
    if (out_pinned) {
        err = BF_UnpinBlock(*out);
        if (err != BF_OK) {
            BF_PrintError(err);
        }
    }
    BF_Block_Destroy(out);
}

// HELPER 8: Ένα πέρασμα συγχώνευσης
static ISAM_ErrorCode merge_pass(int srcFd, int srcBase, int dstFd, int dstBase,
                                 int runLen, int L, int N, const ISAM_INFO *info) {
    BF_Block *in[MERGE_FANIN];
    BF_Block *out;
    bool in_pinned[MERGE_FANIN] = {false};
    bool out_pinned = false;
    int lo[MERGE_FANIN], hi[MERGE_FANIN], cur[MERGE_FANIN];
    BF_ErrorCode err;

    int attr_len = info->attrLength;
    int epb = isam_entries_per_block(attr_len);
    size_t esz = isam_entry_size(attr_len);

    for (int j = 0; j < MERGE_FANIN; j++)
        BF_Block_Init(&in[j]);
    BF_Block_Init(&out);

    for (int gstart = 0; gstart < L; gstart += MERGE_FANIN * runLen) {
        int k = 0;
        while (k < MERGE_FANIN) {
            int b0 = gstart + k * runLen;
            if (b0 >= L)
                break;
            int b1 = b0 + runLen;
            if (b1 > L)
                b1 = L;

            lo[k] = b0 * epb;
            hi[k] = b1 * epb;
            if (hi[k] > N)
                hi[k] = N;
            cur[k] = lo[k];

            err = BF_GetBlock(srcFd, srcBase + b0, in[k]);
            if (err != BF_OK) {
                BF_PrintError(err);
                merge_cleanup(in, in_pinned, &out, out_pinned);
                res = ISAM_ERROR;
                return res;
            }
            in_pinned[k] = true;
            k++;
        }

        int outIdx = lo[0];
        int remaining = hi[k - 1] - lo[0];

        err = BF_GetBlock(dstFd, dstBase + outIdx / epb, out);
        if (err != BF_OK) {
            BF_PrintError(err);
            merge_cleanup(in, in_pinned, &out, out_pinned);
            res = ISAM_ERROR;
            return res;
        }
        out_pinned = true;

        while (remaining > 0) {
            int best = -1;
            char *best_ptr = NULL;
            ISAM_ENTRY best_entry = {0};
            for (int j = 0; j < k; j++) {
                if (cur[j] >= hi[j])
                    continue;
                char *p = BF_Block_GetData(in[j]) + (size_t)(cur[j] % epb) * esz;
                ISAM_ENTRY e;
                e.key = p;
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
                err = BF_UnpinBlock(out);
                out_pinned = false;
                if (err != BF_OK) {
                    BF_PrintError(err);
                    merge_cleanup(in, in_pinned, &out, out_pinned);
                    res = ISAM_ERROR;
                    return res;
                }
                err = BF_GetBlock(dstFd, dstBase + outIdx / epb, out);
                if (err != BF_OK) {
                    BF_PrintError(err);
                    merge_cleanup(in, in_pinned, &out, out_pinned);
                    res = ISAM_ERROR;
                    return res;
                }
                out_pinned = true;
            }

            if (cur[best] >= hi[best]) {
                err = BF_UnpinBlock(in[best]);
                in_pinned[best] = false;
                if (err != BF_OK) {
                    BF_PrintError(err);
                    merge_cleanup(in, in_pinned, &out, out_pinned);
                    res = ISAM_ERROR;
                    return res;
                }
            } else if (cur[best] % epb == 0) {
                err = BF_UnpinBlock(in[best]);
                in_pinned[best] = false;
                if (err != BF_OK) {
                    BF_PrintError(err);
                    merge_cleanup(in, in_pinned, &out, out_pinned);
                    res = ISAM_ERROR;
                    return res;
                }
                err = BF_GetBlock(srcFd, srcBase + cur[best] / epb, in[best]);
                if (err != BF_OK) {
                    BF_PrintError(err);
                    merge_cleanup(in, in_pinned, &out, out_pinned);
                    res = ISAM_ERROR;
                    return res;
                }
                in_pinned[best] = true;
            }
        }

        BF_Block_SetDirty(out);
        err = BF_UnpinBlock(out);
        out_pinned = false;
        if (err != BF_OK) {
            BF_PrintError(err);
            merge_cleanup(in, in_pinned, &out, out_pinned);
            res = ISAM_ERROR;
            return res;
        }
    }

    merge_cleanup(in, in_pinned, &out, out_pinned);
    res = ISAM_OK;
    return res;
}

// HELPER 9: Αντιγράφει τα μπλοκ 0..L-1 του .tmp στα μπλοκ 1..L του .isam
static ISAM_ErrorCode copy_back(int tmpFd, int fd, int L) {
    BF_Block *src, *dst;
    BF_Block_Init(&src);
    BF_Block_Init(&dst);
    BF_ErrorCode err;

    for (int j = 0; j < L; j++) {
        err = BF_GetBlock(tmpFd, j, src);
        if (err != BF_OK) {
            BF_PrintError(err);
            BF_Block_Destroy(&src);
            BF_Block_Destroy(&dst);
            res = ISAM_ERROR;
            return res;
        }
        err = BF_GetBlock(fd, j + 1, dst);
        if (err != BF_OK) {
            BF_PrintError(err);
            BF_UnpinBlock(src);
            BF_Block_Destroy(&src);
            BF_Block_Destroy(&dst);
            res = ISAM_ERROR;
            return res;
        }

        memcpy(BF_Block_GetData(dst), BF_Block_GetData(src), BF_BLOCK_SIZE);
        BF_Block_SetDirty(dst);

        BF_ErrorCode err_src = BF_UnpinBlock(src);
        BF_ErrorCode err_dst = BF_UnpinBlock(dst);
        if (err_src != BF_OK || err_dst != BF_OK) {
            BF_PrintError(err_src != BF_OK ? err_src : err_dst);
            BF_Block_Destroy(&src);
            BF_Block_Destroy(&dst);
            res = ISAM_ERROR;
            return res;
        }
    }

    BF_Block_Destroy(&src);
    BF_Block_Destroy(&dst);
    res = ISAM_OK;
    return res;
}

// HELPER 10: Κλείνει και σβήνει το προσωρινό αρχείο
static void tmp_cleanup(int tmpFd, const char *tmpName) {
    BF_ErrorCode err = BF_CloseFile(tmpFd);
    if (err != BF_OK) {
        BF_PrintError(err);
    }
    remove(tmpName);
}

// HELPER 11: Όλη η εξωτερική συγχώνευση
static ISAM_ErrorCode external_merge(int fd, int L, int N, const ISAM_INFO *info) {
    char tmpName[sizeof(info->filename) + 8];
    snprintf(tmpName, sizeof(tmpName), "%s.tmp", info->filename);
    remove(tmpName);

    BF_ErrorCode err = BF_CreateFile(tmpName);
    if (err != BF_OK) {
        BF_PrintError(err);
        res = ISAM_ERROR;
        return res;
    }
    int tmpFd;
    err = BF_OpenFile(tmpName, &tmpFd);
    if (err != BF_OK) {
        BF_PrintError(err);
        remove(tmpName);
        res = ISAM_ERROR;
        return res;
    }

    BF_Block *block;
    BF_Block_Init(&block);
    for (int j = 0; j < L; j++) {
        err = BF_AllocateBlock(tmpFd, block);
        if (err != BF_OK) {
            BF_PrintError(err);
            BF_Block_Destroy(&block);
            tmp_cleanup(tmpFd, tmpName);
            res = ISAM_ERROR;
            return res;
        }
        err = BF_UnpinBlock(block);
        if (err != BF_OK) {
            BF_PrintError(err);
            BF_Block_Destroy(&block);
            tmp_cleanup(tmpFd, tmpName);
            res = ISAM_ERROR;
            return res;
        }
    }
    BF_Block_Destroy(&block);

    int srcFd = fd,    srcBase = 1;
    int dstFd = tmpFd, dstBase = 0;
    int runLen = ISAM_BUFFERS_FOR_SORTING;

    while (runLen < L) {
        if (merge_pass(srcFd, srcBase, dstFd, dstBase, runLen, L, N, info) != ISAM_OK) {
            tmp_cleanup(tmpFd, tmpName);
            res = ISAM_ERROR;
            return res;
        }

        int t = srcFd;   srcFd = dstFd;     dstFd = t;
        t = srcBase;     srcBase = dstBase; dstBase = t;

        if (runLen > L / MERGE_FANIN)
            runLen = L;
        else
            runLen *= MERGE_FANIN;
    }

    if (srcFd != fd) {
        if (copy_back(tmpFd, fd, L) != ISAM_OK) {
            tmp_cleanup(tmpFd, tmpName);
            res = ISAM_ERROR;
            return res;
        }
    }

    tmp_cleanup(tmpFd, tmpName);
    res = ISAM_OK;
    return res;
}

ISAM_ErrorCode ISAM_SortAscending(int IndexFileDesc) {
    int i = first_slot(IndexFileDesc);
    if (i < 0) {
        res = ISAM_ERROR;
        return res;
    }

    for (int k = 0; k < BF_MAX_OPEN_FILES; k++) {
        if (open_files[k].is_open) {
            open_files[k].iterator_active = false;
        }
    }

    ISAM_INFO *info = open_files[i].info;

    // Ήδη ταξινομημένο καμία αλλαγή
    if (open_files[i].info->isSorted) {
        res = ISAM_OK;
        return res;
    }

    int LastbockID = info->lastBlockID;
    if (LastbockID == 0) {
        info->isSorted = true;
        BF_Block_SetDirty(open_files[i].metadata_block);
        res = ISAM_OK;
        return res;
    }

    int epb = isam_entries_per_block(info->attrLength);
    int total_entries = (LastbockID - 1) * epb + info->numeric_id;

    if (sort_runs(IndexFileDesc, LastbockID, total_entries, info) != ISAM_OK) {
        res = ISAM_ERROR;
        return res;
    }

    if (LastbockID > ISAM_BUFFERS_FOR_SORTING) {
        if (external_merge(IndexFileDesc, LastbockID, total_entries, info) != ISAM_OK) {
            res = ISAM_ERROR;
            return res;
        }
    }

    if (build_directory(IndexFileDesc, LastbockID, info) != ISAM_OK) {
        res = ISAM_ERROR;
        return res;
    }

    info->isSorted = true;
    BF_Block_SetDirty(open_files[i].metadata_block);
    res = ISAM_OK;
    return res;
}

static int compare_key_with_search(const ISAM_ENTRY *entry, int i) {
    if (open_files[i].info->type == ON_ID || open_files[i].info->type == ON_POSTCODE) {
        int entry_key, search_int;
        memcpy(&entry_key, entry->key, sizeof(int));
        memcpy(&search_int, open_files[i].search_id, sizeof(int));
        return (entry_key > search_int) - (entry_key < search_int);
    }
    return strncmp(entry->key, open_files[i].search_id, open_files[i].info->attrLength);
}

static ISAM_ErrorCode first_sorted_entry(int i, int *retBlockID) {
    ISAM_INFO *info = open_files[i].info;
    int last_data_block = info->lastBlockID;
    if (last_data_block <= 0 || retBlockID == NULL) {
        res = ISAM_EOVAL;
        return res;
    }

    int epb = isam_entries_per_block(info->attrLength);
    blockISAMSetAttrLen(info->attrLength);

    BF_Block *block;
    BF_Block_Init(&block);

    int start_block = 1;

    if (open_files[i].last_operation != 2) {
        int dir_entries_seen = 0;
        int end_index_block = info->firstIndexBlock + info->numIndexBlocks;

        for (int index = info->firstIndexBlock; index < end_index_block && dir_entries_seen < last_data_block; index++) {
            BF_ErrorCode bf_err = BF_GetBlock(open_files[i].fileDesc, index, block);
            if (bf_err != BF_OK) {
                BF_PrintError(bf_err);
                BF_Block_Destroy(&block);
                res = ISAM_ERROR;
                return res;
            }

            bool stop_dir_scan = false;
            for (int entry = 0; entry < epb && dir_entries_seen < last_data_block; entry++) {
                char dir_key[25] = {0};
                ISAM_ENTRY dir_entry = { .key = dir_key, .blockID = 0 };
                if (blockGetISAMentry(block, entry, &dir_entry) != 0) {
                    BF_UnpinBlock(block);
                    BF_Block_Destroy(&block);
                    res = ISAM_ERROR;
                    return res;
                }
                dir_entries_seen++;

                int cmp = compare_key_with_search(&dir_entry, i);
                // Bug 1 fix: για EQUAL (1) θέλουμε cmp < 0, για GREATER (3) θέλουμε cmp <= 0
                bool before = (open_files[i].last_operation == 1) ? (cmp < 0) : (cmp <= 0);
                if (before) {
                    start_block = dir_entry.blockID;
                } else {
                    stop_dir_scan = true;
                    break;
                }
            }

            bf_err = BF_UnpinBlock(block);
            if (bf_err != BF_OK) {
                BF_PrintError(bf_err);
                BF_Block_Destroy(&block);
                res = ISAM_ERROR;
                return res;
            }

            if (stop_dir_scan) {
                break;
            }
        }
    }

    for (int b = start_block; b <= last_data_block; b++) {
        BF_ErrorCode bf_err = BF_GetBlock(open_files[i].fileDesc, b, block);
        if (bf_err != BF_OK) {
            BF_PrintError(bf_err);
            BF_Block_Destroy(&block);
            res = ISAM_ERROR;
            return res;
        }

        int num_entries = (b == last_data_block) ? info->numeric_id : epb;
        for (int pos = 0; pos < num_entries; pos++) {
            char data_key[25] = {0};
            ISAM_ENTRY data_entry = { .key = data_key, .blockID = 0 };
            if (blockGetISAMentry(block, pos, &data_entry) != 0) {
                BF_UnpinBlock(block);
                BF_Block_Destroy(&block);
                res = ISAM_ERROR;
                return res;
            }

            int cmp = compare_key_with_search(&data_entry, i);
            bool match = (open_files[i].last_operation == 1 && cmp == 0) ||
                         (open_files[i].last_operation == 2 && cmp < 0) ||
                         (open_files[i].last_operation == 3 && cmp > 0);

            if (match) {
                *retBlockID = data_entry.blockID;

                if (pos + 1 < num_entries) {
                    open_files[i].current_block = b;
                    open_files[i].current_position = pos + 1;
                } else {
                    open_files[i].current_block = b + 1;
                    open_files[i].current_position = 0;
                }

                BF_UnpinBlock(block);
                BF_Block_Destroy(&block);
                res = ISAM_OK;
                return res;
            }

            if (open_files[i].last_operation == 1 && cmp > 0) {
                BF_UnpinBlock(block);
                BF_Block_Destroy(&block);
                res = ISAM_EOVAL;
                return res;
            }
        }

        bf_err = BF_UnpinBlock(block);
        if (bf_err != BF_OK) {
            BF_PrintError(bf_err);
            BF_Block_Destroy(&block);
            res = ISAM_ERROR;
            return res;
        }
    }

    BF_Block_Destroy(&block);
    res = ISAM_EOVAL;
    return res;
}

static ISAM_ErrorCode sorted_next_entry(int i, int *retBlockID) {
    int epb = isam_entries_per_block(open_files[i].info->attrLength);
    blockISAMSetAttrLen(open_files[i].info->attrLength);

    BF_Block *block;
    BF_Block_Init(&block);

    while (open_files[i].current_block >= 1 &&
           open_files[i].current_block <= open_files[i].info->lastBlockID) {
        int entries = (open_files[i].current_block == open_files[i].info->lastBlockID)
                          ? open_files[i].info->numeric_id
                          : epb;

        if (open_files[i].current_position >= entries) {
            open_files[i].current_block++;
            open_files[i].current_position = 0;
            continue;
        }

        int ret = BF_GetBlock(open_files[i].fileDesc, open_files[i].current_block, block);
        if (ret != BF_OK) {
            BF_PrintError(ret);
            BF_Block_Destroy(&block);
            res = ISAM_ERROR;
            return res;
        }

        char entry_key[25] = {0};
        ISAM_ENTRY entry = { .key = entry_key, .blockID = 0 };
        ret = blockGetISAMentry(block, open_files[i].current_position, &entry);
        if (ret != 0) {
            BF_UnpinBlock(block);
            BF_Block_Destroy(&block);
            res = ISAM_ERROR;
            return res;
        }

        int cmp = compare_key_with_search(&entry, i);

        if ((open_files[i].last_operation == 1 && cmp == 0) ||
            (open_files[i].last_operation == 2 && cmp < 0) ||
            (open_files[i].last_operation == 3 && cmp > 0)) {
            *retBlockID = entry.blockID;
            open_files[i].current_position++;
            BF_UnpinBlock(block);
            BF_Block_Destroy(&block);
            res = ISAM_OK;
            return res;
        }

        open_files[i].current_position++;
        BF_UnpinBlock(block);
        BF_Block_Destroy(&block);
        res = ISAM_EOVAL;
        return res;
    }

    BF_Block_Destroy(&block);
    res = ISAM_EOVAL;
    return res;
}

static ISAM_ErrorCode serial_next_entry(int i, int *retBlockID) {
    int epb = isam_entries_per_block(open_files[i].info->attrLength);
    blockISAMSetAttrLen(open_files[i].info->attrLength);

    while (open_files[i].current_block <= open_files[i].info->lastBlockID) {

        int entries;
        if (open_files[i].current_block == open_files[i].info->lastBlockID) {
            entries = open_files[i].info->numeric_id;
        } else {
            entries = epb;
        }

        if (open_files[i].current_position >= entries) {
            open_files[i].current_block++;
            open_files[i].current_position = 0;
            continue;
        }

        BF_Block *block;
        BF_Block_Init(&block);

        BF_ErrorCode err = BF_GetBlock(open_files[i].fileDesc, open_files[i].current_block, block);
        if (err != BF_OK) {
            BF_PrintError(err);
            BF_Block_Destroy(&block);
            res = ISAM_ERROR;
            return res;
        }

        char entry_key[25] = {0};
        ISAM_ENTRY entry = { .key = entry_key, .blockID = 0 };
        int ret = blockGetISAMentry(block, open_files[i].current_position, &entry);

        if (ret != 0) {
            BF_UnpinBlock(block);
            BF_Block_Destroy(&block);
            res = ISAM_ERROR;
            return res;
        }

        int cmp = compare_key_with_search(&entry, i);

        if ((open_files[i].last_operation == 1 && cmp == 0) ||
            (open_files[i].last_operation == 2 && cmp < 0) ||
            (open_files[i].last_operation == 3 && cmp > 0)) {

            *retBlockID = entry.blockID;

            open_files[i].current_position++;

            BF_UnpinBlock(block);
            BF_Block_Destroy(&block);

            res = ISAM_OK;
            return res;
        }

        open_files[i].current_position++;

        BF_UnpinBlock(block);
        BF_Block_Destroy(&block);
    }

    open_files[i].iterator_active = false;

    res = ISAM_EOVAL;
    return res;
}

ISAM_ErrorCode ISAM_GetNextEntry(int IndexFileDesc, void *value, int operation, int *retBlockID) {
    int i;
    for (i = 0; i < BF_MAX_OPEN_FILES; i++) {
        if (open_files[i].is_open && open_files[i].fileDesc == IndexFileDesc) {
            break;
        }
    }

    if (i == BF_MAX_OPEN_FILES) {
        res = ISAM_ERROR;
        return res;
    }

    if (value == NULL || retBlockID == NULL || operation < 1 || operation > 3 ||
        open_files[i].info->attrLength > 25) {
        res = ISAM_ERROR;
        return res;
    }

    char search_key[25] = {0};
    memcpy(search_key, value, open_files[i].info->attrLength);

    ISAM_ErrorCode r;

    if (open_files[i].iterator_active == false ||
        memcmp(search_key, open_files[i].search_id,
               open_files[i].info->attrLength) != 0 ||
        operation != open_files[i].last_operation) {

        open_files[i].current_block = 1;
        open_files[i].current_position = 0;
        open_files[i].iterator_active = true;

        memcpy(open_files[i].search_id, search_key, sizeof(search_key));
        open_files[i].last_operation = operation;

        if (open_files[i].info->isSorted) {
            r = first_sorted_entry(i, retBlockID);
            if (r != ISAM_OK) {
                open_files[i].iterator_active = false;
            }
            res = r;
            return res;
        }
    }

    if (open_files[i].info->isSorted) {
        r = sorted_next_entry(i, retBlockID);
    } else {
        r = serial_next_entry(i, retBlockID);
    }

    if (r != ISAM_OK) {
        open_files[i].iterator_active = false;
    }

    res = r;
    return res;
}

void ISAM_PrintError(char *ErrorString) {
    const char *msg;

    switch (res) {
        case ISAM_OK:
            msg = "ISAM operation completed successfully";
            break;
        case ISAM_ERROR:
            msg = "ISAM general error";
            break;
        case ISAM_EOVAL:
            msg = "No more matching entries found (end of values)";
            break;
        case ISAM_EOF:
            msg = "End of ISAM file reached";
            break;
        default:
            msg = "Unknown ISAM error";
            break;
    }

    if (ErrorString != NULL && ErrorString[0] != '\0') {
        fprintf(stderr, "%s: %s\n", ErrorString, msg);
    } else {
        fprintf(stderr, "%s\n", msg);
    }
}

void ISAM_Close() {

}