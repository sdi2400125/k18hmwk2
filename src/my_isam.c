/*
 * Ο driver της Άσκησης 2 (εκτελέσιμο ./bin/myisam).
 *
 * 1. Δημιουργία σχέσης και ευρετηρίου από αρχείο εισόδου:
 *        ./bin/myisam -i inputfile.txt -r relation [-d n]
 *    Φτιάχνει τον σωρό "relation" με τις HP_ και το ευρετήριο "relation-<attr>.isam"
 *    με τις ISAM_, και στο τέλος ταξινομεί το ευρετήριο.
 *
 * 2. Ευρετήριο πάνω σε σχέση που υπάρχει ήδη (χωρίς -i):
 *        ./bin/myisam -r relation [-d n]
 *
 * 3. Αναζήτηση:
 *        ./bin/myisam -r relation -x relation-<attr>.isam [-o op] -v value [-y]
 *    Χωρίς -x η αναζήτηση γίνεται σειριακά στον σωρό (το domain δίνεται με -d).
 *
 * -d: 0 = id (default), 1 = firstname, 2 = lastname, 3 = postcode, 4 = city
 * -o: 1 = EQUAL (default), 2 = LESS THAN, 3 = GREATER THAN
 * -y: τυπώνεται μόνο το πλήθος των εγγραφών, όχι οι εγγραφές
 *
 * Στο τέλος κάθε εκτέλεσης τυπώνεται το ">> Total I/Os: N", δηλαδή πόσες φορές
 * έγινε BF_GetBlock ή BF_AllocateBlock σε όλα τα επίπεδα (δες io_counter.h).
 */
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "bf.h"
#include "block_records.h"
#include "hp_file.h"
#include "io_counter.h"
#include "isam.h"
#include "record.h"

#define LINE_SIZE 512
#define MAX_KEY 25                       /* το μεγαλύτερο κλειδί: firstname */
#define MAX_NAME 128                     /* όσο το ISAM_INFO.filename */
#define FIELD_SIZE(field) ((int)sizeof(((Record *)0)->field))

/* Τα 5 domains της εγγραφής, με τη σειρά του -d */
typedef struct {
    const char *name;
    int len;                             /* attrLen του ευρετηρίου */
    bool is_int;
    size_t offset;                       /* θέση του πεδίου μέσα στο Record */
} Domain;

static const Domain DOMAINS[] = {
    {"id",        FIELD_SIZE(id),        true,  offsetof(Record, id)},
    {"firstname", FIELD_SIZE(firstname), false, offsetof(Record, firstname)},
    {"lastname",  FIELD_SIZE(lastname),  false, offsetof(Record, lastname)},
    {"postcode",  FIELD_SIZE(postcode),  true,  offsetof(Record, postcode)},
    {"city",      FIELD_SIZE(city),      false, offsetof(Record, city)},
};
#define NUM_DOMAINS ((int)(sizeof(DOMAINS) / sizeof(DOMAINS[0])))

/* Τα ορίσματα της γραμμής εντολής */
typedef struct {
    const char *input;                   /* -i */
    const char *rel;                     /* -r */
    const char *index;                   /* -x */
    const char *value;                   /* -v */
    int domain;                          /* -d, -1 αν δεν δόθηκε */
    int op;                              /* -o, -1 αν δεν δόθηκε */
    bool count_only;                     /* -y */
} Options;

static void usage(const char *prog) {
    fprintf(stderr,
            "Χρήση:\n"
            "  %s -i <αρχείο_εισόδου> -r <σχέση> [-d <domain>]\n"
            "      δημιουργία σχέσης και ευρετηρίου <σχέση>-<attr>.isam\n"
            "  %s -r <σχέση> [-d <domain>]\n"
            "      ευρετήριο πάνω σε σχέση που υπάρχει ήδη\n"
            "  %s -r <σχέση> -x <ευρετήριο.isam> [-o <op>] -v <τιμή> [-y]\n"
            "      αναζήτηση μέσω ευρετηρίου\n"
            "  %s -r <σχέση> [-d <domain>] [-o <op>] -v <τιμή> [-y]\n"
            "      σειριακή αναζήτηση στον σωρό\n"
            "  domain: 0=id (default), 1=firstname, 2=lastname, 3=postcode, 4=city\n"
            "  op:     1=EQUAL (default), 2=LESS THAN, 3=GREATER THAN\n"
            "  -y:     τυπώνει μόνο το πλήθος των εγγραφών\n",
            prog, prog, prog, prog);
}

