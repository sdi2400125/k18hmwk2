#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "bf.h"
#include "block_records.h"
#include "hp_file.h"
#include "record.h"

/* Βοηθητικό macro: καλεί μια συνάρτηση του επιπέδου BF και, σε περίπτωση
   σφάλματος, εκτυπώνει την περιγραφή του και επιστρέφει HP_ERROR */
#define CALL_BF(call)         \
  {                           \
    BF_ErrorCode code = call; \
    if (code != BF_OK) {      \
      BF_PrintError(code);    \
      return HP_ERROR;        \
    }                         \
  }

static void cleanup(BF_Block **block, int filedesc, int type) {
  BF_ErrorCode err;
  if(type == 3) {
  err = BF_UnpinBlock(*block);
  if (err != BF_OK) {
    BF_PrintError(err);
    err = BF_CloseFile(filedesc);
    if (err != BF_OK) {
      BF_PrintError(err);
    }
    return;
  }
  }
  if (type >= 2) {
  BF_Block_Destroy(block);
  }
  err = BF_CloseFile(filedesc);
  if (err != BF_OK) {
    BF_PrintError(err);
  }
  return;
}

typedef struct {
    int fileDesc;
    HP_info *info;
    BF_Block *metadata_block;
    bool is_open;
    int current_block;
    int current_position;
    int search_id;
    bool iterator_active;
} OpenFile;
static OpenFile open_files[BF_MAX_OPEN_FILES] = {0};  /* πίνακας με τα metadata των ανοιχτών αρχείων σωρού */

HP_ErrorCode HP_CreateFile(const char *fileName) {
  /* TODO: δημιουργήστε το αρχείο, δεσμεύστε το πρώτο μπλοκ και αποθηκεύστε
     εκεί ένα στιγμιότυπο της HP_info */
  CALL_BF(BF_CreateFile(fileName));
  int filedesc;
  CALL_BF(BF_OpenFile(fileName, &filedesc));
  BF_Block *block;
  BF_Block_Init(&block);
  HP_info info = {0};  
  info.signature = HP_SIGNATURE;
  info.is_heap_file = true;
  info.count = 0;
  info.max_num_of_records = RECORDS_PER_BLOCK;;
  info.numeric_id = 0;
  info.top_slot = 0;  
  BF_ErrorCode err = BF_AllocateBlock(filedesc, block);
  if (err != BF_OK) {
    BF_PrintError(err);
    cleanup(&block, filedesc, 2);
    return HP_ERROR;
  }
  
  char *data = BF_Block_GetData(block);
  memcpy(data, &info, sizeof(HP_info));

  BF_Block_SetDirty(block);
  err = BF_UnpinBlock(block);
  if (err != BF_OK) {
    BF_PrintError(err);
    cleanup(&block, filedesc, 1);
    return HP_ERROR;
  }
  BF_Block_Destroy(&block);
  CALL_BF(BF_CloseFile(filedesc));
  return HP_OK;
}

HP_ErrorCode HP_OpenFile(const char *fileName, int *fileDesc) {

    // Βρίσκουμε διαθέσιμη θέση
    int i;
    for (i = 0; i < BF_MAX_OPEN_FILES; i++) {
        if (!open_files[i].is_open)
            break;
    }

    if (i == BF_MAX_OPEN_FILES)
        return HP_ERROR;

    CALL_BF(BF_OpenFile(fileName, fileDesc));

    BF_Block *block;
    BF_Block_Init(&block);

    BF_ErrorCode err = BF_GetBlock(*fileDesc, 0, block);

    if (err != BF_OK) {
        BF_PrintError(err);
        BF_Block_Destroy(&block);
        BF_CloseFile(*fileDesc);
        return HP_ERROR;
    }

    HP_info *info = (HP_info *)BF_Block_GetData(block);

    if (info->signature != HP_SIGNATURE || !info->is_heap_file) {
        err = BF_UnpinBlock(block);
        if (err != BF_OK) {
            BF_PrintError(err);
        }
        BF_Block_Destroy(&block);
        BF_CloseFile(*fileDesc);
        return HP_ERROR;
    }

    // Κρατάμε το block pinned!
    open_files[i].fileDesc = *fileDesc;
    open_files[i].info = info;
    open_files[i].metadata_block = block;
    open_files[i].is_open = true;
    open_files[i].current_block = 1;
    open_files[i].current_position = 0;
    open_files[i].search_id = 0;
    open_files[i].iterator_active = false;

    return HP_OK;
}

