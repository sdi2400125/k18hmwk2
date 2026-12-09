# ISAM Index Layer (`isam.h`) & Driver (`my_isam.c`)

## Επισκόπηση Interface (`isam.h`)

### Τύποι, Σταθερές και Δομές
* `ISAM_ErrorCode`: `ISAM_OK`, `ISAM_ERROR`, `ISAM_EOVAL`, `ISAM_EOF`
* `TYPE_OF_INDEX`: `ON_ID`, `ON_FNAME`, `ON_LNAME`, `ON_POSTCODE`, `ON_CITY`
* `ISAM_MAGIC`: `0x15A3F11E`
* `ISAM_BUFFERS_FOR_SORTING`: `50`
* `ISAM_INFO`: `type`, `magic`, `filename`, `attrLength`, `lastBlockID`, `numeric_id`, `firstIndexBlock`, `numIndexBlocks`, `isSorted`
* `ISAM_ENTRY`: `key[25]`, `blockID`

## Δομές Δεδομένων & Κατάσταση Ανοιχτών Αρχείων

### `ISAM_INFO`
Μεταδεδομένα του αρχείου ευρετηρίου ISAM:
* `type`: Τύπος πεδίου κλειδιού (`TYPE_OF_INDEX`).
* `magic`: Μαγικός αριθμός εγκυρότητας αρχείου (`ISAM_MAGIC`).
* `filename`: Όνομα αρχείου ευρετηρίου.
* `attrLength`: Μήκος κλειδιού σε bytes.
* `lastBlockID`: Τελευταίο block δεδομένων του ευρετηρίου.
* `numeric_id`: Μετρητής/θέση καταχωρήσεων στο τελευταίο block.
* `firstIndexBlock`: Πρώτο block του επιπέδου καταλόγου (`directory`).
* `numIndexBlocks`: Πλήθος blocks του επιπέδου καταλόγου (`directory`).
* `isSorted`: Ένδειξη αν οι καταχωρήσεις έχουν ταξινομηθεί (`true`/`false`).

### `ISAM_ENTRY`
Καταχώρηση του ευρετηρίου ISAM:
* `key[25]`: Τιμή κλειδιού εγγραφής.
* `blockID`: Αναγνωριστικό block στο αρχείο δεδομένων όπου βρίσκεται η εγγραφή.

### `OpenFile` & `open_files[BF_MAX_OPEN_FILES]`
Πίνακας καταστάσεων (`open_files`) μεγέθους `BF_MAX_OPEN_FILES` για τα ανοιχτά αρχεία ευρετηρίου, όπου κάθε στοιχείο `OpenFile` περιέχει:
* `is_open`: Αν η θέση του πίνακα αντιστοιχεί σε ανοιχτό αρχείο.
* `fileDesc`: Περιγραφέας ανοιχτού αρχείου από το επίπεδο `BF`.
* `info`: Δείκτης στα μεταδεδομένα `ISAM_INFO`.
* `metadata_block`: Δείκτης στο `BF_Block` των μεταδεδομένων.
* `current_block` & `current_position`: Τρέχουσα θέση block και καταχώρησης του iterator κατά τη σάρωση.
* `search_id[25]`: Τρέχουσα τιμή αναζήτησης του iterator.
* `iterator_active`: Αν υπάρχει ενεργή σάρωση σε εξέλιξη.
* `last_operation`: Τελευταίος τελεστής σύγκρισης (`1`: `==`, `2`: `<`, `3`: `>`).

### Συναρτήσεις API
* `ISAM_CreateIndex(const char *fileName, const char *attrName, const int attrLen)`: Δημιουργεί 
`<fileName>-<attrName>.isam` και αρχικοποιεί το πρώτο μπλοκ μεταδεδομένων.


* `ISAM_DestroyIndex(const char *IndexFileName)`: Διαγράφει το αρχείο ευρετηρίου εφόσον δεν υπάρχουν ενεργά
 ανοίγματα/λειτουργίες.


* `ISAM_OpenIndexFile(const char *IndexFileName, int *IndexFileDesc)`: Ανοίγει το αρχείο, ελέγχει τα 
μεταδεδομένα και επιστρέφει το `IndexFileDesc`.


* `ISAM_CloseIndexFile(int IndexFileDesc)`: Κλείνει το ανοιχτό αρχείο ευρετηρίου `IndexFileDesc`.


* `ISAM_InsertEntry(int IndexFileDesc, void *entryValue, void *entryBlockID)`: Εισάγει ζεύγος `(entryValue, 
entryBlockID)` στο τέλος του ευρετηρίου όσο δεν είναι ταξινομημένο.


* `ISAM_SortAscending(int IndexFileDesc)`: Ταξινομεί αύξουσα τις καταχωρήσεις, δημιουργεί το directory και 
θέτει `isSorted = true`.


