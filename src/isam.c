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
    info.maxEntriesPerBlock = BF_BLOCK_SIZE / (attrLen + sizeof(int));
    info.isSorted = false;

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
    return ISAM_ERROR;
}

ISAM_ErrorCode ISAM_CloseIndexFile(int IndexFileDesc) {
    return ISAM_ERROR;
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
    entry.key = entryValue;
    entry.blockID = entryBlockID;
    if (open_files[i].info->lastBlockID == 0 || open_files[i].info->numeric_id == open_files[i].info->maxEntriesPerBlock) {
        BF_Block_Init(&block);
        BF_ErrorCode err = BF_AllocateBlock(IndexFileDesc, block);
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
        BF_ErrorCode err = BF_GetBlock(IndexFileDesc, open_files[i].info->lastBlockID, block);
        if (err != BF_OK) {
            BF_UnpinBlock(block);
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
    BF_Block_SetDirty(block);
    BF_UnpinBlock(block);
    BF_Block_Destroy(&block);
    return ISAM_OK;
}

ISAM_ErrorCode ISAM_SortAscending(int IndexFileDesc) {
    return ISAM_ERROR;
}

ISAM_ErrorCode ISAM_GetNextEntry(int IndexFileDesc, void *value, int operation, int *retBlockID) {
    return ISAM_ERROR;
}

void ISAM_PrintError(char *ErrorString) {
    fprintf(stderr, "%s\n", ErrorString);
}

void ISAM_Close() {

}