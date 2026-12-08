#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "bf.h"
#include "block_records.h"
#include "hp_file.h"
#include "record.h"
#include "isam.h"

#define RECORDS_INPUT_PATH "inputs/records.txt"
#define HP_FILE_NAME "records.hp"
#define ISAM_BASE_NAME "records"

static bool parse_record_line(const char *line, Record *rec) {
    memset(rec, 0, sizeof(Record));
    int n = sscanf(line, " %d %24s %19s %d %19s",
                   &rec->id,
                   rec->firstname,
                   rec->lastname,
                   &rec->postcode,
                   rec->city);
    return n == 5;
}

static void extract_key_and_len(const Record *rec, const char *attrName,
                                void **key_ptr, int *attr_len) {
    static int int_key;
    static char str_key[25];

    if (strcmp(attrName, "id") == 0) {
        int_key = rec->id;
        *key_ptr = &int_key;
        *attr_len = (int)sizeof(int);
    } else if (strcmp(attrName, "postcode") == 0) {
        int_key = rec->postcode;
        *key_ptr = &int_key;
        *attr_len = (int)sizeof(int);
    } else if (strcmp(attrName, "firstname") == 0) {
        memset(str_key, 0, sizeof(str_key));
        strncpy(str_key, rec->firstname, sizeof(rec->firstname) - 1);
        *key_ptr = str_key;
        *attr_len = (int)sizeof(rec->firstname);
    } else if (strcmp(attrName, "lastname") == 0) {
        memset(str_key, 0, sizeof(str_key));
        strncpy(str_key, rec->lastname, sizeof(rec->lastname) - 1);
        *key_ptr = str_key;
        *attr_len = (int)sizeof(rec->lastname);
    } else if (strcmp(attrName, "city") == 0) {
        memset(str_key, 0, sizeof(str_key));
        strncpy(str_key, rec->city, sizeof(rec->city) - 1);
        *key_ptr = str_key;
        *attr_len = (int)sizeof(rec->city);
    } else {
        *key_ptr = NULL;
        *attr_len = 0;
    }
}

static void run_search(int isam_fd, int search_val, int operation, const char *desc) {
    int ret_block = -1;
    ISAM_ErrorCode st;
    int count = 0;

    printf("  [%s] -> ", desc);
    while ((st = ISAM_GetNextEntry(isam_fd, &search_val, operation, &ret_block)) == ISAM_OK) {
        printf("blockID=%d ", ret_block);
        count++;
    }
    if (st == ISAM_EOVAL) {
        printf("(total: %d)\n", count);
    } else {
        printf("\n");
        ISAM_PrintError("ISAM_GetNextEntry error");
    }
}

int main(void) {
    const char *attrName = "id";
    int attrLen = (int)sizeof(int);

    if (BF_Init(LRU) != BF_OK) {
        fprintf(stderr, "BF_Init failed\n");
        return EXIT_FAILURE;
    }

    /* 1. Δημιουργία και άνοιγμα HP file */
    remove(HP_FILE_NAME);
    if (HP_CreateFile(HP_FILE_NAME) != HP_OK) {
        fprintf(stderr, "HP_CreateFile failed\n");
        BF_Close();
        return EXIT_FAILURE;
    }

    int hp_fd = -1;
    if (HP_OpenFile(HP_FILE_NAME, &hp_fd) != HP_OK) {
        fprintf(stderr, "HP_OpenFile failed\n");
        BF_Close();
        return EXIT_FAILURE;
    }

    /* 2. Δημιουργία και άνοιγμα ISAM index file */
    char isam_filename[256];
    snprintf(isam_filename, sizeof(isam_filename), "%s-%s.isam", ISAM_BASE_NAME, attrName);
    remove(isam_filename);

    if (ISAM_CreateIndex(ISAM_BASE_NAME, attrName, attrLen) != ISAM_OK) {
        ISAM_PrintError("ISAM_CreateIndex failed");
        HP_CloseFile(hp_fd);
        BF_Close();
        return EXIT_FAILURE;
    }

    int isam_fd = -1;
    if (ISAM_OpenIndexFile(isam_filename, &isam_fd) != ISAM_OK) {
        ISAM_PrintError("ISAM_OpenIndexFile failed");
        HP_CloseFile(hp_fd);
        BF_Close();
        return EXIT_FAILURE;
    }

    /* 3. Εισαγωγή εγγραφών από inputs/records.txt */
    FILE *fp = fopen(RECORDS_INPUT_PATH, "r");
    if (fp == NULL) {
        perror("Failed to open inputs/records.txt");
        ISAM_CloseIndexFile(isam_fd);
        HP_CloseFile(hp_fd);
        BF_Close();
        return EXIT_FAILURE;
    }

    char line[512];
    int inserted = 0;
    while (fgets(line, sizeof(line), fp) != NULL) {
        if (line[0] == '\n' || line[0] == '\r' || line[0] == '#') {
            continue;
        }
        Record rec;
        if (!parse_record_line(line, &rec)) {
            continue;
        }

        if (HP_InsertEntry(hp_fd, rec) != HP_OK) {
            fprintf(stderr, "HP_InsertEntry failed\n");
            fclose(fp);
            ISAM_CloseIndexFile(isam_fd);
            HP_CloseFile(hp_fd);
            BF_Close();
            return EXIT_FAILURE;
        }

        void *key_val = NULL;
        int cur_len = attrLen;
        extract_key_and_len(&rec, attrName, &key_val, &cur_len);

        int data_block_id = 1;
        if (ISAM_InsertEntry(isam_fd, key_val, &data_block_id) != ISAM_OK) {
            ISAM_PrintError("ISAM_InsertEntry failed");
            fclose(fp);
            ISAM_CloseIndexFile(isam_fd);
            HP_CloseFile(hp_fd);
            BF_Close();
            return EXIT_FAILURE;
        }
        inserted++;
    }
    fclose(fp);
    printf("Inserted %d records into HP and ISAM.\n\n", inserted);

    /* 4. Δύο αναζητήσεις ΠΡΙΝ το ISAM_SortAscending (αταξινόμητο ευρετήριο) */
    printf("=== BEFORE SORT ===\n");
    run_search(isam_fd, 151, 1, "id == 151");
    run_search(isam_fd, 300, 2, "id < 300");

    /* 5. Ταξινόμηση ISAM */
    if (ISAM_SortAscending(isam_fd) != ISAM_OK) {
        ISAM_PrintError("ISAM_SortAscending failed");
        ISAM_CloseIndexFile(isam_fd);
        HP_CloseFile(hp_fd);
        BF_Close();
        return EXIT_FAILURE;
    }

    /* 6. Οι ίδιες δύο αναζητήσεις ΜΕΤΑ το ISAM_SortAscending (ταξινομημένο ευρετήριο) */
    printf("\n=== AFTER SORT ===\n");
    run_search(isam_fd, 151, 1, "id == 151");
    run_search(isam_fd, 300, 2, "id < 300");

    /* 7. Καθαρισμός & κλείσιμο */
    ISAM_CloseIndexFile(isam_fd);
    ISAM_Close();
    HP_CloseFile(hp_fd);
    BF_Close();

    return EXIT_SUCCESS;
}