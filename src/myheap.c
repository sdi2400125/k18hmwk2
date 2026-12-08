#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bf.h"
#include "block_records.h"
#include "hp_file.h"
#include "record.h"

/* Τα αρχεία βάσης δημιουργούνται στον κατάλογο DBs/ του project */
#define DB_FILE "DBs/myheap.db"

/* Μέγιστο μήκος γραμμής του αρχείου εισόδου */
#define LINE_SIZE 256

/*
 * O driver της ασκησης.
 *
 * Το εκτελέσιμο πρέπει να διαβάζει τις εγγραφές που αποθηκεύει από ένα αρχείο
 * κειμένου, το οποίο υποδεικνύεται με τη σημαία -i:
 *
 *     ./bin/myheap -i inputs/records.txt
 *
 * Κάθε γραμμή του αρχείου περιέχει μία εγγραφή, με τα πεδία χωρισμένα με κενά
 * και στη σειρά που έχουν στη δομή Record:
 *
 *     id firstname lastname postcode city
 *     151 Dimitra Stasinou 12376 Ioannina
 *
 * Ο driver θα πρέπει να δημιουργεί το αρχείο σωρού, να εισάγει σε αυτό τις
 * εγγραφές του αρχείου εισόδου, και να επιδεικνύει τη λειτουργία των
 * συναρτήσεων του API.
 */

/* Αν μια κλήση HP αποτύχει, τυπώνουμε μήνυμα και τερματίζουμε. Στον driver
   (σε αντίθεση με τις HP_*) μπορούμε να κάνουμε exit. */
