#include <string.h>

#include "block_isam.h"

int blockSetISAMentry(BF_Block *block, int slot, ISAM_ENTRY entry) {
  if (slot < 0 || slot >= ENTRIES_PER_BLOCK)
    return -1;

  char *data = BF_Block_GetData(block);

  /* Αντιγραφή της εγγραφής στη θέση slot του block */
  memcpy(data + slot * sizeof(ISAM_ENTRY), &entry, sizeof(ISAM_ENTRY));

  /* Τα περιεχόμενα του block άλλαξαν, οπότε πρέπει κάποια στιγμή να γραφτούν
     στον δίσκο */
  BF_Block_SetDirty(block);
  return 0;
}

int blockGetISAMentry(BF_Block *block, int slot, ISAM_ENTRY *entry) {
  if (slot < 0 || slot >= ENTRIES_PER_BLOCK)
    return -1;

  char *data = BF_Block_GetData(block);

  /* Αντιγραφή της εγγραφής από τη θέση slot του block */
  memcpy(entry, data + slot * sizeof(ISAM_ENTRY), sizeof(ISAM_ENTRY));
  return 0;
}
