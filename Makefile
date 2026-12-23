CC ?= cc
CFLAGS ?= -Wall -Wextra -Werror -O2 -std=c11

.PHONY: all test bench clean

all: test bench

test: tests/test_clustered_pmap
	./tests/test_clustered_pmap

bench: benchmarks/bench_clustered_pmap
	./benchmarks/bench_clustered_pmap

tests/test_clustered_pmap: tests/test_clustered_pmap.c include/clustered_host.h
	$(CC) $(CFLAGS) -o $@ tests/test_clustered_pmap.c

benchmarks/bench_clustered_pmap: benchmarks/bench_clustered_pmap.c include/clustered_host.h
	$(CC) $(CFLAGS) -o $@ benchmarks/bench_clustered_pmap.c

clean:
	rm -f tests/test_clustered_pmap benchmarks/bench_clustered_pmap
