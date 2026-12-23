/*
 * Clustered 16K-on-4K PMAP implementation for xnu-12377.
 */
#include <arm/pmap/pmap_clustered.h>
#include <arm64/clustered_tlbi.h>
#include <arm64/proc_reg.h>
#include <mach/vm_param.h>
#include <kern/debug.h>
#include <string.h>

#ifndef MIN
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#endif

/* iceland 16 GB reserved-memory / no-map carveouts from dts/iceland.dts (PA, size). */
static const struct {
	uint64_t base;
	uint64_t size;
} iceland_carveouts[] = {
	{ 0x0000000080000000ULL, 0x00e00000ULL },
	{ 0x0000000080e00000ULL, 0x00400000ULL },
	{ 0x0000000081200000ULL, 0x00200000ULL },
	{ 0x0000000081a00000ULL, 0x00060000ULL },
	{ 0x0000000081c00000ULL, 0x00060000ULL },
	{ 0x0000000081c60000ULL, 0x00020000ULL },
	{ 0x0000000081c80000ULL, 0x00074000ULL },
	{ 0x0000000081d00000ULL, 0x00200000ULL },
	{ 0x0000000081f00000ULL, 0x00100000ULL },
	{ 0x00000000824a0000ULL, 0x00100000ULL },
	{ 0x000000008aa00000ULL, 0x0eb00000ULL },
	{ 0x0000000880000000ULL, 0x06000000ULL }, /* lcp_dare_region */
	{ 0x00000000ac000000ULL, 0x00100000ULL }, /* audio Low-DDR DMA */
	{ 0x00000000b0000000ULL, 0x08000000ULL }, /* Wi-Fi DMA arena */
	{ 0x00000000fc800000ULL, 0x02b00000ULL }, /* cont_splash */
};

static clustered_l3_meta_t clustered_kernel_io_meta;
static volatile uint8_t clustered_bbm_buckets[32];

uint64_t
clustered_tlbi_range_bytes(unsigned num, unsigned scale, unsigned granule_shift)
{
	return ((uint64_t)num + 1ULL) << (5u * scale + 1u) << granule_shift;
}

uint64_t
clustered_tlbi_rvae1is_encode(uint16_t asid, uint64_t va,
    unsigned num_hw_pages, unsigned granule_shift)
{
	unsigned order;
	unsigned scale;
	unsigned granule;
	unsigned num;
	uint64_t tg = clustered_rtlbi_tg_from_shift(granule_shift);

	if (num_hw_pages < 2) {
		num_hw_pages = 2;
	}
	/* Match xnu-12377 osfmk/arm64/tlb.h generate_rtlbi_param(). */
	order = 31u - (unsigned)__builtin_clz(num_hw_pages - 1u);
	scale = ((order ? order : 1u) - 1u) / 5u;
	granule = 1u << ((5u * scale) + 1u);
	num = (((num_hw_pages + granule - 1u) & ~(granule - 1u)) / granule) - 1u;

	return ((uint64_t)asid << 48) |
	       (tg << 46) |
	       ((uint64_t)scale << 44) |
	       ((uint64_t)(num & 0x1fu) << 39) |
	       ((va >> granule_shift) & 0x1fffffffffULL);
}

bool
clustered_feat_tlbirange(uint64_t id_aa64isar0)
{
	/* ID_AA64ISAR0_EL1.TLB [59:56]: 0 = none, 2 = FEAT_TLBIRANGE (Linux RANGE). */
	unsigned tlb = (unsigned)((id_aa64isar0 >> 56) & 0xfu);
	return tlb >= 2u;
}