/* Μετατρέπει ολόκληρο το text σε int. Επιστρέφει false αν δεν είναι έγκυρος αριθμός. */
static bool parse_int(const char *text, int *out) {
    char *end = NULL;
    errno = 0;
    long v = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || v < INT_MIN || v > INT_MAX)
        return false;
    *out = (int)v;
    return true;
}

static bool parse_args(int argc, char *argv[], Options *opt) {
    *opt = (Options){ .domain = -1, .op = -1 };
    int c;
    while ((c = getopt(argc, argv, "i:r:d:x:o:v:y")) != -1) {
        switch (c) {
            case 'i': opt->input = optarg; break;
            case 'r': opt->rel = optarg; break;
            case 'x': opt->index = optarg; break;
            case 'v': opt->value = optarg; break;
            case 'y': opt->count_only = true; break;
            case 'd':
                if (!parse_int(optarg, &opt->domain) || opt->domain < 0 || opt->domain >= NUM_DOMAINS) {
                    fprintf(stderr, "Το -d πρέπει να είναι από 0 έως 4\n");
                    return false;
                }
                break;
            case 'o':
                if (!parse_int(optarg, &opt->op) || opt->op < 1 || opt->op > 3) {
                    fprintf(stderr, "Το -o πρέπει να είναι 1, 2 ή 3\n");
                    return false;
                }
                break;
            default:
                return false;            /* το getopt έχει ήδη τυπώσει το λάθος */
        }
    }
    if (optind < argc) {
        fprintf(stderr, "Περιττό όρισμα: %s\n", argv[optind]);
        return false;
    }
    if (opt->rel == NULL) {
        fprintf(stderr, "Λείπει το -r <σχέση>\n");
        return false;
    }
    bool search_flags = opt->index != NULL || opt->op != -1 || opt->count_only;
    if (opt->input != NULL && (search_flags || opt->value != NULL)) {
        fprintf(stderr, "Το -i δεν συνδυάζεται με τα -x, -o, -v, -y\n");
        return false;
    }
    if (opt->input == NULL && search_flags && opt->value == NULL) {
        fprintf(stderr, "Η αναζήτηση χρειάζεται τιμή με -v\n");
        return false;
    }
    return true;
}

/* Το όνομα του ευρετηρίου, όπως το φτιάχνει η ISAM_CreateIndex */
static bool index_name(const char *rel, const Domain *d, char *out) {
    int n = snprintf(out, MAX_NAME, "%s-%s.isam", rel, d->name);
    if (n < 0 || n >= MAX_NAME) {
        fprintf(stderr, "Το όνομα της σχέσης είναι πολύ μεγάλο\n");
        return false;
    }
    return true;
}

/* Βρίσκει το domain από όνομα της μορφής <σχέση>-<attr>.isam. Επιστρέφει -1 αν δεν ταιριάζει. */
static int domain_from_index_name(const char *name) {
    const char *suffix = ".isam";
    size_t n = strlen(name), s = strlen(suffix);
    if (n <= s || strcmp(name + n - s, suffix) != 0)
        return -1;
    const char *end = name + n - s;      /* εκεί που αρχίζει το ".isam" */
    const char *dash = NULL;
    for (const char *p = name; p < end; p++)
        if (*p == '-') dash = p;         /* η σχέση μπορεί να έχει και αυτή '-' */
    if (dash == NULL)
        return -1;
    size_t len = (size_t)(end - (dash + 1));
    for (int d = 0; d < NUM_DOMAINS; d++)
        if (strlen(DOMAINS[d].name) == len && strncmp(dash + 1, DOMAINS[d].name, len) == 0)
            return d;
    return -1;
}

/* Δείκτης στο πεδίο-κλειδί μιας εγγραφής */
static char *record_key(Record *rec, const Domain *d) {
    return (char *)rec + d->offset;
}

/* Η τιμή του -v ως κλειδί attrLen bytes, με μηδενικά στο τέλος όπως στις εγγραφές */
static bool parse_value(const Domain *d, const char *text, char out[MAX_KEY]) {
    memset(out, 0, MAX_KEY);
    if (d->is_int) {
        int v;
        if (!parse_int(text, &v))
            return false;
        memcpy(out, &v, sizeof(int));
        return true;
    }
    size_t n = strlen(text);
    if (n == 0 || n >= (size_t)d->len)  /* χρειάζεται χώρος και για το '\0' */
        return false;
    memcpy(out, text, n);
    return true;
}