* `ISAM_GetNextEntry(int IndexFileDesc, void *value, int operation, int *retBlokID)`: Επιστρέφει στο 
`retBlokID` το επόμενο `blockID` που ικανοποιεί τη σύγκριση με `value` (`1`: `==`, `2`: `<`, `3`: `>`), ή 
`ISAM_EOVAL` όταν τελειώσουν τα αποτελέσματα.


* `ISAM_PrintError(char *ErrorString)`: Εκτυπώνει περιγραφή σφάλματος στο `stderr`.


* `ISAM_Close()`: Απελευθερώνει τις βοηθητικές δομές του επιπέδου ISAM.


-----------------------------------------------------------------------------------------
# K18: Υλοποίηση Συστημάτων Βάσεων Δεδομένων

**Χειμερινό Εξάμηνο 2026 — Άσκηση 1: Διαχείριση Εγγραφών με Χρήση Μπλοκ σε Αρχείο Σωρού**

Η άσκηση ζητά την υλοποίηση ενός συνόλου συναρτήσεων (με πρόθεμα `HP_`) που
διαχειρίζονται αρχεία σωρού (heap files). Η υλοποίηση γίνεται **υποχρεωτικά** πάνω
από το επίπεδο διαχείρισης μπλοκ (`BF`), το οποίο δίνεται έτοιμο ως βιβλιοθήκη.

## Τι σας δίνεται

- `lib/libbf.so` και `include/bf.h` — το επίπεδο διαχείρισης μπλοκ
- `include/record.h` και `src/record.c` — η δομή `Record` και οι βοηθητικές
  `randomRecord`, `printRecord`
- `include/block_records.h` και `src/block_records.c` — η αντιγραφή εγγραφών
  σε/από ένα μπλοκ (`blockSetRecord`, `blockGetRecord`, `RECORDS_PER_BLOCK`)
- `examples/bf_main.c` — παράδειγμα χρήσης της βιβλιοθήκης `BF`
- `inputs/records.txt` — δείγμα αρχείου εισόδου
- `Makefile`

## Τι πρέπει να υλοποιήσετε

- `include/hp_file.h` — τη δομή `HP_info` (τα πρωτότυπα δίνονται έτοιμα)
- `src/hp_file.c` — τις 7 συναρτήσεις `HP_` στα σημεία που σημειώνονται με `TODO`
- `src/myheap.c` — τον driver: ανάγνωση του αρχείου εισόδου και κλήσεις των
  συναρτήσεων `HP_`

Προσέξτε ότι η `HP_info` **δεν** περνά ως παράμετρος στις συναρτήσεις του API.
Επομένως το επίπεδο `HP_` πρέπει να κρατάει μόνο του την κατάσταση που
χρειάζεται για κάθε ανοιχτό αρχείο.

## Δομή του project

- `include/` — τα αρχεία κεφαλίδας
- `src/` — η υλοποίηση και ο driver
- `examples/` — παράδειγμα χρήσης της libbf 
- `lib/` — η δοσμένη βιβλιοθήκη επιπέδου μπλοκ
- `inputs/` — τα αρχεία εισόδου
- `build/` — τα object files της μεταγλώττισης
- `bin/` — τα εκτελέσιμα
- `DBs/` — τα αρχεία βάσης που δημιουργούνται κατά την εκτέλεση

Οι κατάλογοι `build/`, `bin/` και `DBs/` δημιουργούνται αυτόματα από το `Makefile`,
εφόσον δεν υπάρχουν.

## Μεταγλώττιση

Για να μεταγλωττίσετε και τα δύο εκτελέσιμα:

```bash
make
```

Για ένα μόνο εκτελέσιμο:

```bash
make myheap    # δημιουργεί το ./bin/myheap
make bf        # δημιουργεί το ./bin/bf_main
```

## Εκτέλεση

Οι εντολές εκτελούνται **από τη ρίζα του project**, καθώς η βιβλιοθήκη
(`lib/libbf.so`) και τα αρχεία βάσης (`DBs/`) εντοπίζονται με relative paths:

```bash
./bin/myheap -i inputs/records.txt
./bin/bf_main
```

## Μορφή του αρχείου εισόδου

Κάθε γραμμή περιέχει μία εγγραφή, με τα πεδία χωρισμένα με κενά και στη σειρά
που έχουν στη δομή `Record`:

```
id firstname lastname postcode city
151 Dimitra Stasinou 12376 Ioannina
```

Το αρχείο σωρού δεν έχει πρωτεύον κλειδί, οπότε μπορούν να υπάρχουν
περισσότερες από μία εγγραφές με το ίδιο `id`.

## Καθαρισμός

```bash
make clean
```

Διαγράφονται τα εκτελέσιμα από το `bin/`, τα object files από το `build/` και τα
αρχεία βάσης από το `DBs/`. Οι ίδιοι οι κατάλογοι διατηρούνται.