#define HP_OR_DIE(call)                                       \
  {                                                           \
    HP_ErrorCode code = call;                                 \
    if (code != HP_OK) {                                      \
      fprintf(stderr, "Σφάλμα HP στη γραμμή %d: %s\n",        \
              __LINE__, #call);                               \
      exit(EXIT_FAILURE);                                     \
    }                                                         \
  }

static void printUsage(const char *prog) {
  fprintf(stderr, "Χρήση: %s -i <αρχείο_εισόδου>\n", prog);
}

/* Διαβάζει το όρισμα -i. Επιστρέφει το όνομα του αρχείου ή NULL αν τα
   ορίσματα δεν είναι σωστά. */
static const char *parseArgs(int argc, char *argv[]) {
  if (argc != 3 || strcmp(argv[1], "-i") != 0)
    return NULL;
  return argv[2];
}

/* Διαβάζει μία γραμμή και την μετατρέπει σε Record. Επιστρέφει 1 αν η γραμμή
   ήταν έγκυρη εγγραφή, 0 αλλιώς (π.χ. κενή ή λάθος μορφή). Τα πλάτη στο
   sscanf είναι ένα λιγότερο από το μέγεθος του πίνακα, για το '\0'. */
static int parseRecord(const char *line, Record *record) {
  Record r;
  memset(&r, 0, sizeof(Record));
  int n = sscanf(line, "%d %24s %19s %d %19s", &r.id, r.firstname, r.lastname,
                 &r.postcode, r.city);
  if (n != 5)
    return 0;
  *record = r;
  return 1;
}

/* Εισάγει όλες τις εγγραφές του αρχείου εισόδου στο αρχείο σωρού.
   Επιστρέφει το πλήθος των εγγραφών που εισήχθησαν. */
static int insertFromFile(int fileDesc, const char *inputName) {
  FILE *in = fopen(inputName, "r");
  if (in == NULL) {
    perror(inputName);
    return -1;
  }

  char line[LINE_SIZE];
  int lineNo = 0;
  int inserted = 0;

  while (fgets(line, sizeof(line), in) != NULL) {
    lineNo++;
    Record record;
    if (!parseRecord(line, &record)) {
      fprintf(stderr, "Παράλειψη γραμμής %d (μη έγκυρη εγγραφή)\n", lineNo);
      continue;
    }
    int *blockid;
    HP_OR_DIE(HP_InsertEntry(fileDesc, record, blockid));
    inserted++;
  }

  fclose(in);
  return inserted;
}

/* Τυπώνει όλες τις εγγραφές με το δοσμένο id, χρησιμοποιώντας τον iterator
   της HP_GetNextRecordWithID μέχρι να επιστραφεί HP_EOF. */
static void printAllWithId(int fileDesc, int id) {
  printf("\n-- HP_GetNextRecordWithID, id = %d --\n", id);
  Record record;
  int found = 0;
  while (1) {
    HP_ErrorCode code = HP_GetNextRecordWithID(fileDesc, &record, &id);
    if (code == HP_EOF)
      break;
    if (code != HP_OK) {
      fprintf(stderr, "Σφάλμα στην HP_GetNextRecordWithID\n");
      exit(EXIT_FAILURE);
    }
    printRecord(record);
    found++;
  }
  printf("Βρέθηκαν %d εγγραφές (τέλος: HP_EOF)\n", found);
}

/* Διαβάζει με την HP_GetEntry μία εγγραφή που ΥΠΑΡΧΕΙ και την τυπώνει. */
static void printEntry(int fileDesc, int blockId, int position) {
  Record record;
  HP_OR_DIE(HP_GetEntry(fileDesc, blockId, position, &record));
  printf("Block %d, θέση %d: ", blockId, position);
  printRecord(record);
}

/* Καλεί την HP_GetEntry για θέση που ΔΕΝ περιέχει εγγραφή και ελέγχει ότι
   επιστρέφεται HP_ERROR. Σε διαφορετική περίπτωση τερματίζει το πρόγραμμα. */
static void expectNoEntry(int fileDesc, int blockId, int position) {
  Record record;
  HP_ErrorCode code = HP_GetEntry(fileDesc, blockId, position, &record);
  if (code != HP_ERROR) {
    fprintf(stderr, "Απροσδόκητη επιτυχία στο block %d, θέση %d\n", blockId,
            position);
    exit(EXIT_FAILURE);
  }
  printf("Block %d, θέση %d (δεν υπάρχει εγγραφή): HP_ERROR, όπως αναμενόταν\n",
         blockId, position);
}

/* Επιδεικνύει την HP_GetEntry για οποιοδήποτε πλήθος εγγραφών n. Οι θέσεις
   υπολογίζονται από το n και το RECORDS_PER_BLOCK. Το block 0 περιέχει
   μεταδεδομένα, άρα οι εγγραφές ξεκινούν από το block 1 και οι θέσεις
   αριθμούνται από το 0. */
static void demoGetEntry(int fileDesc, int n) {
  printf("\n-- HP_GetEntry --\n");

  if (n == 0) {
    /* Άδειο αρχείο: δεν υπάρχει καμία εγγραφή */
    expectNoEntry(fileDesc, 1, 0);
    return;
  }

  int lastBlock = (n - 1) / RECORDS_PER_BLOCK + 1;
  int inLast = n - (lastBlock - 1) * RECORDS_PER_BLOCK; /* εγγραφές στο τελευταίο block */

  /* Η πρώτη και η τελευταία εγγραφή του αρχείου */
  printEntry(fileDesc, 1, 0);
  printEntry(fileDesc, lastBlock, inLast - 1);

  /* Η πρώτη θέση που δεν περιέχει εγγραφή: ελεύθερη θέση του τελευταίου
     block, ή θέση 0 του επόμενου block αν το τελευταίο είναι γεμάτο */
  if (inLast < RECORDS_PER_BLOCK)
    expectNoEntry(fileDesc, lastBlock, inLast);
  else
    expectNoEntry(fileDesc, lastBlock + 1, 0);

  /* Θέση εκτός χωρητικότητας του block */
  expectNoEntry(fileDesc, 1, RECORDS_PER_BLOCK);
}

int main(int argc, char *argv[]) {
  const char *inputName = parseArgs(argc, argv);
  if (inputName == NULL) {
    printUsage(argv[0]);
    return EXIT_FAILURE;
  }

  /* Αν υπάρχει αρχείο από προηγούμενη εκτέλεση, το σβήνουμε. Η HP_CreateFile
     (σωστά) αποτυγχάνει όταν το αρχείο υπάρχει ήδη. */
  remove(DB_FILE);

  /* Το επίπεδο BF αρχικοποιείται μία φορά για όλο το πρόγραμμα */
  BF_ErrorCode bfCode = BF_Init(LRU);
  if (bfCode != BF_OK) {
    BF_PrintError(bfCode);
    return EXIT_FAILURE;
  }

  /* Δημιουργία και άνοιγμα του αρχείου σωρού */
  int fileDesc;
  HP_OR_DIE(HP_CreateFile(DB_FILE));
  HP_OR_DIE(HP_OpenFile(DB_FILE, &fileDesc));

  /* Εισαγωγή των εγγραφών του αρχείου εισόδου */
  int inserted = insertFromFile(fileDesc, inputName);
  if (inserted < 0) {
    HP_CloseFile(fileDesc);
    BF_Close();
    return EXIT_FAILURE;
  }
  printf("Εισήχθησαν %d εγγραφές από το %s\n", inserted, inputName);

  /* HP_PrintAllEntries: όλες οι εγγραφές (value == NULL) */
  printf("\n-- HP_PrintAllEntries, όλες οι εγγραφές --\n");
  HP_OR_DIE(HP_PrintAllEntries(fileDesc, "id", NULL));

  /* HP_PrintAllEntries με κριτήριο: ακέραιο πεδίο (id) */
  int searchId = 203;
  printf("\n-- HP_PrintAllEntries, id = %d --\n", searchId);
  HP_OR_DIE(HP_PrintAllEntries(fileDesc, "id", &searchId));

  /* HP_PrintAllEntries με κριτήριο: πεδίο συμβολοσειράς (city) */
  char searchCity[] = "Athina";
  printf("\n-- HP_PrintAllEntries, city = %s --\n", searchCity);
  HP_OR_DIE(HP_PrintAllEntries(fileDesc, "city", searchCity));

  /* HP_GetEntry: εγγραφές με συγκεκριμένο (block, θέση), υπολογισμένες από
     το πλήθος των εγγραφών που εισήχθησαν */
  demoGetEntry(fileDesc, inserted);

  /* HP_GetNextRecordWithID: iterator. Στο δείγμα εισόδου το id 151 υπάρχει 3
     φορές και το id 405 δύο φορές. Το 999 δεν υπάρχει καθόλου. Για άλλο
     αρχείο εισόδου τα πλήθη που τυπώνονται θα είναι διαφορετικά. */
  printAllWithId(fileDesc, 151);
  printAllWithId(fileDesc, 405);
  printAllWithId(fileDesc, 999);

  /* Κλείσιμο και ξανάνοιγμα: επιβεβαιώνει ότι τα μεταδεδομένα και οι
     εγγραφές έχουν γραφτεί στον δίσκο. */
  HP_OR_DIE(HP_CloseFile(fileDesc));
  HP_OR_DIE(HP_OpenFile(DB_FILE, &fileDesc));
  printf("\n== Μετά από κλείσιμο και ξανάνοιγμα του αρχείου ==\n");
  printAllWithId(fileDesc, 203);

  HP_OR_DIE(HP_CloseFile(fileDesc));
  BF_Close();
  return EXIT_SUCCESS;
}
