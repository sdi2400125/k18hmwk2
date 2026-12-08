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
        return ISAM_ERROR;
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
        return ISAM_ERROR;
    }

    err = BF_OpenFile(info.filename, &filedesc);
    if (err != BF_OK) {
        BF_PrintError(err);
        cleanup(&block, filedesc, 2);
        return ISAM_ERROR;

    }

    err = BF_AllocateBlock(filedesc, block);
    if (err != BF_OK) {
        BF_PrintError(err);
        cleanup(&block, filedesc, 2);
        return ISAM_ERROR;
    }

    void *data = BF_Block_GetData(block);
    memcpy(data, &info, sizeof(ISAM_INFO));

    BF_Block_SetDirty(block);

    cleanup(&block, filedesc, 3);

    return ISAM_OK;
}

ISAM_ErrorCode ISAM_DestroyIndex(const char *IndexFileName) {
    int i;
    for (i = 0; i < BF_MAX_OPEN_FILES; i++) {
        if (open_files[i].is_open && open_files[i].info != NULL && strcmp(open_files[i].info->filename, IndexFileName) == 0) {
            return ISAM_ERROR;
        }
    }
        // Το αρχείο δεν είναι ανοιχτό, μπορούμε να το διαγράψουμε
        if (remove(IndexFileName) != 0) {
            perror("Error deleting file");
            return ISAM_ERROR;
        }
        return ISAM_OK;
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
    if (i == BF_MAX_OPEN_FILES)
        return ISAM_ERROR;
    
    // Ανοίγουμε το αρχείο ISAM   
    BF_ErrorCode err =BF_OpenFile(IndexFileName, IndexFileDesc);
    if (err != BF_OK) {
        BF_PrintError(err);
        return ISAM_ERROR;
    }

    BF_Block *block;
    BF_Block_Init(&block);
    err = BF_GetBlock(*IndexFileDesc, 0, block);
    
    // Αν δεν μπορούμε να πάρουμε το πρώτο μπλοκ, επιστρέφουμε σφάλμα
    if (err != BF_OK) {
        BF_PrintError(err);
        BF_Block_Destroy(&block);
        BF_CloseFile(*IndexFileDesc);
        return ISAM_ERROR;
    }

    ISAM_INFO *info = (ISAM_INFO *)BF_Block_GetData(block);
    
    // Ελέγχουμε αν το αρχείο είναι έγκυρο ISAM αρχείο μέσω το magic number
    if (info->magic != ISAM_MAGIC ) { 
        err = BF_UnpinBlock(block);
        if (err != BF_OK) {
            BF_PrintError(err);
        }
        BF_Block_Destroy(&block);
        BF_CloseFile(*IndexFileDesc);
        return ISAM_ERROR;
    }


    open_files[i].is_open = true;
    open_files[i].fileDesc = *IndexFileDesc;
    open_files[i].info = info;      
    open_files[i].metadata_block = block;     
    open_files[i].iterator_active = false;
    open_files[i].current_block = 1;
    open_files[i].current_position = 0;
    open_files[i].last_operation = 0;         
   
    return ISAM_OK;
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
    if (i == BF_MAX_OPEN_FILES) 
        return ISAM_ERROR;
    
    // Απελευθερώνουμε το block 0 
    BF_Block *block = open_files[i].metadata_block;
    BF_ErrorCode err = BF_UnpinBlock(open_files[i].metadata_block);

    if (err != BF_OK) {
        BF_PrintError(err);
        return ISAM_ERROR;
    }

    BF_Block_Destroy(&block);

    //=Καθαρίζουμε την θέση στο open_files
    open_files[i].is_open = false;
    open_files[i].info = NULL;
    open_files[i].metadata_block = NULL;
    err = BF_CloseFile(IndexFileDesc);

    // Αν δεν κλείνει το αρχείο, επιστρέφουμε σφάλμα
    if (err != BF_OK) {
        BF_PrintError(err);
        return ISAM_ERROR;
    }

    return ISAM_OK;
}

