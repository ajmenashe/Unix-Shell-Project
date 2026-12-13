# unix-shell Makefile
#
#   make               build ./myshell
#   make test          run the automated tests
#   make valgrind      run the same tests under Valgrind (Linux only)
#   make asan          rebuild with AddressSanitizer + UBSan and run the tests (macOS or Linux)
#   make clean         delete build output
#   make docker-build  build the Ubuntu dev image
#   make docker-shell  open bash in Ubuntu with this repo at /work
#   make docker-test   clean build + test + valgrind inside Ubuntu

# ---- compiler settings ----
CC       := gcc
CFLAGS   := -std=c11 -Wall -Wextra -Werror -g
# Python with pytest, for the shell tests (e.g. PYTHON=.venv/bin/python)
PYTHON   ?= python3
# -MMD -MP: also write a .d file listing the headers each .c includes
DEPFLAGS := -MMD -MP

# ---- files ----
BIN  := myshell
# every .c in src/, and the matching .o and .d names (src/main.c -> src/main.o, src/main.d)
SRCS := $(wildcard src/*.c)
OBJS := $(SRCS:.c=.o)
DEPS := $(OBJS:.o=.d)

# Unit test for the parser: tests/test_parse.c linked with src/parse.o (no main.c).
TEST_PARSE := tests/test_parse

# ---- tools ----
IMAGE    := unix-shell-dev
# --child-silent-after-fork=yes: don't report on children made by fork. A child
# whose exec fails ends with _exit while still holding its copy of the line
# buffer; the kernel frees it, so that report would not be a real leak.
VALGRIND := valgrind -q --leak-check=full --show-leak-kinds=all \
            --errors-for-leak-kinds=all --error-exitcode=99 \
            --child-silent-after-fork=yes

.PHONY: all test valgrind asan clean docker-build docker-shell docker-test

all: $(BIN)

# Link: combine all object files into the program.
$(BIN): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^

# Compile: one .c into one .o (only the files that changed get recompiled).
src/%.o: src/%.c
	$(CC) $(CFLAGS) $(DEPFLAGS) -c -o $@ $<

$(TEST_PARSE): tests/test_parse.c src/parse.o
	$(CC) $(CFLAGS) $(DEPFLAGS) -o $@ tests/test_parse.c src/parse.o

# Unit tests first, then the shell tests.
test: $(BIN) $(TEST_PARSE)
	./$(TEST_PARSE)
	SHELL_BIN=./$(BIN) $(PYTHON) -m pytest -v tests

# Every test also becomes a memory test: any leak or memory error fails it.
valgrind: $(BIN) $(TEST_PARSE)
	$(VALGRIND) ./$(TEST_PARSE)
	RUNNER="$(VALGRIND)" SHELL_BIN=./$(BIN) $(PYTHON) -m pytest -v tests

# Rebuild everything with the sanitizers, run the tests, then clean so the
# next plain `make` does not reuse sanitizer objects.
# ASan reports leaks and out-of-bounds/use-after-free; UBSan reports undefined behavior.
asan:
	$(MAKE) clean
	$(MAKE) test CFLAGS="$(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer"
	$(MAKE) clean

clean:
	rm -f $(BIN) $(OBJS) $(DEPS) $(TEST_PARSE) $(TEST_PARSE).d
	rm -rf $(TEST_PARSE).dSYM

docker-build:
	docker build -t $(IMAGE) .

docker-shell:
	docker run --rm -it -v "$(CURDIR)":/work -w /work $(IMAGE) bash

# Mount the repo read-only at /src and build a copy in /work, so the Linux
# build never overwrites the macOS ./myshell in your folder.
docker-test:
	docker run --rm -v "$(CURDIR)":/src:ro $(IMAGE) \
		bash -c 'cp -r /src/. /work && make clean && make && make test && make valgrind && make asan'

# Pull in the header dependencies written by -MMD (ignored if they don't exist yet).
-include $(DEPS) $(TEST_PARSE).d