HP_ErrorCode HP_CloseFile(int fileDesc) {

    int i;

    for (i = 0; i < BF_MAX_OPEN_FILES; i++) {
        if (open_files[i].is_open &&
            open_files[i].fileDesc == fileDesc) {
            break;
        }
    }

    if (i == BF_MAX_OPEN_FILES)
        return HP_ERROR;

    BF_Block *block = open_files[i].metadata_block;

    BF_ErrorCode err = BF_UnpinBlock(block);

    if (err != BF_OK) {
        BF_PrintError(err);
        return HP_ERROR;
    }

    BF_Block_Destroy(&block);

   

    open_files[i].is_open = false;
    open_files[i].info = NULL;
    open_files[i].metadata_block = NULL;
    err = BF_CloseFile(fileDesc);

    if (err != BF_OK) {
        BF_PrintError(err);
        return HP_ERROR;
    }
    return HP_OK;
}

HP_ErrorCode HP_InsertEntry(int fileDesc, Record record, int *BlockID) {
  /* TODO: βρείτε ή δεσμεύστε το κατάλληλο μπλοκ και αντιγράψτε εκεί την
     εγγραφή με την blockSetRecord. Μην ξεχάσετε να ενημερώσετε τα
     μεταδεδομένα του αρχείου. */
  bool file_found = false;
  int i;
  BF_ErrorCode err;
  for(i = 0; i < BF_MAX_OPEN_FILES; i++) {
    if(open_files[i].is_open && open_files[i].fileDesc == fileDesc) {
      file_found = true;
      break;
    }
  }
  if (!file_found) {
    return HP_ERROR;
  }
  HP_info *info = open_files[i].info;
  if(!info->is_heap_file) {
    return HP_ERROR;
  }

  BF_Block *block_info = open_files[i].metadata_block;
  BF_Block *block;
  BF_Block_Init(&block);
  if(info->numeric_id == 0 || 
    info->top_slot == info->max_num_of_records) {
    err = BF_AllocateBlock(fileDesc, block);
    if(err != BF_OK) {
      BF_PrintError(err);
      BF_Block_Destroy(&block);
      return HP_ERROR;
    }

    int block_num;
    err = BF_GetBlockCounter(fileDesc, &block_num);
    if(err != BF_OK) {
      BF_PrintError(err);

      BF_ErrorCode cleanup_err = BF_UnpinBlock(block);
      if(cleanup_err == BF_OK) {
        BF_Block_Destroy(&block);
      } else {
        BF_PrintError(cleanup_err);
      }

      return HP_ERROR;
    }

    info->numeric_id = block_num - 1;
    info->top_slot = 0;
  } else {
    err = BF_GetBlock(fileDesc, info->numeric_id, block);
    if (err != BF_OK) {
      BF_PrintError(err);
      BF_Block_Destroy(&block);
      return HP_ERROR;
    }
  }

  int result = blockSetRecord(
    block,
    info->top_slot, 
    record);
  *BlockID = info->numeric_id;   /* το μπλοκ όπου γράφτηκε η εγγραφή */
  if (result != 0) {
    err = BF_UnpinBlock(block);
    if(err != BF_OK) {
      BF_PrintError(err);
    }
    BF_Block_Destroy(&block);
    return HP_ERROR;
  }
  err = BF_UnpinBlock(block);
  if(err != BF_OK) {
    BF_PrintError(err);
    return HP_ERROR;
  }
  BF_Block_Destroy(&block);
  info->top_slot++;
  info->count++;
  BF_Block_SetDirty(block_info);
  return HP_OK;
}