ISAM_ErrorCode ISAM_InsertEntry(int IndexFileDesc, void *entryValue, void *entryBlockID) {
    int i;
    for (i = 0; i < BF_MAX_OPEN_FILES; i++) {
        if (open_files[i].is_open && open_files[i].fileDesc == IndexFileDesc) {
            break;
        }
    }
    if (i == BF_MAX_OPEN_FILES) {
        return ISAM_ERROR;
    }
    if (open_files[i].info->isSorted) {
        return ISAM_ERROR;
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
            return ISAM_EOVAL;
        }
        int ret = blockSetISAMentry(block, 0, entry);
        if (ret != 0) {
            BF_Block_Destroy(&block);
            return ISAM_ERROR;
        }
        open_files[i].info->lastBlockID++;
        open_files[i].info->numeric_id = 1;        
    } else {
        BF_Block_Init(&block);
        BF_ErrorCode err = BF_GetBlock(open_files[i].fileDesc, open_files[i].info->lastBlockID, block);
        if (err != BF_OK) {
            BF_Block_Destroy(&block);
            return ISAM_ERROR;
        }
        int ret = blockSetISAMentry(block, open_files[i].info->numeric_id, entry);
        if (ret != 0) {
            BF_UnpinBlock(block);
            BF_Block_Destroy(&block);
            return ISAM_ERROR;
        }
        open_files[i].info->numeric_id++;
    }
    BF_Block_SetDirty(open_files[i].metadata_block);
    BF_UnpinBlock(block);
    BF_Block_Destroy(&block);
    return ISAM_OK;
}

//HELPER FUNCTIONS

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
    if(c!=0) return c; 
    

    // Αν τα κλειδιά είναι ίσα, συγκρίνουμε τα blockID για να αποφύγουμε διπλές εγγραφέ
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
        return ISAM_ERROR;
    }
    if (count != L + 1) return ISAM_ERROR;      // το αρχείο πρέπει να έχει μόνο 0..L

    int attr_len = info->attrLength;
    int epb = isam_entries_per_block(attr_len);
    blockISAMSetAttrLen(attr_len);

    BF_Block *leaf, *dir;
    BF_Block_Init(&leaf);
    BF_Block_Init(&dir);
    int idx = 0;
    bool dir_pinned = false;                     // κρατάμε αν το dir έχει pinned μπλοκ
    ISAM_ErrorCode result = ISAM_OK;             // το αποτέλεσμα, με ένα μόνο return στο τέλος

    for (int j = 1; j <= L; j++) {
        char first_key[25] = {0};
        ISAM_ENTRY first = { .key = first_key, .blockID = 0 };

        err = BF_GetBlock(fd, j, leaf);
        if (err != BF_OK) {
            BF_PrintError(err);
            result = ISAM_ERROR;
            break;
        }
        int ret = blockGetISAMentry(leaf, 0, &first);
        err = BF_UnpinBlock(leaf);               // unpin πάντα, ανεξάρτητα από το ret
        if (err != BF_OK) {
            BF_PrintError(err);
            result = ISAM_ERROR;
            break;
        }
        if (ret != 0) {
            result = ISAM_ERROR;
            break;
        }

        if (idx % epb == 0) {                    // χρειάζεται νέο μπλοκ directory
            if (dir_pinned) {
                err = BF_UnpinBlock(dir);        // το προηγούμενο έχει ήδη SetDirty από το blockSet
                dir_pinned = false;
                if (err != BF_OK) {
                    BF_PrintError(err);
                    result = ISAM_ERROR;
                    break;
                }
            }
            err = BF_AllocateBlock(fd, dir);
            if (err != BF_OK) {
                BF_PrintError(err);
                result = ISAM_ERROR;
                break;
            }
            dir_pinned = true;
        }

        char d_key[25] = {0};
        ISAM_ENTRY d = { .key = d_key, .blockID = j };
        memcpy(d.key, first.key, (size_t)attr_len);
        if (blockSetISAMentry(dir, idx % epb, d) != 0) {
            result = ISAM_ERROR;
            break;
        }
        idx++;
    }

    // Κοινός καθαρισμός: τρέχει και στην επιτυχία και στην αποτυχία
    if (dir_pinned) {
        err = BF_UnpinBlock(dir);
        if (err != BF_OK) {
            BF_PrintError(err);
            result = ISAM_ERROR;
        }
    }
    BF_Block_Destroy(&leaf);
    BF_Block_Destroy(&dir);

    if (result == ISAM_OK) {
        info->firstIndexBlock = L + 1;
        info->numIndexBlocks  = (L + epb - 1) / epb;
    }
    return result;
}

