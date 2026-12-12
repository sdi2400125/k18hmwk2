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
    if (attrLen <= 0 || (size_t)attrLen + sizeof(int) > (size_t)BF_BLOCK_SIZE) {
        return 0;
    }
    return (int)((size_t)BF_BLOCK_SIZE / isam_entry_size(attrLen));
}

/* Ορίζει το ενεργό μήκος κλειδιού για τις κλήσεις χωρίς ρητό attr_len */
void blockISAMSetAttrLen(int attrLen);

/* Εγγραφή / ανάγνωση εγγραφής σε slot μπλοκ με ρητό μήκος κλειδιού */
int blockSetISAMentryLen(BF_Block *block, int slot, ISAM_ENTRY entry, int attr_len);
int blockGetISAMentryLen(BF_Block *block, int slot, ISAM_ENTRY *entry, int attr_len);

/* Βασικό interface με χρήση του αποθηκευμένου attr_len */
int blockSetISAMentry(BF_Block *block, int slot, ISAM_ENTRY entry);
int blockGetISAMentry(BF_Block *block, int slot, ISAM_ENTRY *entry);

#endif