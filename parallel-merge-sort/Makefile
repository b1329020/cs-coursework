CC = gcc
CFLAGS = -std=c11 -O3 -Wall -Wextra -Wpedantic
PROGRAM = parallel_merge_sort
SOURCE = $(PROGRAM).c

.PHONY: all test bench
all: $(PROGRAM)

$(PROGRAM): $(SOURCE)
	$(CC) $(CFLAGS) -pthread $< -o $@

test: $(PROGRAM)
	python3 verify_sort.py --test ./$(PROGRAM)

bench: $(PROGRAM)
	python3 benchmark_sort.py ./$(PROGRAM)
