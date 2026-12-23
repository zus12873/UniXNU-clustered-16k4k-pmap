/*
 * Exact ARMv8.4 TLBI RVAE1IS range encoding used by clustered 16K-on-4K.
 *
 * Range bytes = (NUM + 1) * 2^(5 * SCALE + 1) * granule
 *
 * Xt layout (DDI 0487):
 *   [63:48] ASID
 *   [47:46] TG   01=4K, 10=16K, 11=64K
 *   [45:44] SCALE
 *   [43:39] NUM
 *   [38:37] TTL
 *   [36:0]  BaseADDR = VA >> (granule_shift - 4)?  Linux uses VA >> PAGE_SHIFT
 *           then stores in [36:0] after shifting VA by PAGE_SHIFT.
 */
#ifndef _ARM64_CLUSTERED_TLBI_H_
#define _ARM64_CLUSTERED_TLBI_H_

#include <stdint.h>

#define CLUSTERED_RTLBI_TG_4K   1u
#define CLUSTERED_RTLBI_TG_16K  2u
#define CLUSTERED_RTLBI_TG_64K  3u

static inline uint64_t
clustered_rtlbi_tg_from_shift(unsigned granule_shift)
{
	if (granule_shift == 12) {
		return CLUSTERED_RTLBI_TG_4K;
	}
	if (granule_shift == 14) {
		return CLUSTERED_RTLBI_TG_16K;
	}
	if (granule_shift == 16) {
		return CLUSTERED_RTLBI_TG_64K;
	}
	return 0;
}

#endif /* _ARM64_CLUSTERED_TLBI_H_ */