HP_ErrorCode HP_PrintAllEntries(int fileDesc, char *fieldName, void *value) {
  /* TODO: διατρέξτε τα μπλοκ του αρχείου και εκτυπώστε τις εγγραφές που στο
     πεδίο fieldName έχουν τιμή value. Αν value == NULL, εκτυπώστε τις όλες. */
  if(fieldName == NULL) {
    printf("Error: fieldName cannot be NULL\n");
    return HP_ERROR;
  }else if(strcmp(fieldName, "id") != 0 
        && strcmp(fieldName, "postcode") != 0 
        && strcmp(fieldName, "firstname") != 0 
        && strcmp(fieldName, "lastname") != 0 
        && strcmp(fieldName, "city") != 0) {
          printf("Error: Invalid field name\n");
          return HP_ERROR;
  }
  int slot;
  for(slot = 0; slot < BF_MAX_OPEN_FILES; slot++) {
    if(open_files[slot].is_open && open_files[slot].fileDesc == fileDesc) {
      break;
    }
  }
  if(slot == BF_MAX_OPEN_FILES) {
    return HP_ERROR;  // Δεν βρέθηκε το αρχείο στον πίνακα open_files
  }
  HP_info *info = open_files[slot].info;

  if(!info->is_heap_file) {
    return HP_ERROR;
  }

    int i = 1;
    while(info->numeric_id >= i) {
      BF_Block *block;
      BF_Block_Init(&block);
      BF_ErrorCode err = BF_GetBlock(fileDesc, i, block);
      if(err != BF_OK) {
        BF_PrintError(err);
        BF_Block_Destroy(&block);
        return HP_ERROR;
      }
      int top;
      if(info->numeric_id == i) {
        top = info->top_slot;
      } else {
        top = info->max_num_of_records;
      }
      int j;
      for(j = 0; j < top; j++) {
        Record record;
        if (blockGetRecord(block, j, &record) != 0) {
          break;  // Εκτος ορίων του block, σταματάμε την ανάγνωση
        }
        if(value == NULL || 
        (strcmp(fieldName, "id") == 0 && record.id == *(int *)value) ||
           (strcmp(fieldName, "firstname") == 0 && strcmp(record.firstname, (char *)value) == 0) ||
           (strcmp(fieldName, "lastname") == 0 && strcmp(record.lastname, (char *)value) == 0) ||
           (strcmp(fieldName, "postcode") == 0 && record.postcode == *(int *)value) ||
           (strcmp(fieldName, "city") == 0 && strcmp(record.city, (char *)value) == 0)) {
          printRecord(record);
        }
      }
      err = BF_UnpinBlock(block);
      if(err != BF_OK) {
        BF_PrintError(err);
        return HP_ERROR;
      }
      BF_Block_Destroy(&block);
      i++;
    }
    return HP_OK;
 
}

HP_ErrorCode HP_GetEntry(int fileDesc, int blockid, int position,
                         Record *record) {
  /* TODO: φέρτε το μπλοκ blockid και διαβάστε την εγγραφή της θέσης position
     με την blockGetRecord */
  int slot;
  for(slot = 0; slot < BF_MAX_OPEN_FILES; slot++) {
    if(open_files[slot].is_open && open_files[slot].fileDesc == fileDesc) {
      break;
    }
  }
  if(slot == BF_MAX_OPEN_FILES) {
    return HP_ERROR;
  }
  HP_info *info = open_files[slot].info;
  if(info == NULL || !info->is_heap_file) {
    return HP_ERROR;
  }
  if(blockid > info->numeric_id || blockid < 1) {
    return HP_ERROR;
  }
  int max_position;

  if(blockid == info->numeric_id)
    max_position = info->top_slot;
  else
    max_position = info->max_num_of_records;

  if(position < 0 || position >= max_position)
    return HP_ERROR;
  if(record == NULL)
    return HP_ERROR;
  BF_Block *block;
  BF_Block_Init(&block);
  BF_ErrorCode err = BF_GetBlock(fileDesc, blockid, block);
  if(err != BF_OK) {
    BF_PrintError(err);
    BF_Block_Destroy(&block);
    return HP_ERROR;
  }
  if(blockGetRecord(block, position, record) != 0) {
    err = BF_UnpinBlock(block);
    if(err != BF_OK) {
      BF_PrintError(err);
      return HP_ERROR;
    }  
    BF_Block_Destroy(&block);
    return HP_ERROR;
  }
  err = BF_UnpinBlock(block);
  if(err != BF_OK) {
    BF_PrintError(err);
    return HP_ERROR;
  }
  BF_Block_Destroy(&block);
  return HP_OK;
}