// HELPER 6: Συνάρτηση για ταξινόμηση των εγγραφών σε runs και συγχώνευση τους σε ένα ταξινομημένο αρχείο ISAM
static ISAM_ErrorCode sort_runs(int fd, int L, int total_entries, const ISAM_INFO *info) {
    int epb = isam_entries_per_block(info->attrLength);

    BF_Block *bufs[ISAM_BUFFERS_FOR_SORTING];
    for (int j = 0; j < ISAM_BUFFERS_FOR_SORTING; j++)
        BF_Block_Init(&bufs[j]);

    for (int start = 1; start <= L; start += ISAM_BUFFERS_FOR_SORTING) {
        int m = L - start + 1;                       // πόσα μπλοκ μένουν
        if (m > ISAM_BUFFERS_FOR_SORTING) m = ISAM_BUFFERS_FOR_SORTING;

        for (int j = 0; j < m; j++){
            BF_ErrorCode err = BF_GetBlock(fd, start + j, bufs[j]);     
            if (err != BF_OK){
                BF_PrintError(err);
                // Κάνουμε unpin όσα είναι ήδη pinned και destroy τα blocks 
                for (int k = 0; k < j; k++){
                    BF_UnpinBlock(bufs[k]);
                    BF_Block_Destroy(&bufs[k]);
                }
                return ISAM_ERROR;
            }
        }

        int n = m * epb;                             // entries της ομάδας
        if (start + m - 1 == L)                      // περιέχει το τελευταίο μπλοκ
            n = (m - 1) * epb + info->numeric_id;

        sort_in_place(bufs, n, info);

        for (int j = 0; j < m; j++) {
            BF_Block_SetDirty(bufs[j]);
            BF_UnpinBlock(bufs[j]);
        }
    }

    for (int j = 0; j < ISAM_BUFFERS_FOR_SORTING; j++)
        BF_Block_Destroy(&bufs[j]);
    return ISAM_OK;

}




