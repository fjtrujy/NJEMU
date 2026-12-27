#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>
#include "mvs/unibios.h"

int main(void)
{
	for (int bios = -1; bios <= BIOS_MAX; ++bios)
		assert(unibios3_supported(bios) == (bios == UNI_V30 || bios == UNI_V31 ||
			bios == UNI_V32 || bios == UNI_V33));

	/* The BIOS defaults to Europe/MVS even before initializing its SRAM. */
	uint16_t fresh[4] = {0, 0, 0, 0x1234};
	assert(unibios3_settings(fresh) == 0x8002);
	unibios_override_t saved = unibios3_apply(fresh, 0, 0);
	assert(!saved.mask && !fresh[0] && !fresh[1] && !fresh[2]);
	saved = unibios3_apply(fresh, 1, 1);
	assert(fresh[0] == 0x5632 && fresh[1] == 0 && fresh[2] == 0x0100);
	unibios3_restore(fresh, saved);
	assert(fresh[1] == 0x8002 && fresh[3] == 0x1234);

	/* Start with USA/AES and unrelated option bits set. Default is
	 * independent for each setting. A subsequent save must keep them. */
	const uint16_t original[] = {0x5632, 0x0431, 0x0155, 0x1234};
	for (int region = 0; region <= 3; ++region) {
		for (int mode = 0; mode <= 2; ++mode) {
			uint16_t sram[4];
			memcpy(sram, original, sizeof(sram));
			saved = unibios3_apply(sram, region, mode);
			assert((sram[1] & 3) == (region ? region - 1 : 1));
			assert((sram[1] >> 15) == (mode == 2));
			assert((sram[1] & 0x7ffc) == 0x0430);
			unibios3_restore(sram, saved);
			assert(memcmp(sram, original, sizeof(sram)) == 0);
		}
	}

	/* A game/BIOS write outside the overridden field must survive. */
	saved = unibios3_apply(fresh, 1, 0);
	fresh[1] = 0x0020;
	fresh[3] = 0xabcd;
	unibios3_restore(fresh, saved);
	assert(fresh[1] == 0x0022 && fresh[3] == 0xabcd);
	return 0;
}