HP_ErrorCode HP_GetBlockRecords(int fileDesc, int blockid, Record *records, int *count) {
  int slot;
  for (slot = 0; slot < BF_MAX_OPEN_FILES; slot++) {
    if (open_files[slot].is_open && open_files[slot].fileDesc == fileDesc) {
      break;
    }
  }
  if (slot == BF_MAX_OPEN_FILES || records == NULL || count == NULL || blockid < 1) {
    return HP_ERROR;
  }
  HP_info *info = open_files[slot].info;
  if (blockid > info->numeric_id) {
    return HP_EOF;   /* δεν υπάρχει τέτοιο μπλοκ εγγραφών */
  }

  /* Το τελευταίο μπλοκ έχει top_slot εγγραφές, τα υπόλοιπα είναι γεμάτα */
  int n = (blockid == info->numeric_id) ? info->top_slot : info->max_num_of_records;

  BF_Block *block;
  BF_Block_Init(&block);
  BF_ErrorCode err = BF_GetBlock(fileDesc, blockid, block);
  if (err != BF_OK) {
    BF_PrintError(err);
    BF_Block_Destroy(&block);
    return HP_ERROR;
  }
  HP_ErrorCode result = HP_OK;
  for (int j = 0; j < n; j++) {
    if (blockGetRecord(block, j, &records[j]) != 0) {
      result = HP_ERROR;
      break;
    }
  }
  *count = (result == HP_OK) ? n : 0;

  err = BF_UnpinBlock(block);
  if (err != BF_OK) {
    BF_PrintError(err);
    result = HP_ERROR;
  }
  BF_Block_Destroy(&block);
  return result;
}

HP_ErrorCode HP_GetNextRecordWithID(int fileDesc, Record *record, void *value) {
  /* TODO: υλοποιήστε τον iterator. Η κατάσταση του (πού σταμάτησε η
     προηγούμενη κλήση) πρέπει να επιβιώνει ανάμεσα στις κλήσεις. */
  int slot;
  for(slot = 0; slot < BF_MAX_OPEN_FILES; slot++) {
    if(open_files[slot].is_open && open_files[slot].fileDesc == fileDesc) {
      break;
    }
  }
  if(slot == BF_MAX_OPEN_FILES) {
    return HP_ERROR;
  }
  HP_info *info = open_files[slot].info;
  if(info == NULL || !info->is_heap_file) {
    return HP_ERROR;
  }
  if(record == NULL || value == NULL) {
    return HP_ERROR;
  }
  if(open_files[slot].iterator_active == false || open_files[slot].search_id != *(int *)value) {
    open_files[slot].current_block = 1;
    open_files[slot].current_position = 0;
    open_files[slot].search_id = *(int *)value;
    open_files[slot].iterator_active = true;
  }
  while(open_files[slot].current_block <= info->numeric_id) {
    BF_Block *block;
    BF_Block_Init(&block);
    BF_ErrorCode err = BF_GetBlock(fileDesc, open_files[slot].current_block, block);
    if(err != BF_OK) {
      BF_PrintError(err);
      BF_Block_Destroy(&block);
      return HP_ERROR;
    }
    int max_position;
    if(open_files[slot].current_block == info->numeric_id)
      max_position = info->top_slot;
    else
      max_position = info->max_num_of_records;

    while(open_files[slot].current_position < max_position) {
      Record temp_record;
      if(blockGetRecord(block, open_files[slot].current_position, &temp_record) != 0) {
        err = BF_UnpinBlock(block);
        if(err != BF_OK) {
          BF_PrintError(err);
          return HP_ERROR;
        }  
        BF_Block_Destroy(&block);
        return HP_ERROR;
      }
      if(temp_record.id == open_files[slot].search_id) {
        *record = temp_record;
        open_files[slot].current_position++;
        err = BF_UnpinBlock(block);
        if(err != BF_OK) {
          BF_PrintError(err);
          return HP_ERROR;
        }  
        BF_Block_Destroy(&block);
        return HP_OK;
      }
      open_files[slot].current_position++;
    }
    err = BF_UnpinBlock(block);
    if(err != BF_OK) {
      BF_PrintError(err);
      return HP_ERROR;
    }  
    BF_Block_Destroy(&block);
    open_files[slot].current_block++;
    open_files[slot].current_position = 0;
  }
  open_files[slot].iterator_active = false;
  return HP_EOF;
}