ISAM_ErrorCode ISAM_SortAscending(int IndexFileDesc) {
    int i = first_slot(IndexFileDesc);
    if(i < 0)
        return ISAM_ERROR;
    
    ISAM_INFO *info = open_files[i].info;

    //Ηδη ταξινομημένο καμία αλλαγή
    if(open_files[i].info->isSorted)
        return ISAM_OK;
    

    int LastbockID = info->lastBlockID;
    if(LastbockID == 0 ){
        info->isSorted = true;
        BF_Block_SetDirty(open_files[i].metadata_block);
        return ISAM_OK;
    }

    int epb = isam_entries_per_block(info->attrLength);

    // Τα συνολικά entries υπολογίζονται από τον αριθμο των μπλοκ και τον αριθμό των entries στο τελευταίο μπλοκ
    int total_entries = (LastbockID - 1) * epb + info->numeric_id;

    if (sort_runs(IndexFileDesc, LastbockID, total_entries, info) != ISAM_OK)
    return ISAM_ERROR;

    if (LastbockID > ISAM_BUFFERS_FOR_SORTING) {
    // external_merge
    return ISAM_ERROR;
}

    if (build_directory(IndexFileDesc, LastbockID, info) != ISAM_OK)
        return ISAM_ERROR;

    info->isSorted = true;                       // μόνο αφού έχει χτιστεί το directory
    BF_Block_SetDirty(open_files[i].metadata_block);
    return ISAM_OK;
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
        return ISAM_EOVAL;
    }

    int epb = isam_entries_per_block(info->attrLength);
    blockISAMSetAttrLen(info->attrLength);

    BF_Block *block;
    BF_Block_Init(&block);

    int start_block = 1;

    // Για operation 1 (==) και 3 (>), εντοπίζουμε το leaf block από το directory
    if (open_files[i].last_operation != 2) {
        int dir_entries_seen = 0;
        int end_index_block = info->firstIndexBlock + info->numIndexBlocks;

        for (int index = info->firstIndexBlock; index < end_index_block && dir_entries_seen < last_data_block; index++) {
            BF_ErrorCode bf_err = BF_GetBlock(open_files[i].fileDesc, index, block);
            if (bf_err != BF_OK) {
                BF_PrintError(bf_err);
                BF_Block_Destroy(&block);
                return ISAM_ERROR;
            }

            for (int entry = 0; entry < epb && dir_entries_seen < last_data_block; entry++) {
                char dir_key[25] = {0};
                ISAM_ENTRY dir_entry = { .key = dir_key, .blockID = 0 };
                if (blockGetISAMentry(block, entry, &dir_entry) != 0) {
                    BF_UnpinBlock(block);
                    BF_Block_Destroy(&block);
                    return ISAM_ERROR;
                }
                dir_entries_seen++;

                int cmp = compare_key_with_search(&dir_entry, i);
                if (cmp <= 0) {
                    start_block = dir_entry.blockID;
                } else {
                    break;
                }
            }

            bf_err = BF_UnpinBlock(block);
            if (bf_err != BF_OK) {
                BF_PrintError(bf_err);
                BF_Block_Destroy(&block);
                return ISAM_ERROR;
            }
        }
    }

    for (int b = start_block; b <= last_data_block; b++) {
        BF_ErrorCode bf_err = BF_GetBlock(open_files[i].fileDesc, b, block);
        if (bf_err != BF_OK) {
            BF_PrintError(bf_err);
            BF_Block_Destroy(&block);
            return ISAM_ERROR;
        }

        int num_entries = (b == last_data_block) ? info->numeric_id : epb;
        for (int pos = 0; pos < num_entries; pos++) {
            char data_key[25] = {0};
            ISAM_ENTRY data_entry = { .key = data_key, .blockID = 0 };
            if (blockGetISAMentry(block, pos, &data_entry) != 0) {
                BF_UnpinBlock(block);
                BF_Block_Destroy(&block);
                return ISAM_ERROR;
            }

            int cmp = compare_key_with_search(&data_entry, i);
            bool match = (open_files[i].last_operation == 1 && cmp == 0) ||
                         (open_files[i].last_operation == 2 && cmp < 0) ||
                         (open_files[i].last_operation == 3 && cmp > 0);

            if (match) {
                *retBlockID = data_entry.blockID;

                // Ετοιμάζουμε τον iterator για το αμέσως επόμενο entry
                if (pos + 1 < num_entries) {
                    open_files[i].current_block = b;
                    open_files[i].current_position = pos + 1;
                } else {
                    open_files[i].current_block = b + 1;
                    open_files[i].current_position = 0;
                }

                BF_UnpinBlock(block);
                BF_Block_Destroy(&block);
                return ISAM_OK;
            }

            if (open_files[i].last_operation == 1 && cmp > 0) {
                BF_UnpinBlock(block);
                BF_Block_Destroy(&block);
                return ISAM_EOVAL;
            }
        }

        bf_err = BF_UnpinBlock(block);
        if (bf_err != BF_OK) {
            BF_PrintError(bf_err);
            BF_Block_Destroy(&block);
            return ISAM_ERROR;
        }
    }

    BF_Block_Destroy(&block);
    return ISAM_EOVAL;
}

