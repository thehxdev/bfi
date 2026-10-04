CC ?= cc
CFLAGS += -std=gnu99 -Wall -Wextra -Wshadow -Wno-unused-result -Wpadded

LD := ld.lld
LDFLAGS :=
LIBS :=


SRC_DIR := src
SRC_FILES := $(wildcard $(SRC_DIR)/*.c)
OBJ_FILES := $(SRC_FILES:.c=.o)
BIN := bfi


ifeq ($(STATIC), 1)
	CC := musl-clang
	LDFLAGS += -static
endif

ifeq ($(OPTIMIZE), 1)
	CFLAGS += -O3 -DNDEBUG -march=native
	CFLAGS += -flto
	LDFLAGS += -flto -O3 -march=native
	ifneq ($(shell command -v $(LD)),)
		LDFLAGS += -fuse-ld=lld -fno-asynchronous-unwind-tables -fcf-protection=none -Wl,-O3,-q
	endif
else
	CFLAGS += -Og -g3
endif

ifeq ($(SAFE), 1)
	CFLAGS += -DSAFE_BFI=1
endif

.PHONY: all build clean test

all: build

build: $(BIN)

$(BIN): $(OBJ_FILES)
	$(CC) $(LDFLAGS) -o $(BIN) $(OBJ_FILES) $(LIBS)

$(SRC_DIR)/%.o: $(SRC_DIR)/%.c
	$(CC) $(CFLAGS) -c $< -o $@

TEST_BIN := test_opt
TEST_OBJS := $(filter-out $(SRC_DIR)/main.o, $(OBJ_FILES))

test: $(OBJ_FILES) tests/test_opt.c
	$(CC) $(CFLAGS) $(LDFLAGS) -o $(TEST_BIN) tests/test_opt.c $(TEST_OBJS) $(LIBS)
	./$(TEST_BIN)
	rm -f $(TEST_BIN)

clean:
	rm -rf $(SRC_DIR)/*.o $(BIN) $(TEST_BIN)
