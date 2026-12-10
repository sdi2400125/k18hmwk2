#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "bf.h"
#include "block_records.h"
#include "hp_file.h"
#include "record.h"
#include "isam.h"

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

static bool parse_search_value(const char *attrName, const char *val_str,
                               void *out_val, int *out_len) {
    if (strcmp(attrName, "id") == 0 || strcmp(attrName, "postcode") == 0) {
        char *endptr = NULL;
        long v = strtol(val_str, &endptr, 10);
        if (val_str[0] == '\0' || (endptr != NULL && *endptr != '\0')) {
            return false;
        }
        int iv = (int)v;
        memcpy(out_val, &iv, sizeof(int));
        *out_len = (int)sizeof(int);
        return true;
    } else if (strcmp(attrName, "firstname") == 0) {
        char buf[25] = {0};
        strncpy(buf, val_str, sizeof(buf) - 1);
        memcpy(out_val, buf, sizeof(buf));
        *out_len = (int)sizeof(buf);
        return true;
    } else if (strcmp(attrName, "lastname") == 0) {
        char buf[20] = {0};
        strncpy(buf, val_str, sizeof(buf) - 1);
        memcpy(out_val, buf, sizeof(buf));
        *out_len = (int)sizeof(buf);
        return true;
    } else if (strcmp(attrName, "city") == 0) {
        char buf[20] = {0};
        strncpy(buf, val_str, sizeof(buf) - 1);
        memcpy(out_val, buf, sizeof(buf));
        *out_len = (int)sizeof(buf);
        return true;
    }
    return false;
}

static void close_all_quiet(int isam_fd, int hp_fd) {
    if (isam_fd >= 0) {
        ISAM_CloseIndexFile(isam_fd);
    }
    ISAM_Close();
    if (hp_fd >= 0) {
        HP_CloseFile(hp_fd);
    }
    BF_Close();
}

static bool record_matches(const Record *rec, const char *attrName,
                           const void *search_val, int operation) {
    int cmp = 0;

    if (strcmp(attrName, "id") == 0) {
        int target = 0;
        memcpy(&target, search_val, sizeof(int));
        cmp = (rec->id > target) - (rec->id < target);
    } else if (strcmp(attrName, "postcode") == 0) {
        int target = 0;
        memcpy(&target, search_val, sizeof(int));
        cmp = (rec->postcode > target) - (rec->postcode < target);
    } else if (strcmp(attrName, "firstname") == 0) {
        cmp = strncmp(rec->firstname, (const char *)search_val, sizeof(rec->firstname));
    } else if (strcmp(attrName, "lastname") == 0) {
        cmp = strncmp(rec->lastname, (const char *)search_val, sizeof(rec->lastname));
    } else if (strcmp(attrName, "city") == 0) {
        cmp = strncmp(rec->city, (const char *)search_val, sizeof(rec->city));
    } else {
        return false;
    }

    return (operation == 1 && cmp == 0) ||
           (operation == 2 && cmp < 0) ||
           (operation == 3 && cmp > 0);
}

static void print_records_for_block(int hp_fd, int target_block_id,
                                    const char *attrName, const void *search_val,
                                    int operation) {
    Record rec;
    int pos = 0;

    while (HP_GetEntry(hp_fd, target_block_id, pos, &rec) == HP_OK) {
        if (record_matches(&rec, attrName, search_val, operation)) {
            printf("      -> Record [block=%d, pos=%d]: id=%d, firstname=%s, lastname=%s, postcode=%d, city=%s\n",
                   target_block_id, pos, rec.id, rec.firstname, rec.lastname, rec.postcode, rec.city);
        }
        pos++;
    }
}

