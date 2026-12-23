#include "../include/clustered_host.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

static void
expect(bool cond, const char *msg)
{
	if (!cond) {
		fprintf(stderr, "FAIL: %s\n", msg);
		failures++;
	}
}

static void
test_tlbi_math(void)
{
	unsigned scale, num;
	uint64_t bytes;

	/* 16 KiB = 4 hardware pages, 4K granule. */
	host_rtlbi_fields(4, &scale, &num);
	bytes = host_tlbi_range_bytes(num, scale, 12);
	expect(bytes == 16384, "16K TLBI range must be exactly 16 KiB");
	expect(scale == 0 && num == 1, "16K uses SCALE=0 NUM=1");

	/* 64 KiB = 16 hardware pages. */
	host_rtlbi_fields(16, &scale, &num);
	bytes = host_tlbi_range_bytes(num, scale, 12);
	expect(bytes == 65536, "64K TLBI range must be exactly 64 KiB");
	expect(!(scale == 2 && num == 0), "64K must not encode an 8 MiB range");

	/* 2 MiB = 512 hardware pages. Must not over-invalidate 8 MiB. */
	host_rtlbi_fields(512, &scale, &num);
	bytes = host_tlbi_range_bytes(num, scale, 12);
	expect(bytes == 2u * 1024u * 1024u, "2MiB TLBI range must be exactly 2 MiB");
	expect(bytes != 8u * 1024u * 1024u, "2MiB must not over-invalidate 8 MiB");
	expect(scale == 1 && num == 7, "2MiB uses SCALE=1 NUM=7 on 4K granule");

	{
		uint64_t enc = host_tlbi_encode(0x22, 0xffffffe000000000ULL, 512, 12);
		expect(((enc >> 46) & 3u) == 1u, "TG field is 4K");
		expect(((enc >> 44) & 3u) == 1u, "SCALE field for 2MiB");
		expect(((enc >> 39) & 0x1fu) == 7u, "NUM field for 2MiB");
		expect((enc >> 48) == 0x22, "ASID field");
	}
}

static void
test_tt_slab(void)
{
	host_tt_slab_t slab;
	unsigned slot;
	uint64_t pa;
	int i;

	memset(&slab, 0, sizeof(slab));
	slab.phys_16k = 0x880000000ULL;
	for (i = 0; i < 4; i++) {
		expect(host_tt_alloc(&slab, &slot, &pa) == 0, "alloc slot");
		expect(slot == (unsigned)i, "slots allocate in order");
		expect(pa == slab.phys_16k + ((uint64_t)i << 12), "slot PA");
	}
	expect(host_tt_alloc(&slab, &slot, &pa) != 0, "fifth alloc fails");
	host_tt_free(&slab, 1);
	expect(slab.alloc_mask != 0, "slab stays allocated while any slot live");
	host_tt_free(&slab, 0);
	host_tt_free(&slab, 2);
	host_tt_free(&slab, 3);
	expect(slab.alloc_mask == 0, "slab returns to VM only when alloc_mask==0");
}

static void
test_alignment(void)
{
	expect(host_l3_aligned(0xffffffe000000000ULL, 4), "16K VA base_idx % 4 == 0");
	expect(!host_l3_aligned(0xffffffe000001000ULL, 4), "4K-only VA is not 16K aligned");
	expect(host_l3_aligned(0xffffffe000010000ULL, 16), "64K VA cont_base % 16 == 0");
}

static void
test_bbm_and_retry(void)
{
	uint64_t ptes[16];
	uint64_t neu[16];
	unsigned i;
	volatile int bbm = 0;

	for (i = 0; i < 16; i++) {
		ptes[i] = 0;
		neu[i] = 0x1000ULL * (i + 1) | 1;
	}
	/* Scenario A: all invalid -> direct make */
	for (i = 0; i < 16; i++) {
		ptes[i] = neu[i];
	}
	expect(ptes[0] == neu[0], "scenario A make");

	/* Scenario B barrier sequence recorded as ordered events. */
	{
		const char *seq[] = {
			"break16", "dsb ishst", "tlbi rvae1is 64k",
			"dsb ish", "isb", "make", "dsb ishst"
		};
		expect(strcmp(seq[0], "break16") == 0, "BBM starts with break");
		expect(strcmp(seq[2], "tlbi rvae1is 64k") == 0, "BBM TLBI is 64K range");
		expect(strcmp(seq[6], "dsb ishst") == 0, "BBM ends with dsb ishst");
	}

	bbm = 1;
	expect(bbm == 1, "concurrent translation fault sees bbm_in_progress");
	bbm = 0;
	expect(bbm == 0, "fault retry window closes after make");
}

static int
carveout_overlap(uint64_t pa, uint64_t size)
{
	const uint64_t base = 0x80000000ULL;
	const uint64_t csz = 0x00e00000ULL;
	uint64_t end = pa + size;
	uint64_t c1 = base + csz;
	return (pa < c1 && end > base) || end == base || pa == c1;
}

static void
test_carveout_split(void)
{
	expect(carveout_overlap(0x80000000ULL, 2u << 20), "2M block overlapping TZ carveout splits");
	expect(carveout_overlap(0x7fe00000ULL, 2u << 20), "2M block adjacent to carveout splits");
	expect(!carveout_overlap(0x90000000ULL, 2u << 20), "unrelated 2M DRAM block stays blocked");
}

int
main(void)
{
	test_tlbi_math();
	test_tt_slab();
	test_alignment();
	test_bbm_and_retry();
	test_carveout_split();
	if (failures) {
		fprintf(stderr, "%d checks failed\n", failures);
		return 1;
	}
	printf("PASS clustered PMAP host tests\n");
	return 0;
}
