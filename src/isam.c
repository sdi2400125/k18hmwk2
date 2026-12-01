#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "bf.h"
#include "block_records.h"
#include "hp_file.h"
#include "record.h"
#include "isam.h"

typedef struct {
    int fileDesc;
    ISAM_INFO *info;
    BF_Block *metadata_block;
} OpenFile;
static OpenFile open_files[BF_MAX_OPEN_FILES] = {0};  /* πίνακας με τα metadata των ανοιχτών αρχείων σωρού */


ISAM_ErrorCode ISAM_CreateIndex(const char *fileName, const char *attrName, const int attrLen) {
    return ISAM_ERROR;
}

ISAM_ErrorCode ISAM_DestroyIndex(const char *IndexFileName) {
    return ISAM_ERROR;
}

ISAM_ErrorCode ISAM_OpenIndexFile(const char *IndexFileName, int *IndexFileDesc) {
    return ISAM_ERROR;
}

ISAM_ErrorCode ISAM_CloseIndexFile(int IndexFileDesc) {
    return ISAM_ERROR;
}

ISAM_ErrorCode ISAM_InsertEntry(int IndexFileDesc, void *entryValue, void *entryBlockID) {
    return ISAM_ERROR;
}

ISAM_ErrorCode ISAM_SortAscending(int IndexFileDesc) {
    return ISAM_ERROR;
}

ISAM_ErrorCode ISAM_GetNextEntry(int IndexFileDesc, void *value, int operation, int *retBlοkID) {
    return ISAM_ERROR;
}

void ISAM_PrintError(char *ErrorString) {
    fprintf(stderr, "%s\n", ErrorString);
}

void ISAM_Close() {

}