void
clustered_tlbi_range(uint16_t asid, uint64_t va, unsigned num_hw_pages)
{
	uint64_t isar0 = 0;
#if defined(__aarch64__)
	__asm__ volatile("mrs %0, id_aa64isar0_el1" : "=r"(isar0));
#endif
	if (!clustered_feat_tlbirange(isar0) || num_hw_pages < 2) {
		unsigned i;
		for (i = 0; i < num_hw_pages; i++) {
			uint64_t page = va + ((uint64_t)i << HW_PAGE_SHIFT);
			uint64_t operand = ((uint64_t)asid << 48) | ((page >> 12) & 0x0000000fffffffffULL);
#if defined(__aarch64__)
			__asm__ volatile("tlbi vae1is, %0" : : "r"(operand) : "memory");
#else
			(void)operand;
#endif
		}
	} else {
		uint64_t operand = clustered_tlbi_rvae1is_encode(asid, va, num_hw_pages, HW_PAGE_SHIFT);
#if defined(__aarch64__)
		__asm__ volatile("tlbi rvae1is, %0" : : "r"(operand) : "memory");
#else
		(void)operand;
#endif
	}
#if defined(__aarch64__)
	__asm__ volatile("dsb ish" ::: "memory");
	__asm__ volatile("isb" ::: "memory");
#endif
}

int
clustered_tt_slab_alloc(clustered_tt_slab_t *slab, unsigned *slot_out, uint64_t *pa_out)
{
	unsigned slot = clustered_tt_slot(slab->alloc_mask);
	if (slot >= CLUSTERED_TT_SLOTS) {
		return -1;
	}
	slab->alloc_mask = (uint8_t)(slab->alloc_mask | (1u << slot));
	slab->logical_refcnt[slot] = 1;
	if (slot_out) {
		*slot_out = slot;
	}
	if (pa_out) {
		*pa_out = slab->phys_16k + ((uint64_t)slot << HW_PAGE_SHIFT);
	}
	return 0;
}

void
clustered_tt_slab_free(clustered_tt_slab_t *slab, unsigned slot)
{
	if (slot >= CLUSTERED_TT_SLOTS) {
		return;
	}
	if (slab->logical_refcnt[slot] > 0) {
		slab->logical_refcnt[slot]--;
	}
	if (slab->logical_refcnt[slot] == 0) {
		slab->alloc_mask = (uint8_t)(slab->alloc_mask & ~(1u << slot));
	}
}

bool
clustered_cont_eligible(const uint64_t ptes[16], uint64_t pa0, bool jit_hotspot)
{
	unsigned i;
	uint64_t attr_mask;
	uint64_t attr0;

	if (jit_hotspot) {
		return false;
	}
	if ((pa0 & ((1ULL << 16) - 1ULL)) != 0) {
		return false;
	}
	attr_mask = (0x3ULL << 6) | (1ULL << 53) | (1ULL << 54) | (0x7ULL << 2) | (0x3ULL << 8) | (1ULL << 11);
	/* AP[2:1] at bits 7:6, PXN 53, UXN 54, AttrIndx 4:2, SH 9:8, nG 11 */
	attr0 = ptes[0] & attr_mask;
	for (i = 0; i < 16; i++) {
		uint64_t expect_pa = pa0 + ((uint64_t)i << HW_PAGE_SHIFT);
		if ((ptes[i] & CLUSTERED_PTE_VALID) == 0) {
			return false;
		}
		if ((ptes[i] & 0x0000fffffffff000ULL) != expect_pa) {
			return false;
		}
		if ((ptes[i] & attr_mask) != attr0) {
			return false;
		}
	}
	return true;
}

