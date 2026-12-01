#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "bf.h"
#include "block_records.h"
#include "hp_file.h"
#include "record.h"
#include "isam.h"

int main() {
    // Example usage of ISAM functions
    const char *fileName = "customer";
    const char *attrName = "id";
    int attrLen = sizeof(int);
    
    ISAM_ErrorCode result = ISAM_CreateIndex(fileName, attrName, attrLen);
    if (result != ISAM_OK) {
        ISAM_PrintError("Failed to create index.");
        return EXIT_FAILURE;
    }

    int indexFileDesc;
    result = ISAM_OpenIndexFile("customer-id.isam", &indexFileDesc);
    if (result != ISAM_OK) {
        ISAM_PrintError("Failed to open index file.");
        return EXIT_FAILURE;
    }

    // Insert an entry
    int entryValue = 12345;
    int entryBlockID = 1; // Assuming block ID is 1 for this example
    result = ISAM_InsertEntry(indexFileDesc, &entryValue, &entryBlockID);
    if (result != ISAM_OK) {
        ISAM_PrintError("Failed to insert entry.");
        return EXIT_FAILURE;
    }

    // Sort the index
    result = ISAM_SortAscending(indexFileDesc);
    if (result != ISAM_OK) {
        ISAM_PrintError("Failed to sort index.");
        return EXIT_FAILURE;
    }

    // Close the index file
    result = ISAM_CloseIndexFile(indexFileDesc);
    if (result != ISAM_OK) {
        ISAM_PrintError("Failed to close index file.");
        return EXIT_FAILURE;
    }

    // Destroy the index file
    result = ISAM_DestroyIndex("customer-id.isam");
    if (result != ISAM_OK) {
        ISAM_PrintError("Failed to destroy index file.");
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}