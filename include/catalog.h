#ifndef CATALOG_H

#define DBSH_SORT_BUFFERS 50

typedef enum {CAT_OK, CAT_ERROR, CAT_NOTFOUND, CAT_EXISTS} CAT_ErrorCode;
typedef enum { TYPE_INT = 0, TYPE_CHAR = 1, TYPE_FLOAT = 2} AttrType;

typedef struct {
 char relName[20]; // Όνομα πίνακα (μοναδικό) 
 char fileName[20]; // Όνομα αρχείου δεδομένων στον δίσκο 
 int recordSize; // Συνολικό μέγεθος εγγραφής σε bytes 
 int attrCount; // Πλήθος domains (στηλών) 
 int recordCount; // Τρέχον πλήθος εγγραφών 
 int blockCount; // Πλήθος μπλοκ δεδομένων 
 int isOrdered; // 0: αταξινόμητος, 1: ταξινομημένος 
 char orderedAttr[20]; // Όνομα domain ταξινόμησης (αν isOrdered = 1) 
 int indexCount; // Πλήθος ενεργών ευρετηρίων ISAM στον πίνακα 
} RelCatEntry;


typedef struct {
 char relName[20]; // Πίνακας στον οποίο ανήκει το domain
 char attrName[20]; // Όνομα domain 
 AttrType attrType; // Τύπος δεδομένων (INT ή CHAR ή FLOAT) 
 int attrLen; // Μέγεθος σε bytes (π.χ. 4 για INT, N για CHAR(N)) 
 int offset; // Μετατόπιση (σε bytes) από την αρχή της εγγραφής 
 int attrPos; // Θέση στήλης στον πίνακα (0, 1, 2, .) 
 int HasISAM; // 0: χωρίς ευρετήριο, 1: υπάρχει ISAM index 
} AttrCatEntry;


typedef struct {
 char indexFileName[20]; // π.χ. "customers-id.isam"
 char relName[20]; // Πίνακας στον οποίο αναφέρεται 
 char attrName[20]; // Domain δεικτοδότησης 
 AttrType attrType; // Τύπος κλειδιού 
 int attrLen; // Μήκος κλειδιού σε bytes 
 int isSorted; // 1: ταξινομημένο 2-επιπέδων ISAM 
 int blockCount; // Πλήθος μπλοκ του αρχείου .isam 
} IdxCatEntry;



CAT_ErrorCode CAT_Init(const char *dbDir);
// Η κλήση CAT_Init() αρχικοποιεί το directory της βάσης που θα χρησιμοποιηθεί. Αν οι πίνακες
// relations.tabl, rel-attribs.tabl και indx.tabl δεν υπάρχουν, η κλήση τους δημιουργεί
// μέσω libbf.so και καταχωρεί τον ίδιο τον εαυτό τους στον κατάλογο (bootstrapping). Αν τα
// παραπάνω αρχεία υπάρχουν ήδη, τα ανοίγει. Η κλήση CAT_Close() κλείνει τα αρχεία καταλόγου
// πριν από την BF_Close() και απελευθερώνει βοηθητικές δομές που μπορούν να έχουν
// χρησιμοποιηθεί για τα δεδομένα από τον κατάλογο στην κυρίως μνήμη (buffers) στην διάρκεια
// εκτέλεσης του dbsh.

CAT_ErrorCode CAT_RegisterTable(const RelCatEntry *relName, const AttrCatEntry *attrs, int attrCount);
 
// Ελέγχει αν το relName δεν υπάρχει ήδη, υπολογίζει/επικυρώνει τα offset και τα recordSize,
// και εισάγει τις εγγραφές σε relations.tabl και rel-attribs.tab. Αν το relName υπάρχει
// ήδη, η συνάρτησή επιστρέφει CAT_EXISTS.
CAT_ErrorCode CAT_DropTable(const char *relName);

// Αφαιρεί (ή μαρκάρει ως διαγραμμένες / συμπυκνώνει) την εγγραφή του πίνακα από το
// relations.tabl, όλα τα domains του από το rel-attribs.tabl και όλα τα ευρετήρια του
// από το indx.tabl. Η κλήση δεν μπορεί να διαγράψει στοιχεία του ίδιου του καταλόγου:
// relations, rel-atrribs, και indx,οπότε σε αυτή την περίπτωση επιστρέφει CAT_ERROR.
CAT_ErrorCode CAT_GetTableInfo(const char *relName, RelCatEntry *outRel);

// Ανακτά τα μεταδομένα ενός πίνακα relName από το relations.tabl ή επιστρεφει
// CAT_NOTFOUND αν δεν υπάρχει.
CAT_ErrorCode CAT_GetTableSchema(const char *relName, AttrCatEntry *outAttrs,
 int *outCount);

// Ανακτά όλα τα domains ενός πίνακα ταξινομημένα κατά attrPos.
CAT_ErrorCode CAT_GetAttrInfo(const char *relName, const char *attrName,
 AttrCatEntry *outAttr);

// Ανακτά τα μεταδομένα συγκεκριμένου domain. Αυτό είναι χρήσιμο για κάποιες λειτουργίες του
// dbsh όπως το selection, createindex, join, groupby κλπ.
CAT_ErrorCode CAT_UpdateTableStats(const char *relName, int recordCount,
 int blockCount, int isOrdered, const char *orderedAttr);

// Ενημερώνει τα στατιστικά (recordCount, blockCount) και την κατάσταση ταξινόμησης του
// πίνακα relName που βρίσκεται στο relations.tabl.
CAT_ErrorCode CAT_RegisterIndex(const IdxCatEntry *idx);

CAT_ErrorCode CAT_DropIndex(const char *relName, const char *attrName);
// Καταχωρεί ή διαγράφει ευρετήριο στο indx.tabl και ενημερώνει τα πεδία hasIndex sto relattribs.table και indexCount στο relations.tabl
// har /attrName, IdxCatEntry /outIdx

CAT_ErrorCode CAT_GetIndexInfo(const char *relName, const char *attrName,
 IdxCatEntry *outIdx);
// Ελέγχει αν υπάρχει ευρετήριο ISAM σε συγκεκριμένο domain . Αυτό είναι πιθανά χρήσιμο στην
// εκτέλεση επερωτήσεων για την επιλογή ή όχι ενός τύπου index-scan ή indexed-nested-loop-join

void CAT_Close();
#endif