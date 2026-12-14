# ---------------------------------------------------------------------------
# Όλα τα paths είναι σχετικά με τη ρίζα του project.
#   make           -> μεταγλώττιση όλων των εκτελέσιμων
#   make isam      -> μόνο το ./bin/myisam (ο driver της Άσκησης 2)
#   make myheap    -> μόνο το ./bin/myheap (ο driver της Άσκησης 1)
#   make bf        -> μόνο το ./bin/bf_main
#   make run       -> δημιουργία σχέσης + ευρετηρίου και αναζήτηση με και χωρίς ευρετήριο
#   make valgrind  -> τα ίδια με το run, κάτω από valgrind
#   make run-heap  -> το ./bin/myheap με το inputs/records.txt
#   make clean     -> διαγραφή εκτελέσιμων, object files και αρχείων βάσης
#
# Οι παράμετροι του run / valgrind αλλάζουν από τη γραμμή εντολής, π.χ.
#   make run DOMAIN=4 OP=1 VALUE=Athina
#   make run INPUT=inputs/big.txt DOMAIN=0 OP=2 VALUE=500
# ---------------------------------------------------------------------------

# Κατάλογοι του project
SRC_DIR := src
INC_DIR := include
EX_DIR  := examples
LIB_DIR := lib
OBJ_DIR := build
BIN_DIR := bin
DB_DIR  := DBs

# Σημαίες μεταγλώττισης
CC      := gcc
CFLAGS  := -Wall -O2 -I$(INC_DIR)
LDFLAGS := -L$(LIB_DIR) -Wl,-rpath,$(LIB_DIR)
LDLIBS  := -lbf

# Ο driver μετράει τις προσπελάσεις μπλοκ για το ">> Total I/Os": ο linker στέλνει
# κάθε κλήση BF_GetBlock / BF_AllocateBlock στο src/io_counter.c (δες io_counter.h)
IO_WRAP := -Wl,--wrap=BF_GetBlock -Wl,--wrap=BF_AllocateBlock

# Εκτελέσιμα
MYHEAP_TARGET := $(BIN_DIR)/myheap
BF_TARGET     := $(BIN_DIR)/bf_main
ISAM_TARGET   := $(BIN_DIR)/myisam
TARGETS       := $(MYHEAP_TARGET) $(BF_TARGET) $(ISAM_TARGET)

# Object files
COMMON_OBJS := $(OBJ_DIR)/record.o $(OBJ_DIR)/block_records.o $(OBJ_DIR)/block_isam.o
MYHEAP_OBJS := $(COMMON_OBJS) $(OBJ_DIR)/hp_file.o $(OBJ_DIR)/myheap.o
BF_OBJS     := $(COMMON_OBJS) $(OBJ_DIR)/bf_main.o
ISAM_OBJS   := $(COMMON_OBJS) $(OBJ_DIR)/hp_file.o $(OBJ_DIR)/isam.o \
               $(OBJ_DIR)/io_counter.o $(OBJ_DIR)/my_isam.o

# Κάθε object ξαναμεταγλωττίζεται όταν αλλάξει οποιοδήποτε header
HEADERS := $(wildcard $(INC_DIR)/*.h)

# Παράμετροι του run / valgrind
INPUT  ?= inputs/records.txt
REL    ?= $(DB_DIR)/records
DOMAIN ?= 0
OP     ?= 1
VALUE  ?= 151
ATTR_0 := id
ATTR_1 := firstname
ATTR_2 := lastname
ATTR_3 := postcode
ATTR_4 := city
INDEX   = $(REL)-$(ATTR_$(DOMAIN)).isam

VALGRIND := valgrind --leak-check=full --show-leak-kinds=all --track-origins=yes --error-exitcode=1

.PHONY: all myheap bf isam clean run valgrind run-heap

all: myheap bf isam

myheap: $(MYHEAP_TARGET)

bf: $(BF_TARGET)

isam: $(ISAM_TARGET)

# Σύνδεση

$(MYHEAP_TARGET): $(MYHEAP_OBJS) | $(BIN_DIR) $(DB_DIR)
	@echo "Linking myheap ..."
	$(CC) $^ $(LDFLAGS) $(LDLIBS) -o $@

$(BF_TARGET): $(BF_OBJS) | $(BIN_DIR) $(DB_DIR)
	@echo "Linking bf_main ..."
	$(CC) $^ $(LDFLAGS) $(LDLIBS) -o $@

$(ISAM_TARGET): $(ISAM_OBJS) | $(BIN_DIR) $(DB_DIR)
	@echo "Linking myisam ..."
	$(CC) $^ $(LDFLAGS) $(IO_WRAP) $(LDLIBS) -o $@

# Μεταγλώττιση

# Πηγαία αρχεία της υλοποίησης
$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c $(HEADERS) | $(OBJ_DIR)
	@echo "Compiling $< ..."
	$(CC) $(CFLAGS) -c $< -o $@

# Πρόγραμμα παραδείγματος
$(OBJ_DIR)/%.o: $(EX_DIR)/%.c $(HEADERS) | $(OBJ_DIR)
	@echo "Compiling $< ..."
	$(CC) $(CFLAGS) -c $< -o $@

# Κατάλογοι εξόδου

# Δημιουργούνται μία φορά, χωρίς να προκαλούν rebuild
$(BIN_DIR) $(OBJ_DIR) $(DB_DIR):
	mkdir -p $@

# Τρέξιμο προγράμματος

run: isam
	@echo "== Δημιουργία της σχέσης $(REL) και του ευρετηρίου $(INDEX)"
	./$(ISAM_TARGET) -i $(INPUT) -r $(REL) -d $(DOMAIN)
	@echo
	@echo "== Αναζήτηση μέσω του ευρετηρίου (op=$(OP), value=$(VALUE))"
	./$(ISAM_TARGET) -r $(REL) -x $(INDEX) -o $(OP) -v $(VALUE)
	@echo
	@echo "== Η ίδια αναζήτηση σειριακά στον σωρό"
	./$(ISAM_TARGET) -r $(REL) -d $(DOMAIN) -o $(OP) -v $(VALUE)

valgrind: isam
	$(VALGRIND) ./$(ISAM_TARGET) -i $(INPUT) -r $(REL) -d $(DOMAIN)
	$(VALGRIND) ./$(ISAM_TARGET) -r $(REL) -d $(DOMAIN)
	$(VALGRIND) ./$(ISAM_TARGET) -r $(REL) -x $(INDEX) -o $(OP) -v $(VALUE)
	$(VALGRIND) ./$(ISAM_TARGET) -r $(REL) -d $(DOMAIN) -o $(OP) -v $(VALUE) -y

run-heap: myheap
	@echo "Running myheap..."
	rm -f $(DB_DIR)/*.db
	./$(MYHEAP_TARGET) -i inputs/records.txt

# Καθαρισμός

clean:
	@echo "Removing executables, object files and database files ..."
	rm -f $(TARGETS) $(BIN_DIR)/my_isam
	rm -f $(OBJ_DIR)/*.o
	rm -f $(DB_DIR)/*
