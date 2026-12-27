#ifndef MVS_UNIBIOS_H
#define MVS_UNIBIOS_H

#include <stdint.h>
#include "mvs/biosmenu.h"

/* UniBIOS 3.0-3.3 store their settings in the first three backup RAM
 * words. The emulator has already converted these to host byte order. */
enum {
	UNI3_SIGNATURE = 0x5632,
	UNI3_MVS = 0x8000,
	UNI3_REGION = 0x0003,
	UNI3_EUROPE = 2
};

typedef struct {
	uint16_t original;
	uint16_t mask;
} unibios_override_t;

static inline int unibios3_supported(int bios)
{
	return bios >= UNI_V33 && bios <= UNI_V30;
}

static inline uint16_t unibios3_settings(const uint16_t *sram)
{
	return sram[0] == UNI3_SIGNATURE ? sram[1] : UNI3_MVS | UNI3_EUROPE;
}

/* NJEMU's per-game settings use zero for Default. Leave an untouched
 * boot entirely to the BIOS, including initialization of fresh SRAM. */
static inline unibios_override_t unibios3_apply(uint16_t *sram, int region, int mode)
{
	unibios_override_t saved = { unibios3_settings(sram), 0 };
	uint16_t settings = saved.original;

	if (region >= 1 && region <= 3) {
		saved.mask |= UNI3_REGION;
		settings = (settings & ~UNI3_REGION) | (region - 1);
	}
	if (mode == 1 || mode == 2) {
		saved.mask |= UNI3_MVS;
		settings = (settings & ~UNI3_MVS) | (mode == 2 ? UNI3_MVS : 0);
	}
	if (saved.mask) {
		if (sram[0] != UNI3_SIGNATURE) {
			sram[0] = UNI3_SIGNATURE;
			sram[2] = 0x0100; /* UniBIOS 3.x power-on options */
		}
		sram[1] = settings;
	}
	return saved;
}

/* Restore only the overridden bits before writing NVRAM. Changes to
 * other BIOS settings and game data must survive an emulator restart. */
static inline void unibios3_restore(uint16_t *sram, unibios_override_t saved)
{
	if (saved.mask && sram[0] == UNI3_SIGNATURE)
		sram[1] = (sram[1] & ~saved.mask) | (saved.original & saved.mask);
}

#endif