/* Ίδια σύγκριση με αυτή του ευρετηρίου: αριθμητική ή strncmp σε attrLen bytes */
static int compare_key(const Domain *d, const char *key, const char *value) {
    if (d->is_int) {
        int a, b;
        memcpy(&a, key, sizeof(int));
        memcpy(&b, value, sizeof(int));
        return (a > b) - (a < b);
    }
    return strncmp(key, value, (size_t)d->len);
}

static bool satisfies(int cmp, int op) {
    return (op == 1 && cmp == 0) || (op == 2 && cmp < 0) || (op == 3 && cmp > 0);
}

/* Μία γραμμή "id firstname lastname postcode city". Τα πλάτη αφήνουν χώρο για το '\0'. */
static bool parse_record_line(const char *line, Record *rec) {
    memset(rec, 0, sizeof(Record));
    return sscanf(line, "%d %24s %19s %d %19s",
                  &rec->id, rec->firstname, rec->lastname, &rec->postcode, rec->city) == 5;
}

/* Ταξινομεί το ευρετήριο και τυπώνει τους μετρητές της ταξινόμησης */
static bool sort_and_report(int ix, const char *idx) {
    long long before = IO_GetCount();
    if (ISAM_SortAscending(ix) != ISAM_OK) {
        ISAM_PrintError("ISAM_SortAscending");
        return false;
    }
    long long measured = IO_GetCount() - before;

    ISAM_SortStats s;
    ISAM_GetSortStats(&s);
    printf("Ταξινόμηση του %s με B = %d buffers:\n", idx, ISAM_BUFFERS_FOR_SORTING);
    printf("  αρχικά runs: %d, περάσματα συγχώνευσης: %d, συγχωνεύσεις: %d\n",
           s.initial_runs, s.merge_passes, s.merges);
    printf("  I/Os ταξινόμησης: εκτίμηση %lld, μετρημένα %lld (μαζί με το 2ο επίπεδο)\n",
           s.estimated_ios, measured);
    return true;
}

/* Δημιουργεί και ανοίγει ένα νέο ευρετήριο για το domain d της σχέσης rel */
static bool create_index(const char *rel, const Domain *d, const char *idx, int *ix) {
    if (ISAM_CreateIndex(rel, d->name, d->len) != ISAM_OK) {
        ISAM_PrintError("ISAM_CreateIndex");
        return false;
    }
    int fd;
    if (ISAM_OpenIndexFile(idx, &fd) != ISAM_OK) {
        ISAM_PrintError("ISAM_OpenIndexFile");
        return false;
    }
    *ix = fd;                            /* μόνο αν άνοιξε, ώστε να μην το κλείσουμε κατά λάθος */
    return true;
}

/* Κλείνει όσα αρχεία άνοιξαν (-1: δεν άνοιξε). Επιστρέφει false αν κάποιο δεν έκλεισε. */
static bool close_files(int hp, int ix) {
    bool ok = true;
    if (ix >= 0 && ISAM_CloseIndexFile(ix) != ISAM_OK) {
        ISAM_PrintError("ISAM_CloseIndexFile");
        ok = false;
    }
    if (hp >= 0 && HP_CloseFile(hp) != HP_OK) {
        fprintf(stderr, "Σφάλμα στην HP_CloseFile\n");
        ok = false;
    }
    return ok;
}

