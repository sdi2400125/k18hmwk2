/* block_isam.c */
#include <string.h>
#include "block_isam.h"

/* Προεπιλογή 4 bytes (π.χ. int id / postcode), ενημερώνεται όταν χρειάζεται */
static int g_attr_len = (int)sizeof(int);

static int effective_attr_len(int attr_len) {
    if (attr_len > 0 && (size_t)attr_len + sizeof(int) <= (size_t)BF_BLOCK_SIZE) {
        return attr_len;
    }
    return g_attr_len;
}

void blockISAMSetAttrLen(int attrLen) {
    if (attrLen > 0 && (size_t)attrLen + sizeof(int) <= (size_t)BF_BLOCK_SIZE) {
        g_attr_len = attrLen;
    }
}

int blockSetISAMentryLen(BF_Block *block, int slot, ISAM_ENTRY entry, int attr_len) {
    int len = effective_attr_len(attr_len);
    if (block == NULL || entry.key == NULL)
        return -1;

    int max_slots = isam_entries_per_block(len);
    if (slot < 0 || slot >= max_slots)
        return -1;

    size_t esz = isam_entry_size(len);
    char *dst = (char *)BF_Block_GetData(block) + (size_t)slot * esz;

    memcpy(dst, entry.key, (size_t)len);
    memcpy(dst + (size_t)len, &entry.blockID, sizeof(int));

    BF_Block_SetDirty(block);
    return 0;
}

int blockGetISAMentryLen(BF_Block *block, int slot, ISAM_ENTRY *entry, int attr_len) {
    int len = effective_attr_len(attr_len);
    if (block == NULL || entry == NULL || entry->key == NULL)
        return -1;

    int max_slots = isam_entries_per_block(len);
    if (slot < 0 || slot >= max_slots)
        return -1;

    size_t esz = isam_entry_size(len);
    const char *src = (const char *)BF_Block_GetData(block) + (size_t)slot * esz;

    memcpy(entry->key, src, (size_t)len);
    memcpy(&entry->blockID, src + (size_t)len, sizeof(int));

    return 0;
}

int blockSetISAMentry(BF_Block *block, int slot, ISAM_ENTRY entry) {
    return blockSetISAMentryLen(block, slot, entry, g_attr_len);
}

int blockGetISAMentry(BF_Block *block, int slot, ISAM_ENTRY *entry) {
    return blockGetISAMentryLen(block, slot, entry, g_attr_len);
}