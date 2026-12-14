#ifndef IO_COUNTER_H
#define IO_COUNTER_H

/*
 * Μετρητής προσπελάσεων μπλοκ για το ">> Total I/Os" του driver.
 *
 * Κάθε επιτυχημένη κλήση BF_GetBlock ή BF_AllocateBlock, από οποιοδήποτε επίπεδο
 * (HP, ISAM ή driver), μετράει ως μία προσπέλαση μπλοκ.
 *
 * Πώς μετράμε χωρίς να αλλάξουμε τον κώδικα των HP_ και ISAM_: το εκτελέσιμο
 * συνδέεται με τις επιλογές του linker
 *     -Wl,--wrap=BF_GetBlock -Wl,--wrap=BF_AllocateBlock
 * Με αυτές, κάθε κλήση BF_GetBlock στα .o του project πηγαίνει στη
 * __wrap_BF_GetBlock (io_counter.c), η οποία αυξάνει τον μετρητή και καλεί την
 * πραγματική συνάρτηση της libbf.so μέσω του ονόματος __real_BF_GetBlock.
 */

/* Πόσες προσπελάσεις μπλοκ έχουν γίνει από την αρχή του προγράμματος */
long long IO_GetCount(void);

#endif  // IO_COUNTER_H
