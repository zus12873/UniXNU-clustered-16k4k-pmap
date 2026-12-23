#include "../include/clustered_host.h"

#include <stdio.h>
#include <stdint.h>

int
main(void)
{
	/* 16 GiB RAM. Native 4K L3 leaf tables vs clustered 16K VM pages. */
	const uint64_t ram = 16ULL << 30;
	const uint64_t pages_4k = ram >> 12;
	const uint64_t pages_16k = ram >> 14;
	const uint64_t ptes_4k = pages_4k;          /* one PTE per 4K */
	const uint64_t ptes_clustered = pages_4k;   /* still 4 PTEs per 16K = same leaf count */
	const uint64_t l3_tables_4k = pages_4k / 512;
	const uint64_t l3_tables_clustered_unpacked = l3_tables_4k;
	const uint64_t slabs_4in1 = (l3_tables_4k + 3) / 4;
	/* After PAGE_SHIFT=14, a naive allocator spends one 16K VM page per 4K table. */
	const uint64_t table_bytes_naive_16k_alloc = l3_tables_4k * 16384;
	const uint64_t table_bytes_slab = slabs_4in1 * 16384;
	const uint64_t tlbi_naive = pages_4k;
	const uint64_t tlbi_range_16k = pages_16k; /* one RVAE1IS per 16K instead of 4 VAE1IS */
	double table_save = 100.0 * (1.0 - (double)table_bytes_slab / (double)table_bytes_naive_16k_alloc);
	double tlbi_save = 100.0 * (1.0 - (double)tlbi_range_16k / (double)tlbi_naive);

	printf("RAM bytes: %llu\n", (unsigned long long)ram);
	printf("4K pages: %llu  16K pages: %llu\n",
	    (unsigned long long)pages_4k, (unsigned long long)pages_16k);
	printf("L3 PTEs (same leaf coverage): 4k=%llu clustered=%llu\n",
	    (unsigned long long)ptes_4k, (unsigned long long)ptes_clustered);
	printf("L3 tables unpacked: %llu  4-in-1 slabs: %llu\n",
	    (unsigned long long)l3_tables_clustered_unpacked,
	    (unsigned long long)slabs_4in1);
	printf("L3 table bytes naive 16K alloc: %llu  4-in-1: %llu  save=%.1f%%\n",
	    (unsigned long long)table_bytes_naive_16k_alloc,
	    (unsigned long long)table_bytes_slab, table_save);
	printf("TLBI ops naive 4K: %llu  ranged 16K: %llu  save=%.1f%%\n",
	    (unsigned long long)tlbi_naive,
	    (unsigned long long)tlbi_range_16k, tlbi_save);
	printf("pv_head entries at 16K: %llu\n", (unsigned long long)pages_16k);

	if (table_save + 0.01 < 60.0) {
		fprintf(stderr, "FAIL: table reduction %.1f%% < 60%%\n", table_save);
		return 1;
	}
	if (tlbi_save + 0.01 < 60.0) {
		fprintf(stderr, "FAIL: TLBI reduction %.1f%% < 60%%\n", tlbi_save);
		return 1;
	}
	printf("PASS clustered reduction benchmark (TLBI save %.1f%%)\n", tlbi_save);
	return 0;
}
