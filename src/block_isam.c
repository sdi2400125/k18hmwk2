/* block_isam.c */
#include <string.h>
#include "block_isam.h"

/* Προεπιλογή 4 bytes (π.χ. int id / postcode), ενημερώνεται από το ISAM με info->attrLength */
static int g_attr_len = (int)sizeof(int);

void blockISAMSetAttrLen(int attrLen) {
    if (attrLen > 0 && (size_t)attrLen + sizeof(int) <= (size_t)BF_BLOCK_SIZE) {
        g_attr_len = attrLen;
    }
}

int blockSetISAMentry(BF_Block *block, int slot, ISAM_ENTRY entry) {
    if (block == NULL || entry.key == NULL)
        return -1;

    int max_slots = isam_entries_per_block(g_attr_len);
    if (slot < 0 || slot >= max_slots)
        return -1;

    size_t esz = isam_entry_size(g_attr_len);
    char *data = (char *)BF_Block_GetData(block);
    char *dst = data + (size_t)slot * esz;

    memcpy(dst, entry.key, (size_t)g_attr_len);
    memcpy(dst + (size_t)g_attr_len, &entry.blockID, sizeof(int));

    BF_Block_SetDirty(block);
    return 0;
}

int blockGetISAMentry(BF_Block *block, int slot, ISAM_ENTRY *entry) {
    if (block == NULL || entry == NULL || entry->key == NULL)
        return -1;

    int max_slots = isam_entries_per_block(g_attr_len);
    if (slot < 0 || slot >= max_slots)
        return -1;

    size_t esz = isam_entry_size(g_attr_len);
    const char *data = (const char *)BF_Block_GetData(block);
    const char *src = data + (size_t)slot * esz;

    memcpy(entry->key, src, (size_t)g_attr_len);
    memcpy(&entry->blockID, src + (size_t)g_attr_len, sizeof(int));

    return 0;
}