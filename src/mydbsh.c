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
#include "catalog.h"

/* 1. Διαχείριση πινάκων, ευρετηρίων & διάταξης */
int cmd_load(const char *args)        { (void)args; return 0; }
int cmd_createindex(const char *args) { (void)args; return 0; }
int cmd_dropindex(const char *args)   { (void)args; return 0; }
int cmd_order(const char *args)       { (void)args; return 0; }
int cmd_droptable(const char *args)   { (void)args; return 0; }

/* 2. Επιθεώρηση καταλόγου & database directory */
int cmd_showdir(void)                 { return 0; }
int cmd_showtables(void)              { return 0; }
int cmd_tshow(const char *args)       { (void)args; return 0; }
int cmd_ishow(const char *args)       { (void)args; return 0; }

/* 3. Σχεσιακοί τελεστές */
int cmd_select(const char *args)      { (void)args; return 0; }
int cmd_project(const char *args)     { (void)args; return 0; }
int cmd_join(const char *args)        { (void)args; return 0; }
int cmd_groupby(const char *args)     { (void)args; return 0; }

/* 4. Script & έξοδος */
int cmd_run(const char *args)         { (void)args; return 0; }
int cmd_exit(void)                    { return 0; }

int main(void) {
    char line[1024];

    while (1) {
        printf("mydbsh> ");
        if (!fgets(line, sizeof(line), stdin))
            break;

        line[strcspn(line, "\r\n")] = '\0';

        if (strcmp(line, "exit") == 0) {
            cmd_exit();
            break;
        }
    }

    return 0;
}