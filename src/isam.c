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
    BF_Block *block;
    ISAM_ENTRY entry;
    memcpy(entry.key, entryValue, open_files[i].info->attrLength);
    entry.blockID = *(int *)entryBlockID;
    if (open_files[i].info->lastBlockID == 0 || open_files[i].info->numeric_id == ENTRIES_PER_BLOCK) {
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

ISAM_ErrorCode ISAM_SortAscending(int IndexFileDesc) {
    return ISAM_ERROR;
}

static ISAM_ErrorCode sorted_next_entry(int i, int *retBlockID) {
    return ISAM_ERROR;
}

static ISAM_ErrorCode serial_next_entry(int i, int *retBlockID) {
    while (open_files[i].current_block <= open_files[i].info->lastBlockID) {

        int entries;
        if (open_files[i].current_block == open_files[i].info->lastBlockID) {
            entries = open_files[i].info->numeric_id;
        } else {
            entries = ENTRIES_PER_BLOCK;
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

        ISAM_ENTRY entry = {0};
        int ret = blockGetISAMentry(block, open_files[i].current_position, &entry);

        if (ret != 0) {
            BF_UnpinBlock(block);
            BF_Block_Destroy(&block);
            return ISAM_ERROR;
        }

        int cmp;

        if (open_files[i].info->type == ON_ID ||
            open_files[i].info->type == ON_POSTCODE) {

            int entry_key, search_int;

            memcpy(&entry_key, entry.key, sizeof(int));
            memcpy(&search_int, open_files[i].search_id, sizeof(int));

            cmp = (entry_key > search_int) - (entry_key < search_int);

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