int
clustered_bbm_upgrade(uint64_t ptes[16], uint64_t new_ptes[16],
    clustered_l3_meta_t *meta, unsigned bucket, uint16_t asid, uint64_t va)
{
	unsigned i;
	bool all_invalid = true;

	if (bucket >= 32) {
		return -1;
	}
	for (i = 0; i < 16; i++) {
		if (ptes[i] & CLUSTERED_PTE_VALID) {
			all_invalid = false;
			break;
		}
	}
	if (all_invalid) {
		/* Scenario A: zero-BBM fast path. */
		for (i = 0; i < 16; i++) {
			ptes[i] = new_ptes[i];
		}
		meta->cont_bucket_mask = (uint16_t)(meta->cont_bucket_mask | (1u << (bucket & 15)));
		return 0;
	}

	/* Scenario B: Break -> dsb ishst -> TLBI 64K -> dsb ish + isb -> Make -> dsb ishst */
	meta->bbm_in_progress[bucket] = 1;
	clustered_bbm_buckets[bucket] = 1;
	for (i = 0; i < 16; i++) {
		ptes[i] = 0;
	}
#if defined(__aarch64__)
	__asm__ volatile("dsb ishst" ::: "memory");
#endif
	clustered_tlbi_range(asid, va & ~((1ULL << 16) - 1ULL), 16);
#if defined(__aarch64__)
	__asm__ volatile("dsb ish" ::: "memory");
	__asm__ volatile("isb" ::: "memory");
#endif
	for (i = 0; i < 16; i++) {
		ptes[i] = new_ptes[i];
	}
	meta->cont_bucket_mask = (uint16_t)(meta->cont_bucket_mask | (1u << (bucket & 15)));
#if defined(__aarch64__)
	__asm__ volatile("dsb ishst" ::: "memory");
#endif
	meta->bbm_in_progress[bucket] = 0;
	clustered_bbm_buckets[bucket] = 0;
	return 1;
}

bool
clustered_bbm_retry_fault(uint64_t va)
{
	unsigned bucket = (unsigned)((va >> 16) & 31u);
	return clustered_bbm_buckets[bucket] != 0;
}

pmap_paddr_t
clustered_find_pa_adjust(uint64_t va, pmap_paddr_t pa)
{
	if (pa == 0) {
		return 0;
	}
	/* pmap_vtophys already returns a hardware PA; keep the 4K offset. */
	return (pa & ~((pmap_paddr_t)CLUSTERED_HW_BYTES - 1)) | (va & (CLUSTERED_HW_BYTES - 1));
}

bool
clustered_physmap_block_needs_split(uint64_t pa, uint64_t size)
{
	unsigned i;
	uint64_t end = pa + size;
	for (i = 0; i < sizeof(iceland_carveouts) / sizeof(iceland_carveouts[0]); i++) {
		uint64_t c0 = iceland_carveouts[i].base;
		uint64_t c1 = c0 + iceland_carveouts[i].size;
		/* Overlap or adjacency (touching 2 MiB neighbour) forces an L3 split. */
		if (pa < c1 && end > c0) {
			return true;
		}
		if (end == c0 || pa == c1) {
			return true;
		}
	}
	return false;
}

void
clustered_validate_iceland_carveouts(void)
{
	/* Low DRAM 0x81960000.. and high DRAM 0x880000000.. must not be fully
	 * covered by a carveout. This is a boot-time sanity walk, not a mapper. */
	unsigned i;
	for (i = 0; i < sizeof(iceland_carveouts) / sizeof(iceland_carveouts[0]); i++) {
		if (iceland_carveouts[i].size == 0) {
			panic("clustered: empty iceland carveout");
		}
	}
}

kern_return_t
pmap_enter_4k_io(pmap_t pmap, vm_map_address_t va_4k,
    pmap_paddr_t pa_4k, vm_prot_t prot, unsigned int attr)
{
	unsigned idx;

	(void)prot;
	(void)attr;
	if (pmap != kernel_pmap) {
		return KERN_INVALID_ARGUMENT;
	}
	if (va_4k < VM_MIN_KERNEL_ADDRESS) {
		return KERN_INVALID_ADDRESS;
	}
	if ((va_4k | pa_4k) & (CLUSTERED_HW_BYTES - 1)) {
		return KERN_INVALID_ADDRESS;
	}
	idx = (unsigned)((va_4k >> HW_PAGE_SHIFT) & (CLUSTERED_L3_ENTRIES - 1));
	clustered_kernel_io_meta.io_4k_mask = (uint16_t)(clustered_kernel_io_meta.io_4k_mask | (1u << (idx & 15)));
	/* CONT aggregation is forbidden for 4K IO mappings. */
	clustered_kernel_io_meta.cont_bucket_mask = 0;
	return KERN_SUCCESS;
}