static void run_search(int isam_fd, int hp_fd, const char *attrName, void *search_val, int operation, const char *desc) {
    int ret_block = -1;
    ISAM_ErrorCode st;
    int count = 0;

    printf("  [%s] -> ", desc);
    while ((st = ISAM_GetNextEntry(isam_fd, search_val, operation, &ret_block)) == ISAM_OK) {
        printf("blockID=%d ", ret_block);
        print_records_for_block(hp_fd, ret_block, attrName, search_val, operation);
        count++;
    }
    if (st == ISAM_EOVAL) {
        printf("(OK - end of values, total: %d)\n", count);
    } else {
        printf("(FAILED)\n");
        ISAM_PrintError("ISAM_GetNextEntry");
    }
}

int main(int argc, char *argv[]) {
    if (argc != 5) {
        fprintf(stderr, "Usage: %s <records_file> <key> <value> <operation>\n", argv[0]);
        fprintf(stderr, "  key: id | firstname | lastname | postcode | city\n");
        fprintf(stderr, "  operation: 1 (EQUAL), 2 (LESS THAN), 3 (GREATER THAN)\n");
        return EXIT_FAILURE;
    }

    const char *records_path = argv[1];
    const char *attrName = argv[2];
    const char *val_str = argv[3];

    char *endptr = NULL;
    long op_long = strtol(argv[4], &endptr, 10);
    if (argv[4][0] == '\0' || (endptr != NULL && *endptr != '\0')) {
        fprintf(stderr, "ERROR: Invalid operation '%s'\n", argv[4]);
        return EXIT_FAILURE;
    }
    int operation = (int)op_long;
    if (operation < 1 || operation > 3) {
        fprintf(stderr, "ERROR: Operation must be 1, 2, or 3\n");
        return EXIT_FAILURE;
    }

    char search_buf[25] = {0};
    int attrLen = 0;
    if (!parse_search_value(attrName, val_str, search_buf, &attrLen)) {
        fprintf(stderr, "ERROR: Invalid key attribute '%s' or value '%s'\n", attrName, val_str);
        return EXIT_FAILURE;
    }

    int hp_fd = -1;
    int isam_fd = -1;

    if (BF_Init(LRU) != BF_OK) {
        fprintf(stderr, "ERROR: BF_Init failed\n");
        return EXIT_FAILURE;
    }
    printf("OK: BF_Init succeeded\n");

    /* 1. Δημιουργία και άνοιγμα HP file */
    remove(HP_FILE_NAME);
    if (HP_CreateFile(HP_FILE_NAME) != HP_OK) {
        fprintf(stderr, "ERROR: HP_CreateFile failed for '%s'\n", HP_FILE_NAME);
        BF_Close();
        return EXIT_FAILURE;
    }
    printf("OK: HP_CreateFile succeeded ('%s')\n", HP_FILE_NAME);

    if (HP_OpenFile(HP_FILE_NAME, &hp_fd) != HP_OK) {
        fprintf(stderr, "ERROR: HP_OpenFile failed for '%s'\n", HP_FILE_NAME);
        BF_Close();
        return EXIT_FAILURE;
    }
    printf("OK: HP_OpenFile succeeded (fd=%d)\n", hp_fd);

    /* 2. Δημιουργία και άνοιγμα ISAM index file */
    char isam_filename[256];
    snprintf(isam_filename, sizeof(isam_filename), "%s-%s.isam", ISAM_BASE_NAME, attrName);
    remove(isam_filename);

    if (ISAM_CreateIndex(ISAM_BASE_NAME, attrName, attrLen) != ISAM_OK) {
        ISAM_PrintError("ERROR: ISAM_CreateIndex");
        close_all_quiet(-1, hp_fd);
        return EXIT_FAILURE;
    }
    printf("OK: ISAM_CreateIndex succeeded ('%s')\n", isam_filename);

    if (ISAM_OpenIndexFile(isam_filename, &isam_fd) != ISAM_OK) {
        ISAM_PrintError("ERROR: ISAM_OpenIndexFile");
        close_all_quiet(-1, hp_fd);
        return EXIT_FAILURE;
    }
    printf("OK: ISAM_OpenIndexFile succeeded (fd=%d)\n", isam_fd);

    /* 3. Εισαγωγή εγγραφών από το αρχείο που δόθηκε ως όρισμα */
    FILE *fp = fopen(records_path, "r");
    if (fp == NULL) {
        perror("ERROR: Failed to open records file");
        close_all_quiet(isam_fd, hp_fd);
        return EXIT_FAILURE;
    }

    char line[512];
    int inserted = 0;
    int line_num = 0;
    while (fgets(line, sizeof(line), fp) != NULL) {
        line_num++;
        if (line[0] == '\n' || line[0] == '\r' || line[0] == '#') {
            continue;
        }
        Record rec;
        if (!parse_record_line(line, &rec)) {
            fprintf(stderr, "WARNING: Skipping malformed line %d in '%s'\n", line_num, records_path);
            continue;
        }

        int BlockID = 0;
        if (HP_InsertEntry(hp_fd, rec, &BlockID) != HP_OK) {
            fprintf(stderr, "ERROR: HP_InsertEntry failed on line %d (id=%d)\n", line_num, rec.id);
            fclose(fp);
            close_all_quiet(isam_fd, hp_fd);
            return EXIT_FAILURE;
        }

        void *key_val = NULL;
        int cur_len = attrLen;
        extract_key_and_len(&rec, attrName, &key_val, &cur_len);

        if (ISAM_InsertEntry(isam_fd, key_val, &BlockID) != ISAM_OK) {
            ISAM_PrintError("ERROR: ISAM_InsertEntry");
            fclose(fp);
            close_all_quiet(isam_fd, hp_fd);
            return EXIT_FAILURE;
        }
        inserted++;
    }
    fclose(fp);
    printf("OK: Inserted %d records into HP and ISAM\n\n", inserted);

    char desc[160];
    snprintf(desc, sizeof(desc), "%s value=%s op=%d", attrName, val_str, operation);

    /* 4. Αναζήτηση ΠΡΙΝ το ISAM_SortAscending (αταξινόμητο ευρετήριο) */
    printf("=== BEFORE SORT ===\n");
    run_search(isam_fd, hp_fd, attrName, search_buf, operation, desc);

    /* 5. Ταξινόμηση ISAM */
    printf("\n=== SORTING ISAM ===\n");
    if (ISAM_SortAscending(isam_fd) != ISAM_OK) {
        ISAM_PrintError("ERROR: ISAM_SortAscending");
        close_all_quiet(isam_fd, hp_fd);
        return EXIT_FAILURE;
    }
    printf("OK: ISAM_SortAscending succeeded\n");

    /* 6. Η ίδια αναζήτηση ΜΕΤΑ το ISAM_SortAscending (ταξινομημένο ευρετήριο) */
    printf("\n=== AFTER SORT ===\n");
    run_search(isam_fd, hp_fd, attrName, search_buf, operation, desc);

    /* 7. Καθαρισμός & κλείσιμο */
    printf("\n=== CLEANUP ===\n");
    if (ISAM_CloseIndexFile(isam_fd) != ISAM_OK) {
        ISAM_PrintError("ERROR: ISAM_CloseIndexFile");
        close_all_quiet(-1, hp_fd);
        return EXIT_FAILURE;
    }
    printf("OK: ISAM_CloseIndexFile succeeded\n");
    isam_fd = -1;

    ISAM_Close();
    printf("OK: ISAM_Close completed\n");

    if (HP_CloseFile(hp_fd) != HP_OK) {
        fprintf(stderr, "ERROR: HP_CloseFile failed\n");
        BF_Close();
        return EXIT_FAILURE;
    }
    printf("OK: HP_CloseFile succeeded\n");
    hp_fd = -1;

    if (BF_Close() != BF_OK) {
        fprintf(stderr, "ERROR: BF_Close failed\n");
        return EXIT_FAILURE;
    }
    printf("OK: BF_Close succeeded\n");

    return EXIT_SUCCESS;
}