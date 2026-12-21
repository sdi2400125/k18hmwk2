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
#include "catalog.h"

CAT_ErrorCode CAT_Init(const char *dbDir) {
    return CAT_ERROR;
}


CAT_ErrorCode CAT_RegisterTable(const RelCatEntry *relName, const AttrCatEntry *attrs, int attrCount) {
    return CAT_ERROR;
}

CAT_ErrorCode CAT_DropTable(const char *relName) {
    return CAT_ERROR;
}


CAT_ErrorCode CAT_GetTableInfo(const char *relName, RelCatEntry *outRel) {
    return CAT_ERROR;
}


CAT_ErrorCode CAT_GetTableSchema(const char *relName, AttrCatEntry *outAttrs,
 int *outCount) {
    return CAT_ERROR;
 }

CAT_ErrorCode CAT_GetAttrInfo(const char *relName, const char *attrName,
 AttrCatEntry *outAttr) {
    return CAT_ERROR;
 }


CAT_ErrorCode CAT_UpdateTableStats(const char *relName, int recordCount,
 int blockCount, int isOrdered, const char *orderedAttr) {
    return CAT_ERROR;
}

///////////////////////////////////////////////////////////////////////////////////

CAT_ErrorCode CAT_RegisterIndex(const IdxCatEntry *idx) {
    return CAT_ERROR;
}

CAT_ErrorCode CAT_DropIndex(const char *relName, const char *attrName) {
    return CAT_ERROR;
}


CAT_ErrorCode CAT_GetIndexInfo(const char *relName, const char *attrName,
 IdxCatEntry *outIdx) {
    return CAT_ERROR;
}


void CAT_Close() {
    return;
}