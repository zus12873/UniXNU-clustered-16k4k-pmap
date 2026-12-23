/* Host-side copy of clustered PMAP algorithms for unit tests. */
#ifndef CLUSTERED_HOST_H
#define CLUSTERED_HOST_H

#include <stdbool.h>
#include <stdint.h>

#define HOST_VM_SHIFT 14
#define HOST_HW_SHIFT 12
#define HOST_RATIO 4
#define HOST_CONT 16
#define HOST_L3 512

static inline bool
host_l3_aligned(uint64_t va, unsigned ratio)
{
	return (((va >> HOST_HW_SHIFT) & (HOST_L3 - 1)) % ratio) == 0;
}

static inline unsigned
host_tt_slot(uint8_t alloc_mask)
{
	uint8_t free = (uint8_t)~alloc_mask;
	if (free == 0) {
		return 4;
	}
	return (unsigned)__builtin_ctz(free);
}

static inline uint64_t
host_tlbi_range_bytes(unsigned num, unsigned scale, unsigned granule_shift)
{
	return ((uint64_t)num + 1ULL) << (5u * scale + 1u) << granule_shift;
}

static inline void
host_rtlbi_fields(unsigned num_hw_pages, unsigned *scale_out, unsigned *num_out)
{
	unsigned order, scale, granule, num;
	if (num_hw_pages < 2) {
		num_hw_pages = 2;
	}
	order = 31u - (unsigned)__builtin_clz(num_hw_pages - 1u);
	scale = ((order ? order : 1u) - 1u) / 5u;
	granule = 1u << ((5u * scale) + 1u);
	num = (((num_hw_pages + granule - 1u) & ~(granule - 1u)) / granule) - 1u;
	*scale_out = scale;
	*num_out = num;
}

static inline uint64_t
host_tlbi_encode(uint16_t asid, uint64_t va, unsigned num_hw_pages, unsigned granule_shift)
{
	unsigned scale, num, tg;
	host_rtlbi_fields(num_hw_pages, &scale, &num);
	tg = ((granule_shift - 12u) >> 1) + 1u;
	return ((uint64_t)asid << 48) | ((uint64_t)tg << 46) |
	       ((uint64_t)scale << 44) | ((uint64_t)(num & 0x1fu) << 39) |
	       ((va >> granule_shift) & 0x1fffffffffULL);
}

typedef struct {
	uint64_t phys_16k;
	uint8_t alloc_mask;
	uint16_t logical_refcnt[4];
} host_tt_slab_t;

static inline int
host_tt_alloc(host_tt_slab_t *slab, unsigned *slot_out, uint64_t *pa_out)
{
	unsigned slot = host_tt_slot(slab->alloc_mask);
	if (slot >= 4) {
		return -1;
	}
	slab->alloc_mask = (uint8_t)(slab->alloc_mask | (1u << slot));
	slab->logical_refcnt[slot] = 1;
	*slot_out = slot;
	*pa_out = slab->phys_16k + ((uint64_t)slot << HOST_HW_SHIFT);
	return 0;
}

static inline void
host_tt_free(host_tt_slab_t *slab, unsigned slot)
{
	if (slab->logical_refcnt[slot] > 0) {
		slab->logical_refcnt[slot]--;
	}
	if (slab->logical_refcnt[slot] == 0) {
		slab->alloc_mask = (uint8_t)(slab->alloc_mask & ~(1u << slot));
	}
}

#endif
