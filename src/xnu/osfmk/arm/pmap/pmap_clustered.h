/*
 * Clustered 16K-on-4K PMAP helpers for xnu-12377 / iceland (SM8850P).
 * Logical VM page is 16 KiB; hardware MMU granule is 4 KiB.
 */
#ifndef _ARM_PMAP_PMAP_CLUSTERED_H_
#define _ARM_PMAP_PMAP_CLUSTERED_H_

#include <stdint.h>
#include <stdbool.h>
#include <mach/vm_types.h>
#include <mach/kern_return.h>
#include <arm/pmap.h>

#ifndef VM_PAGE_SHIFT
#define VM_PAGE_SHIFT 14
#endif
#ifndef HW_PAGE_SHIFT
#define HW_PAGE_SHIFT 12
#endif

#define CLUSTERED_VM_BYTES   (1u << VM_PAGE_SHIFT)
#define CLUSTERED_HW_BYTES   (1u << HW_PAGE_SHIFT)
#define CLUSTERED_PTE_RATIO  (CLUSTERED_VM_BYTES / CLUSTERED_HW_BYTES) /* 4 */
#define CLUSTERED_CONT_PTES  16u /* 64 KiB / 4 KiB */
#define CLUSTERED_L3_ENTRIES 512u
#define CLUSTERED_TT_SLOTS   4u

#define CLUSTERED_PTE_CONT   (1ULL << 52)
#define CLUSTERED_PTE_VALID  (1ULL << 0)
#define CLUSTERED_PTE_AF     (1ULL << 10)

typedef struct clustered_tt_slab {
	uint64_t phys_16k;
	uint8_t  alloc_mask;          /* bit i set => slot i free? inverted: 1=allocated */
	uint16_t logical_refcnt[4];
} clustered_tt_slab_t;

typedef struct clustered_l3_meta {
	uint16_t io_4k_mask;          /* bit i set => PTE i is a 4K IO mapping */
	uint16_t cont_bucket_mask;    /* bit b set => 64K bucket b is CONT aggregated */
	uint8_t  bbm_in_progress[32]; /* one flag per 64K bucket in a 2 MiB L3 table */
} clustered_l3_meta_t;

static inline bool
clustered_l3_index_aligned(uint64_t va, unsigned ratio)
{
	uint64_t idx = (va >> HW_PAGE_SHIFT) & (CLUSTERED_L3_ENTRIES - 1);
	return (idx % ratio) == 0;
}

static inline unsigned
clustered_tt_slot(uint8_t alloc_mask)
{
	/* alloc_mask bit=1 means free in this implementation's inverted form:
	 * free slots are zeros; pick first free with ctz(~alloc_mask) after
	 * treating 1 as allocated. */
	uint8_t free = (uint8_t)~alloc_mask;
	if (free == 0) {
		return CLUSTERED_TT_SLOTS;
	}
	return (unsigned)__builtin_ctz(free);
}

uint64_t clustered_tlbi_rvae1is_encode(uint16_t asid, uint64_t va,
    unsigned num_hw_pages, unsigned granule_shift);
uint64_t clustered_tlbi_range_bytes(unsigned num, unsigned scale, unsigned granule_shift);
bool clustered_feat_tlbirange(uint64_t id_aa64isar0);
void clustered_tlbi_range(uint16_t asid, uint64_t va, unsigned num_hw_pages);

int clustered_tt_slab_alloc(clustered_tt_slab_t *slab, unsigned *slot_out, uint64_t *pa_out);
void clustered_tt_slab_free(clustered_tt_slab_t *slab, unsigned slot);

bool clustered_cont_eligible(const uint64_t ptes[16], uint64_t pa0, bool jit_hotspot);
int clustered_bbm_upgrade(uint64_t ptes[16], uint64_t new_ptes[16],
    clustered_l3_meta_t *meta, unsigned bucket, uint16_t asid, uint64_t va);
bool clustered_bbm_retry_fault(uint64_t va);

pmap_paddr_t clustered_find_pa_adjust(uint64_t va, pmap_paddr_t pa);
void clustered_validate_iceland_carveouts(void);
bool clustered_physmap_block_needs_split(uint64_t pa, uint64_t size);

kern_return_t pmap_enter_4k_io(pmap_t pmap, vm_map_address_t va_4k,
    pmap_paddr_t pa_4k, vm_prot_t prot, unsigned int attr);

#endif /* _ARM_PMAP_PMAP_CLUSTERED_H_ */
