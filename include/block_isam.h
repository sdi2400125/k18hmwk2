#ifndef BLOCK_ISAM_H
#define BLOCK_ISAM_H

#include <stddef.h>
#include "bf.h"

typedef struct {
    char *key;
    int blockID;
} ISAM_ENTRY;

static inline size_t isam_entry_size(int attrLen) {
    return (size_t)attrLen + sizeof(int);
}

static inline int isam_entries_per_block(int attrLen) {
    if (attrLen <= 0) return 0;
    return (int)((size_t)BF_BLOCK_SIZE / isam_entry_size(attrLen));
}

/* Ορίζει το ενεργό μήκος κλειδιού για τις κλήσεις blockSet/GetISAMentry */
void blockISAMSetAttrLen(int attrLen);

/* Κρατούν το ίδιο interface */
int blockSetISAMentry(BF_Block *block, int slot, ISAM_ENTRY entry);
int blockGetISAMentry(BF_Block *block, int slot, ISAM_ENTRY *entry);

#endif