/* Λειτουργία 1: -i input -r rel [-d n] */
static bool build_from_input(const Options *opt) {
    const Domain *d = &DOMAINS[opt->domain < 0 ? 0 : opt->domain];
    char idx[MAX_NAME];
    if (!index_name(opt->rel, d, idx))
        return false;

    /* Ανοίγουμε πρώτα την είσοδο, ώστε ένα λάθος όνομα να μη σβήσει την παλιά σχέση */
    FILE *in = fopen(opt->input, "r");
    if (in == NULL) {
        perror(opt->input);
        return false;
    }

    /* Η σχέση φτιάχνεται από την αρχή, οπότε τα παλιά της ευρετήρια δεν ισχύουν πια */
    remove(opt->rel);
    for (int k = 0; k < NUM_DOMAINS; k++) {
        char old[MAX_NAME];
        if (index_name(opt->rel, &DOMAINS[k], old))
            remove(old);
    }

    int hp = -1, ix = -1, fd;
    bool ok = true;
    if (HP_CreateFile(opt->rel) != HP_OK || HP_OpenFile(opt->rel, &fd) != HP_OK) {
        fprintf(stderr, "Δεν δημιουργήθηκε η σχέση %s\n", opt->rel);
        ok = false;
    } else {
        hp = fd;
    }
    if (ok)
        ok = create_index(opt->rel, d, idx, &ix);

    char line[LINE_SIZE];
    int line_no = 0, inserted = 0;
    while (ok && fgets(line, sizeof(line), in) != NULL) {
        line_no++;
        Record rec;
        if (line[0] == '\n' || line[0] == '\r' || line[0] == '#')
            continue;
        if (!parse_record_line(line, &rec)) {
            fprintf(stderr, "Παράλειψη γραμμής %d (μη έγκυρη εγγραφή)\n", line_no);
            continue;
        }
        int block_id;
        if (HP_InsertEntry(hp, rec, &block_id) != HP_OK) {
            fprintf(stderr, "Σφάλμα στην HP_InsertEntry (γραμμή %d)\n", line_no);
            ok = false;
        } else if (ISAM_InsertEntry(ix, record_key(&rec, d), &block_id) != ISAM_OK) {
            ISAM_PrintError("ISAM_InsertEntry");
            ok = false;
        } else {
            inserted++;
        }
    }
    fclose(in);

    if (ok) {
        printf("Εισήχθησαν %d εγγραφές στη σχέση %s\n", inserted, opt->rel);
        ok = sort_and_report(ix, idx);
    }
    return close_files(hp, ix) && ok;
}

/* Λειτουργία 2: -r rel [-d n], ευρετήριο πάνω σε υπάρχοντα σωρό */
static bool build_index_on_relation(const Options *opt) {
    const Domain *d = &DOMAINS[opt->domain < 0 ? 0 : opt->domain];
    char idx[MAX_NAME];
    if (!index_name(opt->rel, d, idx))
        return false;

    int hp = -1, ix = -1;
    if (HP_OpenFile(opt->rel, &hp) != HP_OK) {
        fprintf(stderr, "Η σχέση %s δεν υπάρχει (δημιούργησέ τη με -i)\n", opt->rel);
        return false;
    }

    bool ok = true;
    if (access(idx, F_OK) == 0) {
        printf("Το %s υπάρχει ήδη και ξαναχτίζεται\n", idx);
        if (ISAM_DestroyIndex(idx) != ISAM_OK) {
            ISAM_PrintError("ISAM_DestroyIndex");
            ok = false;
        }
    }
    if (ok)
        ok = create_index(opt->rel, d, idx, &ix);

    /* Σαρώνουμε τον σωρό ανά μπλοκ: το blockID κάθε εγγραφής είναι το μπλοκ όπου βρίσκεται */
    int inserted = 0;
    Record recs[RECORDS_PER_BLOCK];
    for (int b = 1; ok; b++) {
        int n;
        HP_ErrorCode code = HP_GetBlockRecords(hp, b, recs, &n);
        if (code == HP_EOF)
            break;
        if (code != HP_OK) {
            fprintf(stderr, "Σφάλμα στην ανάγνωση του μπλοκ %d της σχέσης\n", b);
            ok = false;
            break;
        }
        for (int j = 0; j < n && ok; j++) {
            if (ISAM_InsertEntry(ix, record_key(&recs[j], d), &b) != ISAM_OK) {
                ISAM_PrintError("ISAM_InsertEntry");
                ok = false;
            } else {
                inserted++;
            }
        }
    }

    if (ok) {
        printf("Το ευρετήριο %s πήρε %d εγγραφές από τη σχέση %s\n", idx, inserted, opt->rel);
        ok = sort_and_report(ix, idx);
    }
    return close_files(hp, ix) && ok;
}

/* Ελέγχει όλες τις εγγραφές ενός μπλοκ του σωρού και τυπώνει όσες ικανοποιούν τη συνθήκη */
static bool scan_block(int hp, int block_id, const Domain *d, const char *value, int op,
                       bool count_only, long *matches) {
    Record recs[RECORDS_PER_BLOCK];
    int n;
    if (HP_GetBlockRecords(hp, block_id, recs, &n) != HP_OK) {
        fprintf(stderr, "Σφάλμα στην ανάγνωση του μπλοκ %d της σχέσης\n", block_id);
        return false;
    }
    for (int j = 0; j < n; j++) {
        if (satisfies(compare_key(d, record_key(&recs[j], d), value), op)) {
            (*matches)++;
            if (!count_only)
                printRecord(recs[j]);
        }
    }
    return true;
}