static ISAM_ErrorCode sorted_next_entry(int i, int *retBlockID) {
    int epb = isam_entries_per_block(open_files[i].info->attrLength);
    blockISAMSetAttrLen(open_files[i].info->attrLength);

    BF_Block *block;
    BF_Block_Init(&block);

    if (open_files[i].current_block < 1 ||
        open_files[i].current_block > open_files[i].info->lastBlockID) {
        BF_Block_Destroy(&block);
        return ISAM_EOVAL;
    }

    if (open_files[i].current_position >= epb) {
        open_files[i].current_block++;
        open_files[i].current_position = 0;
        if (open_files[i].current_block > open_files[i].info->lastBlockID) {
            BF_Block_Destroy(&block);
            return ISAM_EOVAL;
        }
    }

    int ret = BF_GetBlock(open_files[i].fileDesc, open_files[i].current_block, block);
    if (ret != BF_OK) {
        BF_PrintError(ret);
        BF_Block_Destroy(&block);
        return ISAM_ERROR;
    }

    char entry_key[25] = {0};
    ISAM_ENTRY entry = { .key = entry_key, .blockID = 0 };
    ret = blockGetISAMentry(block, open_files[i].current_position, &entry);
    if (ret != 0) {
        BF_UnpinBlock(block);
        BF_Block_Destroy(&block);
        return ISAM_ERROR;
    }

    int cmp;
    if (open_files[i].info->type == ON_ID || open_files[i].info->type == ON_POSTCODE) {
        int entry_key_int, search_int;
        memcpy(&entry_key_int, entry.key, sizeof(int));
        memcpy(&search_int, open_files[i].search_id, sizeof(int));
        cmp = (entry_key_int > search_int) - (entry_key_int < search_int);
    } else {
        cmp = strncmp(entry.key, open_files[i].search_id, open_files[i].info->attrLength);
    }

    if ((open_files[i].last_operation == 1 && cmp == 0) ||
        (open_files[i].last_operation == 2 && cmp < 0) ||
        (open_files[i].last_operation == 3 && cmp > 0)) {
        *retBlockID = entry.blockID;
        open_files[i].current_position++;
        BF_UnpinBlock(block);
        BF_Block_Destroy(&block);
        return ISAM_OK;
    }

    open_files[i].current_position++;
    BF_UnpinBlock(block);
    BF_Block_Destroy(&block);
    return ISAM_EOVAL;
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
            return ISAM_ERROR;
        }

        char entry_key[25] = {0};
        ISAM_ENTRY entry = { .key = entry_key, .blockID = 0 };
        int ret = blockGetISAMentry(block, open_files[i].current_position, &entry);

        if (ret != 0) {
            BF_UnpinBlock(block);
            BF_Block_Destroy(&block);
            return ISAM_ERROR;
        }

        int cmp;

        if (open_files[i].info->type == ON_ID ||
            open_files[i].info->type == ON_POSTCODE) {

            int entry_key_int, search_int;

            memcpy(&entry_key_int, entry.key, sizeof(int));
            memcpy(&search_int, open_files[i].search_id, sizeof(int));

            cmp = (entry_key_int > search_int) - (entry_key_int < search_int);

        } else {
            cmp = strncmp(entry.key, open_files[i].search_id,
                          open_files[i].info->attrLength);
        }

        if ((open_files[i].last_operation == 1 && cmp == 0) ||
            (open_files[i].last_operation == 2 && cmp < 0) ||
            (open_files[i].last_operation == 3 && cmp > 0)) {

            *retBlockID = entry.blockID;

            open_files[i].current_position++;

            BF_UnpinBlock(block);
            BF_Block_Destroy(&block);

            return ISAM_OK;
        }

        open_files[i].current_position++;

        BF_UnpinBlock(block);
        BF_Block_Destroy(&block);
    }

    open_files[i].iterator_active = false;

    return ISAM_EOVAL;
}


ISAM_ErrorCode ISAM_GetNextEntry(int IndexFileDesc, void *value, int operation, int *retBlockID) {
    int i;
    for (i = 0; i < BF_MAX_OPEN_FILES; i++) {
        if (open_files[i].is_open && open_files[i].fileDesc == IndexFileDesc) {
            break;
        }
    }

    if (i == BF_MAX_OPEN_FILES) {
        return ISAM_ERROR;
    }

    if (value == NULL || retBlockID == NULL || operation < 1 || operation > 3 ||
        open_files[i].info->attrLength > 25) {
        return ISAM_ERROR;
    }

    char search_key[25] = {0};
    memcpy(search_key, value, open_files[i].info->attrLength);

    if (open_files[i].iterator_active == false ||
        memcmp(search_key, open_files[i].search_id,
               open_files[i].info->attrLength) != 0 ||
        operation != open_files[i].last_operation) {

        open_files[i].current_block = 1;
        open_files[i].current_position = 0;
        open_files[i].iterator_active = true;

        memcpy(open_files[i].search_id, search_key, sizeof(search_key));
        open_files[i].last_operation = operation;

        if (open_files[i].info->isSorted)
            return first_sorted_entry(i, retBlockID);
    }

    if (open_files[i].info->isSorted) {
        return sorted_next_entry(i, retBlockID);
    } else {
        return serial_next_entry(i, retBlockID);
    }
}

void ISAM_PrintError(char *ErrorString) {
    fprintf(stderr, "%s\n", ErrorString);
}

void ISAM_Close() {

}