/* Λειτουργία 3: αναζήτηση, μέσω ευρετηρίου (-x) ή σειριακά */
static bool search(const Options *opt) {
    int dom;
    if (opt->index != NULL) {
        dom = domain_from_index_name(opt->index);
        if (dom < 0) {
            fprintf(stderr, "Το ευρετήριο πρέπει να λέγεται <σχέση>-<attr>.isam\n");
            return false;
        }
        if (opt->domain >= 0 && opt->domain != dom) {
            fprintf(stderr, "Το -d δεν συμφωνεί με το domain του ευρετηρίου %s\n", opt->index);
            return false;
        }
    } else {
        dom = opt->domain < 0 ? 0 : opt->domain;
    }
    const Domain *d = &DOMAINS[dom];
    int op = opt->op < 0 ? 1 : opt->op;

    char value[MAX_KEY];
    if (!parse_value(d, opt->value, value)) {
        if (d->is_int)
            fprintf(stderr, "Η τιμή του %s πρέπει να είναι ακέραιος\n", d->name);
        else
            fprintf(stderr, "Η τιμή του %s πρέπει να έχει 1 έως %d χαρακτήρες\n", d->name, d->len - 1);
        return false;
    }

    int hp = -1, ix = -1;
    if (HP_OpenFile(opt->rel, &hp) != HP_OK) {
        fprintf(stderr, "Η σχέση %s δεν υπάρχει\n", opt->rel);
        return false;
    }
    int blocks = 0;                      /* μπλοκ 0..blocks-1, το 0 έχει τα μεταδεδομένα */
    if (BF_GetBlockCounter(hp, &blocks) != BF_OK) {
        close_files(hp, ix);
        return false;
    }
    int last = blocks - 1;

    bool ok = true;
    long matches = 0;
    if (opt->index != NULL) {
        if (ISAM_OpenIndexFile(opt->index, &ix) != ISAM_OK) {
            ISAM_PrintError("ISAM_OpenIndexFile");
            close_files(hp, -1);
            return false;
        }
        /* Στα LESS/GREATER (και σε διπλότυπα κλειδιά) το ίδιο μπλοκ επιστρέφεται πολλές
           φορές. Κάθε μπλοκ το διαβάζουμε μία φορά, αφού εκεί ελέγχουμε όλες τις εγγραφές. */
        unsigned char *visited = calloc((size_t)last + 1, 1);
        if (visited == NULL) {
            perror("calloc");
            ok = false;
        }
        ISAM_ErrorCode code = ISAM_EOVAL;
        int block_id;
        while (ok && (code = ISAM_GetNextEntry(ix, value, op, &block_id)) == ISAM_OK) {
            if (block_id < 1 || block_id > last) {
                fprintf(stderr, "Το ευρετήριο έδωσε μπλοκ %d που δεν υπάρχει στη σχέση\n", block_id);
                ok = false;
            } else if (!visited[block_id]) {
                visited[block_id] = 1;
                ok = scan_block(hp, block_id, d, value, op, opt->count_only, &matches);
            }
        }
        if (ok && code != ISAM_EOVAL) {
            ISAM_PrintError("ISAM_GetNextEntry");
            ok = false;
        }
        free(visited);
    } else {
        for (int b = 1; b <= last && ok; b++)
            ok = scan_block(hp, b, d, value, op, opt->count_only, &matches);
    }

    if (ok)
        printf("Πλήθος εγγραφών: %ld\n", matches);
    return close_files(hp, ix) && ok;
}

int main(int argc, char *argv[]) {
    Options opt;
    if (!parse_args(argc, argv, &opt)) {
        usage(argv[0]);
        return EXIT_FAILURE;
    }

    BF_ErrorCode err = BF_Init(LRU);
    if (err != BF_OK) {
        BF_PrintError(err);
        return EXIT_FAILURE;
    }

    bool ok;
    if (opt.input != NULL)
        ok = build_from_input(&opt);
    else if (opt.value != NULL)
        ok = search(&opt);
    else
        ok = build_index_on_relation(&opt);

    ISAM_Close();
    err = BF_Close();
    if (err != BF_OK) {
        BF_PrintError(err);
        ok = false;
    }

    printf(">> Total I/Os: %lld\n", IO_GetCount());
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
