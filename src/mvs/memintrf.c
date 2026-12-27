/******************************************************************************

	memintrf.c

	MVS Memory Interface Functions

******************************************************************************/

#include <fcntl.h>
#include <limits.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include "mvs.h"
#include "unibios.h"
#ifdef ADHOC
#include "common/adhoc.h"
#endif
#include "common/cache.h"
#include "mvs/processed_assets.h"
#ifdef COMMAND_LIST
#include "common/cmdlist.h"
#endif
#include "common/emulator_options.h"
#include "common/emulator_runtime.h"
#include "common/game_metadata.h"
#include "common/input_driver.h"
#include "common/loadrom.h"
#include "common/power_driver.h"
#include "common/runtime_paths.h"
#include "common/path_utils.h"
#include "common/ui_defs.h"
#include "common/ui_text_driver.h"
#include "common/video_driver.h"
#include "common/ui.h"
#include "common/config.h"
#include "common/memory_plan.h"
#include "common/memory_sizes.h"

#define M68K_AMASK M68K_ADDR_MASK
#define Z80_AMASK Z80_ADDR_MASK

#define READ_BYTE(mem, offset)							mem[offset ^ 1]
#define WRITE_BYTE(mem, offset, data)					mem[offset ^ 1] = data

#define READ_MIRROR_BYTE(mem, offset, amask)			mem[(offset & amask) ^ 1]
#define WRITE_MIRROR_BYTE(mem, offset, data, amask)		mem[(offset & amask) ^ 1] = data

/*
#define READ_WORD(mem, offset)							*(uint16_t *)&mem[offset]
#define WRITE_WORD(mem, offset, data)					*(uint16_t *)&mem[offset] = data
#define READ_MIRROR_WORD(mem, offset, amask)			*(uint16_t *)&mem[offset & amask]
#define WRITE_MIRROR_WORD(mem, offset, data, amask)		*(uint16_t *)&mem[offset & amask] = data
*/

/* thanks OrochiZ
#define READ_WORD(mem, offset)							mem[offset] | mem[offset + 1] << 8
#define WRITE_WORD(mem, offset, data)					mem[offset] = data & 0xff; mem[offset + 1] = (data >> 8) & 0xff
#define READ_MIRROR_WORD(mem, offset, amask)			mem[offset & amask] | mem[(offset & amask) + 1] << 8
#define WRITE_MIRROR_WORD(mem, offset, data, amask)		mem[offset & amask] = data & 0xFF; mem[(offset & amask) + 1] = (data >> 8) & 0xFF
*/

#define READ_WORD(mem, offset)							mem[offset] | mem[offset + 1] << 8
#define WRITE_WORD(mem, offset, data)					mem[offset] = data & 0xff; mem[offset + 1] = (data >> 8) & 0xff
#define READ_MIRROR_WORD(mem, offset, amask)			mem[offset & amask] | mem[(offset + 1) & amask ] << 8
#define WRITE_MIRROR_WORD(mem, offset, data, amask)		mem[offset & amask] = data & 0xff; mem[(offset + 1) & amask] = (data >> 8) & 0xff

#if defined(MVS_NATIVE_WORD_ACCESS)
#include "mvs/native_word_access.h"

#undef READ_WORD
#undef READ_MIRROR_WORD
#undef WRITE_MIRROR_WORD
#define READ_WORD(mem, offset) mvs_native_read_word(mem, offset)
#define READ_MIRROR_WORD(mem, offset, amask) mvs_native_read_mirrored_word(mem, offset, amask)
#define WRITE_MIRROR_WORD(mem, offset, data, amask) mvs_native_write_mirrored_word(mem, offset, data, amask)
#endif

#define str_cmp(s1, s2)		strncasecmp(s1, s2, strlen(s2))


enum
{
	REGION_CPU1 = 0,
	REGION_CPU2,
	REGION_GFX1,
	REGION_GFX2,
	REGION_GFX3,
	REGION_GFX4,
	REGION_SOUND1,
	REGION_SOUND2,
	REGION_USER1,
#if !RELEASE
	REGION_USER2,
#endif
	REGION_USER3,
	REGION_SKIP
};

#define MAX_CPU1ROM		8
#define MAX_CPU2ROM		8
#define MAX_GFX2ROM		4
#define MAX_GFX3ROM		16
#define MAX_SND1ROM		8
#define MAX_SND2ROM		8
#define MAX_USR1ROM		1
#define MAX_USR2ROM		1


/******************************************************************************
	Global Variables
******************************************************************************/

uint8_t *memory_region_cpu1;
uint8_t *memory_region_cpu2;
uint8_t *memory_region_gfx1;
uint8_t *memory_region_gfx2;
uint8_t *memory_region_gfx3;
uint8_t *memory_region_gfx4;
uint8_t *memory_region_sound1;
uint8_t *memory_region_sound2;
uint8_t *memory_region_user1;
#if !RELEASE
uint8_t *memory_region_user2;
#endif
uint8_t *memory_region_user3;

uint32_t memory_length_cpu1;
uint32_t memory_length_cpu2;
uint32_t memory_length_gfx1;
uint32_t memory_length_gfx2;
uint32_t memory_length_gfx3;
uint32_t memory_length_gfx4;
uint32_t memory_length_sound1;
uint32_t memory_length_sound2;
uint32_t memory_length_user1;
#if !RELEASE
uint32_t memory_length_user2;
#endif
uint32_t memory_length_user3;

uint8_t ALIGN16_DATA neogeo_memcard[NEOGEO_MEMCARD_SIZE];
uint8_t ALIGN16_DATA neogeo_ram[NEOGEO_RAM_SIZE];
uint16_t ALIGN16_DATA neogeo_sram16[NEOGEO_SRAM_SIZE];

int neogeo_machine_mode;

int disable_sound;
int use_parent_crom;
int use_parent_srom;
int use_parent_vrom;

static memory_plan_t mvs_memory_plan;
static int mvs_memory_plan_valid;
static memory_allocation_shape_t mvs_memory_shape;

static int configure_game_metadata(void)
{
	char path[PATH_MAX];
	game_metadata_t metadata = {0};
	game_metadata_entry_t entry;
	game_metadata_error_t error;

	if (!path_format(path, sizeof(path), "%s%s", launchDir, game_metadata_filename()))
		return 0;
	error = game_metadata_load(&metadata, path, GAME_METADATA_CORE_MVS);
	if (error != GAME_METADATA_OK)
	{
		printf("game metadata: cannot load %s: %s\n", path,
			game_metadata_error_string(error));
		return 0;
	}
	if (!game_metadata_find(&metadata, game_name, &entry))
	{
		printf("game metadata: MVS set %s is missing\n", game_name);
		game_metadata_unload(&metadata);
		return 0;
	}

	if (parent_name[0])
	{
		use_parent_crom = (entry.core_flags & GAME_METADATA_MVS_OWNS_CROM) == 0;
		use_parent_srom = (entry.core_flags & GAME_METADATA_MVS_OWNS_SROM) == 0;
		use_parent_vrom = (entry.core_flags & GAME_METADATA_MVS_OWNS_VROM) == 0;
	}
	else
	{
		use_parent_crom = 0;
		use_parent_srom = 0;
		use_parent_vrom = 0;
	}

	game_metadata_unload(&metadata);
	return 1;
}


/******************************************************************************
	Local Structures/Variables
******************************************************************************/

static struct rom_t cpu1rom[MAX_CPU1ROM];
static struct rom_t cpu2rom[MAX_CPU2ROM];
static struct rom_t gfx2rom[MAX_GFX2ROM];
static struct rom_t gfx3rom[MAX_GFX3ROM];
static struct rom_t snd1rom[MAX_SND1ROM];
static struct rom_t snd2rom[MAX_SND2ROM];
static struct rom_t usr1rom[MAX_USR1ROM];
#if !RELEASE
static struct rom_t usr2rom[MAX_USR2ROM];
#endif

static int num_cpu1rom;
static int num_cpu2rom;
static int num_gfx2rom;
static int num_gfx3rom;
static int num_snd1rom;
static int num_snd2rom;
static int num_usr1rom;
#if !RELEASE
static int num_usr2rom;
#endif

static int encrypt_cpu1;
static int encrypt_cpu2;
static int encrypt_snd1;
static int encrypt_gfx2;
static int encrypt_gfx3;
static int encrypt_usr1;

static uint32_t bios_amask;

static uint8_t *neogeo_sram;


/******************************************************************************
	Prototypes
******************************************************************************/

static uint16_t (*neogeo_protection_r)(uint32_t offset, uint16_t mem_mask);
static void (*neogeo_protection_w)(uint32_t offset, uint16_t data, uint16_t mem_mask);


/****************************************************************************
	Decode GFX
****************************************************************************/

/*------------------------------------------------------
	Decode sprite (SPR)
------------------------------------------------------*/

static void neogeo_decode_spr(uint8_t *mem, uint32_t length, uint8_t *usage)
{
	uint32_t tileno, numtiles = length / 128;

	for (tileno = 0; tileno < numtiles; tileno++)
	{
		uint8_t swap[128];
		uint8_t *gfxdata;
		int x,y;
		uint32_t pen;
		int opaque = 0;

		gfxdata = &mem[128 * tileno];

		memcpy(swap, gfxdata, 128);

		for (y = 0;y < 16;y++)
		{
			uint32_t dw, data;

			dw = 0;
			for (x = 0; x < 8; x++)
			{
				pen  = ((swap[64 + 4*y + 3] >> x) & 1) << 3;
				pen |= ((swap[64 + 4*y + 1] >> x) & 1) << 2;
				pen |= ((swap[64 + 4*y + 2] >> x) & 1) << 1;
				pen |= ((swap[64 + 4*y + 0] >> x) & 1) << 0;
				if (pen & 0x0f) opaque++;
				dw |= pen << 4*x;
			}

			data = ((dw & 0x0000000f) >>  0) | ((dw & 0x000000f0) <<  4)
				 | ((dw & 0x00000f00) <<  8) | ((dw & 0x0000f000) << 12)
				 | ((dw & 0x000f0000) >> 12) | ((dw & 0x00f00000) >>  8)
				 | ((dw & 0x0f000000) >>  4) | ((dw & 0xf0000000) >>  0);

			*(gfxdata++) = data >>  0;
			*(gfxdata++) = data >>  8;
			*(gfxdata++) = data >> 16;
			*(gfxdata++) = data >> 24;

			dw = 0;
			for (x = 0; x < 8; x++)
			{
				pen  = ((swap[4*y + 3] >> x) & 1) << 3;
				pen |= ((swap[4*y + 1] >> x) & 1) << 2;
				pen |= ((swap[4*y + 2] >> x) & 1) << 1;
				pen |= ((swap[4*y + 0] >> x) & 1) << 0;
				if (pen & 0x0f) opaque++;
				dw |= pen << 4*x;
			}

			data = ((dw & 0x0000000f) >>  0) | ((dw & 0x000000f0) <<  4)
				 | ((dw & 0x00000f00) <<  8) | ((dw & 0x0000f000) << 12)
				 | ((dw & 0x000f0000) >> 12) | ((dw & 0x00f00000) >>  8)
				 | ((dw & 0x0f000000) >>  4) | ((dw & 0xf0000000) >>  0);

			*(gfxdata++) = data >>  0;
			*(gfxdata++) = data >>  8;
			*(gfxdata++) = data >> 16;
			*(gfxdata++) = data >> 24;
		}

		if (opaque)
			*usage = (opaque == 256) ? SPRITE_OPAQUE : SPRITE_TRANSPARENT;
		else
			*usage = 0;
		usage++;
	}
}

/*------------------------------------------------------
	Decode fixed sprite (FIX)
------------------------------------------------------*/

#define decode_fix(n)				\
{									\
	tile = buf[n];					\
	*p++ = tile;					\
	if (tile & 0x0f) opaque++;		\
	if (tile >> 4) opaque++;		\
}

#if !RELEASE
void neogeo_decode_fix(uint8_t *mem, uint32_t length, uint8_t *usage)
#else
static void neogeo_decode_fix(uint8_t *mem, uint32_t length, uint8_t *usage)
#endif
{
	uint32_t i, j;
	uint8_t tile, opaque;
	uint8_t *p, buf[32];
	uint32_t *gfx = (uint32_t *)mem;

	for (i = 0; i < length; i += 32)
	{
		opaque  = 0;

		memcpy(buf, &mem[i], 32);
		p = &mem[i];

		for (j = 0; j < 8; j++)
		{
			decode_fix(j + 16);
			decode_fix(j + 24);
			decode_fix(j +  0);
			decode_fix(j +  8);
		}

		if (opaque)
			*usage = (opaque == 64) ? SPRITE_OPAQUE : SPRITE_TRANSPARENT;
		else
			*usage = 0;
		usage++;
	}

	for (i = 0; i < length/4; i++)
	{
		uint32_t dw = gfx[i];
		uint32_t data = ((dw & 0x0000000f) >>  0) | ((dw & 0x000000f0) <<  4)
				 | ((dw & 0x00000f00) <<  8) | ((dw & 0x0000f000) << 12)
				 | ((dw & 0x000f0000) >> 12) | ((dw & 0x00f00000) >>  8)
				 | ((dw & 0x0f000000) >>  4) | ((dw & 0xf0000000) >>  0);
		gfx[i] = data;
	}
}


/*------------------------------------------------------
	Build zoom tables
------------------------------------------------------*/

static int build_zoom_tables(void)
{
	uint8_t *zoomy_rom;
	uint8_t *skip_table;
	uint8_t *tile_table;
	uint8_t *skip_fullmode0;
	uint8_t *tile_fullmode0;
	uint8_t *skip_fullmode1;
	uint8_t *tile_fullmode1;
	int zoom_y;

	if ((memory_region_user3 = malloc(Z80_RAM_SIZE)) == NULL)
	{
		error_memory("REGION_USER3");
		return 0;
	}
	memset(memory_region_user3, 0, Z80_RAM_SIZE);

	skip_fullmode0 = &memory_region_user3[0x100*0x40*0];
	tile_fullmode0 = &memory_region_user3[0x100*0x40*1];
	skip_fullmode1 = &memory_region_user3[0x100*0x40*2];
	tile_fullmode1 = &memory_region_user3[0x100*0x40*3];

	for (zoom_y = 0; zoom_y < 0x100; zoom_y++)
	{
		int row = 0;
		int prev_tile = 0;
		int sprite_line = 0;
		int tile_size = 0;

		zoomy_rom  = &memory_region_gfx4[zoom_y << 8];
		skip_table = &skip_fullmode0[zoom_y << 6];
		tile_table = &tile_fullmode0[zoom_y << 6];

		while (sprite_line <= 0x200)
		{
			int tile = 0;

			if (sprite_line < 0x200)
			{
				int zoom_line = sprite_line & 0xff;
				int invert = sprite_line & 0x100;

				if (invert)
					zoom_line ^= 0xff;

				tile = zoomy_rom[zoom_line] >> 4;

				if (invert)
					tile ^= 0x1f;
			}

			if (sprite_line == 0)
			{
				prev_tile = tile;
			}
			if (prev_tile != tile || sprite_line == 0x200)
			{
				tile_table[row] = prev_tile << 1;
				prev_tile = tile;
				row++;
			}
			if (sprite_line != 0x200)
			{
				skip_table[row]++;
			}

			sprite_line++;
		}

		skip_table = &skip_fullmode0[zoom_y << 6];

		for (row = 0; row < 0x0f; row++)
		{
			if (skip_table[row] > 0x10)
				break;

			tile_size += skip_table[row];
		}

		skip_table[0x3f] = (zoom_y + 1) - tile_size;
	}

	for (zoom_y = 0; zoom_y < 0x100; zoom_y++)
	{
		int row = 0;
		int prev_tile = 0;
		int sprite_line = 0;

		zoomy_rom  = &memory_region_gfx4[zoom_y << 8];
		skip_table = &skip_fullmode1[zoom_y << 6];
		tile_table = &tile_fullmode1[zoom_y << 6];

		while (sprite_line <= 0x200)
		{
			int tile = 0;

			if (sprite_line < 0x200)
			{
				int zoom_line = sprite_line & 0xff;
				int invert = sprite_line & 0x100;

				if (invert)
					zoom_line ^= 0xff;

				zoom_line %= (zoom_y + 1) << 1;
				if (zoom_line >= (zoom_y + 1))
				{
					zoom_line = ((zoom_y + 1) << 1) - 1 - zoom_line;
					invert = !invert;
				}

				tile = zoomy_rom[zoom_line] >> 4;

				if (invert)
					tile ^= 0x1f;
			}

			if (sprite_line == 0)
			{
				prev_tile = tile;
			}
			if (prev_tile != tile || sprite_line == 0x200)
			{
				tile_table[row] = prev_tile << 1;
				prev_tile = tile;

				if (row != 0 && (tile == 0 || skip_table[row] == 0))
					break;

				if (zoom_y == 0 && row == 2)
					break;

				row++;
			}
			if (sprite_line != 0x200)
			{
				skip_table[row]++;
			}

			sprite_line++;
		}
	}

	return 1;
}


/******************************************************************************
	ROM Loading
******************************************************************************/

/*--------------------------------------------------------
	CPU1 (M68000 program ROM)
--------------------------------------------------------*/

static int load_rom_cpu1(void)
{
	int i;
    int64_t res;
	char fname[32], *parent;

	if ((memory_region_cpu1 = malloc(memory_length_cpu1)) == NULL)
	{
		error_memory("REGION_CPU1");
		return 0;
	}
	memset(memory_region_cpu1, 0, memory_length_cpu1);

	parent = strlen(parent_name) ? parent_name : NULL;

	for (i = 0; i < num_cpu1rom; )
	{
		int irrmaze_legacy_program = 0;

		strcpy(fname, cpu1rom[i].name);
		res = file_open(game_name, parent, cpu1rom[i].crc, fname);

		/* Older Irritating Maze sets store the same 2 MiB program image with
		 * its 1 MiB halves already in the order expected by the CPU. */
		if (res < 0
		&& strcmp(game_name, "irrmaze") == 0
		&& cpu1rom[i].crc == 0x4c2ff660)
		{
			strcpy(fname, "236-p1.bin");
			res = file_open(game_name, parent, 0x6d536c6e, fname);
			irrmaze_legacy_program = (res >= 0);
		}

		if (res < 0)
		{
			if (res == ROM_FILE_OPEN_NOT_FOUND)
				error_file(fname);
			else
				error_crc(fname);
			return 0;
		}

		msg_printf(TEXT(LOADING), fname);

		if (irrmaze_legacy_program)
		{
			file_read(memory_region_cpu1, memory_length_cpu1);
			i++;
			while (i < num_cpu1rom && cpu1rom[i].type == ROM_CONTINUE)
				i++;
		}
		else
		{
			i = rom_load(cpu1rom, memory_region_cpu1, i, num_cpu1rom);
		}

		file_close();
	}

	if (encrypt_cpu1)
	{
		res = 1;
		msg_printf(TEXT(DECRYPTING));
		switch (machine_init_type)
		{
		case INIT_kof99:    kof99_decrypt_68k();          break;
		case INIT_garou:    garou_decrypt_68k();          break;
		case INIT_garouh:   garouh_decrypt_68k();         break;
		case INIT_mslug3:   mslug3_decrypt_68k();         break;
		case INIT_kof2000:  kof2000_decrypt_68k();        break;

		case INIT_kof98:    res = kof98_decrypt_68k();    break;
		case INIT_kof2002:  res = kof2002_decrypt_68k();  break;
		case INIT_mslug5:   res = mslug5_decrypt_68k();   break;
		case INIT_svc:      res = svc_px_decrypt();       break;
		case INIT_samsho5:  res = samsho5_decrypt_68k();  break;
		case INIT_kof2003:  res = kof2003_decrypt_68k();  break;
		case INIT_kof2003h: res = kof2003h_decrypt_68k(); break;
		case INIT_samsh5sp: res = samsh5sp_decrypt_68k(); break;
		case INIT_matrim:   res = matrim_decrypt_68k();   break;

		case INIT_ms5pcb:   res = mslug5_decrypt_68k();   break;
		case INIT_svcpcb:   res = svc_px_decrypt();       break;
		case INIT_kf2k3pcb: res = kf2k3pcb_decrypt_68k(); break;

#if !RELEASE
		case INIT_kof96ep:  kof96ep_px_decrypt();         break;
		case INIT_cthd2k3a: res = cthd2k3a_px_decrypt();  break;
		case INIT_kof2002b: res = kof2002_decrypt_68k();  break;
		case INIT_kf2k2pls: res = kof2002_decrypt_68k();  break;
		case INIT_kf2k2plc: res = kof2002_decrypt_68k();  break;
		case INIT_kf2k2mp:  res = kf2k2mp_px_decrypt();   break;
		case INIT_kf2k2mp2: res = kf2k2mp2_px_decrypt();  break;
		case INIT_svcboot:  res = svcboot_px_decrypt();   break;
		case INIT_svcplus:  res = svcplus_px_decrypt();   break;
		case INIT_svcplusa: res = svcplusa_px_decrypt();  break;
		case INIT_svcsplus: res = svcsplus_px_decrypt();  break;
		case INIT_samsho5b: res = samsho5b_px_decrypt();  break;
		case INIT_kf2k3bl:  res = kf2k3bl_px_decrypt();   break;
		case INIT_kf2k3pl:  res = kf2k3pl_px_decrypt();   break;
		case INIT_kf2k3upl: kf2k3upl_px_decrypt();        break;
		case INIT_kog:      res = kog_px_decrypt();       break;
		case INIT_kof97oro: res = kof97oro_px_decode();   break;
		case INIT_kof10th:  res = kof10th_px_decrypt();   break;
		case INIT_kf10thep: res = kf10thep_px_decrypt();  break;
		case INIT_kf2k5uni: res = kf2k5uni_px_decrypt();  break;
		case INIT_kof2k4se: res = kof2k4se_px_decrypt();  break;
		case INIT_kf2k4pls: res = kf2k4pls_px_decrypt();  break;
		case INIT_lans2004: res = lans2004_px_decrypt();  break;
		case INIT_matrimbl: res = matrim_decrypt_68k();   break;
#endif

		default: res = 0;
		}

		if (res == 0)
		{
			msg_printf(TEXT(COULD_NOT_ALLOCATE_MEMORY_FOR_DECRYPT_ROM));
			msg_printf(TEXT(PRESS_ANY_BUTTON2));
			pad_wait_press(PAD_WAIT_INFINITY);
			Loop = LOOP_BROWSER;
			return 0;
		}
	}

	neogeo_ngh = m68000_read_memory_16(0x0108);

	return 1;
}

/*--------------------------------------------------------
	CPU2 (Z80 program ROM)
--------------------------------------------------------*/

static int load_rom_cpu2(void)
{
	int i;
    int64_t res;
	char fname[32], *parent;

	if ((memory_region_cpu2 = malloc(memory_length_cpu2)) == NULL)
	{
		error_memory("REGION_CPU2");
		return 0;
	}
	memset(memory_region_cpu2, 0, memory_length_cpu2);

	parent = strlen(parent_name) ? parent_name : (char *)"neogeo";

	for (i = 0; i < num_cpu2rom; )
	{
		strcpy(fname, cpu2rom[i].name);
		if ((res = file_open(game_name, parent, cpu2rom[i].crc, fname)) < 0)
		{
			if (res == ROM_FILE_OPEN_NOT_FOUND)
				error_file(fname);
			else
				error_crc(fname);
			return 0;
		}

		msg_printf(TEXT(LOADING), fname);

		i = rom_load(cpu2rom, memory_region_cpu2, i, num_cpu2rom);

		file_close();
	}

	if (encrypt_cpu2)
	{
		msg_printf(TEXT(DECRYPTING));
		switch (machine_init_type)
		{
		case INIT_kof2000:
		case INIT_kof2000n:
		case INIT_kof2001:
		case INIT_kof2002:
		case INIT_mslug5:
		case INIT_svc:
		case INIT_samsho5:
		case INIT_kof2003:
		case INIT_kof2003h:
		case INIT_samsh5sp:
		case INIT_pnyaa:
		case INIT_mslug4:
		case INIT_rotd:
		case INIT_matrim:
		case INIT_ms5pcb:
		case INIT_svcpcb:
		case INIT_kf2k3pcb:
		case INIT_jockeygp:
#if RELEASE
			neogeo_cmc50_m1_decrypt();
			break;
#endif
#if !RELEASE
		case INIT_kf2k2pls:
		case INIT_kf2k2mp:
		case INIT_kf2k2mp2:
		case INIT_ms5plus:
		case INIT_ms4plus:
		case INIT_kf2k1pls:
		case INIT_kf2k1pa:
		case INIT_kof2002b:
		case INIT_kf2k2plc:
		case INIT_mslug5b:
			neogeo_cmc50_m1_decrypt();
			break;
		case INIT_cthd2003:
		case INIT_cthd2k3a:
		case INIT_ct2k3sp:
		case INIT_ct2k3sa:
			cthd2003_mx_decrypt();
			break;

		case INIT_kf2k5uni:
			kf2k5uni_mx_decrypt();
			break;

		case INIT_matrimbl:
			matrimbl_mx_decrypt();
			break;
#endif
		}
	}

	memcpy(memory_region_cpu2, &memory_region_cpu2[0x10000], 0x10000);

	return 1;
}

/*--------------------------------------------------------
	GFX1 (System FIX sprite ROM)
--------------------------------------------------------*/

static int load_rom_gfx1(void)
{
	int64_t res;
	char fname[32];

	if ((memory_region_gfx1 = malloc(memory_length_gfx1)) == NULL)
	{
		error_memory("REGION_GFX1");
		return 0;
	}
	memset(memory_region_gfx1, 0, memory_length_gfx1);

	strcpy(fname, sfix_name);
	if ((res = file_open(game_name, bios_zip, sfix_crc, fname)) < 0)
	{
		if (res == ROM_FILE_OPEN_NOT_FOUND)
			error_file(fname);
		else
			error_crc(fname);
		return 0;
	}

	msg_printf(TEXT(LOADING), fname);
	file_read(memory_region_gfx1, memory_length_gfx1);
	file_close();

	neogeo_decode_fix(memory_region_gfx1, memory_length_gfx1, gfx_pen_usage[0]);

	return 1;
}

/*--------------------------------------------------------
	GFX2 (FIX sprite ROM)
--------------------------------------------------------*/

static int load_rom_gfx2(void)
{
	if ((memory_region_gfx2 = malloc(memory_length_gfx2)) == NULL)
	{
		error_memory("REGION_GFX2");
		return 0;
	}
	memset(memory_region_gfx2, 0, memory_length_gfx2);

	if (encrypt_gfx2)
	{
		int32_t fd = mvs_processed_asset_open(MVS_PROCESSED_SROM);

		if (fd >= 0)
		{
			msg_printf(TEXT(LOADING_DECRYPTED_GFX2_ROM));
			{ ssize_t io_result = read(fd, memory_region_gfx2, memory_length_gfx2); (void)io_result; }
			close(fd);
		}
		else
		{
			if (mvs_processed_asset_zip_read(MVS_PROCESSED_SROM, "srom",
				memory_region_gfx2, memory_length_gfx2) != memory_length_gfx2)
			{
				error_file("processed/srom");
				return 0;
			}
			msg_printf(TEXT(LOADING_DECRYPTED_GFX2_ROM));
		}
	}
	else
	{
		int i;
        int64_t res;
		char fname[32], *parent;

		parent = strlen(parent_name) ? parent_name : (char *)bios_zip;

		for (i = 0; i < num_gfx2rom; )
		{
			strcpy(fname, gfx2rom[i].name);
			if ((res = file_open(game_name, parent, gfx2rom[i].crc, fname)) < 0)
			{
				if (res == ROM_FILE_OPEN_NOT_FOUND)
					error_file(fname);
				else
					error_crc(fname);
				return 0;
			}

			msg_printf(TEXT(LOADING), fname);

			i = rom_load(gfx2rom, memory_region_gfx2, i, num_gfx2rom);

			file_close();
		}

#if !RELEASE
		switch (machine_init_type)
		{
		case INIT_cthd2003: cthd2003_sx_decrypt(); break;
		case INIT_cthd2k3a: cthd2003_sx_decrypt(); break;
		case INIT_ct2k3sp:  cthd2003_sx_decrypt(); break;
		case INIT_kf2k1pa:  kf2k1pa_sx_decrypt();  break;
		case INIT_kf2k5uni: kf2k5uni_sx_decrypt(); break;
		case INIT_kf10thep: kf10thep_sx_decrypt(); break;
		}
#endif
	}

	neogeo_decode_fix(memory_region_gfx2, memory_length_gfx2, gfx_pen_usage[1]);

	return 1;
}

/*--------------------------------------------------------
	GFX3 processed C-ROM loader
--------------------------------------------------------*/

static int load_processed_gfx3(void)
{
	char version[8] = {0};
	size_t usage_size = memory_length_gfx3 / 128;

	msg_printf(TEXT(LOADING_CACHE_INFORMATION_DATA));
	if (!mvs_processed_info_read(version, gfx_pen_usage[2], usage_size))
	{
		error_file("processed/cache_info");
		return 0;
	}
	if (strcmp(version, "MVS_" CACHE_VERSION) != 0)
	{
		msg_printf(TEXT(UNSUPPORTED_VERSION_OF_CACHE_FILE), version[5], version[6]);
		msg_printf(TEXT(CURRENT_REQUIRED_VERSION_IS_x));
		msg_printf(TEXT(PLEASE_REBUILD_CACHE_FILE));
		return 0;
	}

	if (!mvs_processed_crom_read(memory_region_gfx3, memory_length_gfx3))
	{
		error_file("processed/crom");
		return 0;
	}
	return 1;
}

/*--------------------------------------------------------
	GFX3 (OBJ sprite ROM)
--------------------------------------------------------*/

static int load_rom_gfx3(void)
{
#if USE_CACHE
	int use_streaming = encrypt_gfx3 || (option_sound_enable && disable_sound);
#else
	int use_streaming = 0;
#endif

	if (!use_streaming && mvs_memory_plan_valid &&
		mvs_memory_plan.gfx_fully_resident &&
		mvs_memory_plan.gfx_cache_bytes >= memory_length_gfx3)
	{
		memory_allocation_shape_release_reserve(&mvs_memory_shape);
		memory_region_gfx3 = mvs_memory_shape.gfx_memory;
		mvs_memory_shape.gfx_memory = NULL;

		if (memory_region_gfx3 != NULL)
		{
			int i;
            int64_t res;
			char fname[32], *parent;

			memset(memory_region_gfx3, 0, memory_length_gfx3);

			if (encrypt_gfx3)
			{
				/* Encrypted C-ROM sets are converted offline. The processed crom is
				 * already decrypted and decoded, so full-resident mode must consume
				 * that asset just like the streaming cache path does. */
				if (!load_processed_gfx3()) return 0;
			}
			else
			{
				parent = strlen(parent_name) ? parent_name : NULL;

				for (i = 0; i < num_gfx3rom; )
				{
					strcpy(fname, gfx3rom[i].name);
					if ((res = file_open(game_name, parent, gfx3rom[i].crc, fname)) < 0)
					{
						if (res == ROM_FILE_OPEN_NOT_FOUND)
							error_file(fname);
						else
							error_crc(fname);
						return 0;
					}

					msg_printf(TEXT(LOADING), fname);

					i = rom_load(gfx3rom, memory_region_gfx3, i, num_gfx3rom);

					file_close();
				}

				neogeo_decode_spr(memory_region_gfx3, memory_length_gfx3, gfx_pen_usage[2]);
			}
			return 1;
		}

		msg_printf(TEXT(COULD_NOT_ALLOCATE_MEMORY_FOR_SPRITE_DATA));
		msg_printf(TEXT(TRY_TO_USE_SPRITE_CACHE));
	}

#if USE_CACHE
	memory_allocation_shape_release_reserve(&mvs_memory_shape);
	if (!mvs_memory_plan_valid)
	{
		msg_printf(TEXT(PRESS_ANY_BUTTON2));
		pad_wait_press(PAD_WAIT_INFINITY);
		Loop = LOOP_BROWSER;
		return 0;
	}

	{
		void *gfx_memory = mvs_memory_shape.gfx_memory;
		void *pcm_memory = mvs_memory_shape.pcm_memory;
		mvs_memory_shape.gfx_memory = NULL;
		mvs_memory_shape.pcm_memory = NULL;
		if (cache_start(&mvs_memory_plan, gfx_memory, pcm_memory) == 0)
		{
			msg_printf(TEXT(PRESS_ANY_BUTTON2));
			pad_wait_press(PAD_WAIT_INFINITY);
			Loop = LOOP_BROWSER;
			return 0;
		}
	}

	return 1;
#else
	memory_allocation_shape_release(&mvs_memory_shape);
	msg_printf(TEXT(MEMORY_NOT_ENOUGH));
	Loop = LOOP_BROWSER;
	return 0;
#endif
}

/*--------------------------------------------------------
	GFX4 (lo ROM)
--------------------------------------------------------*/

static int load_rom_gfx4(void)
{
	int64_t res;
	char fname[32];

	if ((memory_region_gfx4 = malloc(memory_length_gfx4)) == NULL)
	{
		error_memory("REGION_GFX4");
		return 0;
	}
	memset(memory_region_gfx4, 0, memory_length_gfx4);

	strcpy(fname, lorom_name);
	if ((res = file_open(game_name, bios_zip, lorom_crc, fname)) < 0)
	{
		if (res == ROM_FILE_OPEN_NOT_FOUND)
			error_file(fname);
		else
			error_crc(fname);
		return 0;
	}

	msg_printf(TEXT(LOADING), fname);
	file_read(memory_region_gfx4, memory_length_gfx4);
	file_close();

	return build_zoom_tables();
}


/*--------------------------------------------------------
	SOUND1 (YM2610 ADPCM-A ROM)
--------------------------------------------------------*/

static int load_rom_sound1(void)
{
	int cache_candidate;

	if (!option_sound_enable)
	{
		memory_length_sound1 = 0;
		return 1;
	}

#if USE_CACHE
	cache_candidate = disable_sound;
#else
	cache_candidate = 0;
#endif
	if (cache_candidate && (!mvs_memory_plan_valid ||
		!mvs_memory_plan.pcm_fully_resident ||
		mvs_memory_plan.pcm_cache_bytes < memory_length_sound1 ||
		memory_length_sound2 != 0))
	{
		return 1;
	}

	if (cache_candidate)
	{
		/* The retained reserve exists to protect loader/cache setup allocations.
		 * Once the final PCM buffer is committed, make that reserve available to
		 * file/zip I/O instead of keeping it artificially occupied. */
		memory_allocation_shape_release_reserve(&mvs_memory_shape);
		memory_region_sound1 = mvs_memory_shape.pcm_memory;
		mvs_memory_shape.pcm_memory = NULL;
	}
	else
	{
		memory_region_sound1 = malloc(memory_length_sound1);
	}

	if (memory_region_sound1 == NULL)
	{
		if (cache_candidate)
		{
			/* The empirical shape may choose streaming PCM instead. */
			return 1;
		}

		error_memory("REGION_SOUND1");
		return 0;
	}

	/* The PCM is resident now: the planned cache buffer was committed or, in a
	 * no-cache build, the whole region was allocated. Keep sound enabled. */
	disable_sound = 0;

	memset(memory_region_sound1, 0, memory_length_sound1);

	if (encrypt_snd1)
	{
		int32_t fd = mvs_processed_asset_open(MVS_PROCESSED_VROM);

		if (fd >= 0)
		{
			msg_printf(TEXT(LOADING_DECRYPTED_SOUND1_ROM));
			{ ssize_t io_result = read(fd, memory_region_sound1, memory_length_sound1); (void)io_result; }
			close(fd);
		}
		else
		{
			if (mvs_processed_asset_zip_read(MVS_PROCESSED_VROM, "vrom",
				memory_region_sound1, memory_length_sound1) != memory_length_sound1)
			{
				error_file("processed/vrom");
				return 0;
			}
			msg_printf(TEXT(LOADING_DECRYPTED_SOUND1_ROM));
		}
	}
	else
	{
		int i;
        int64_t res;
		char fname[32], *parent;

		parent = strlen(parent_name) ? parent_name : NULL;

		for (i = 0; i < num_snd1rom; )
		{
			strcpy(fname, snd1rom[i].name);
			if ((res = file_open(game_name, parent, snd1rom[i].crc, fname)) < 0)
			{
				if (res == ROM_FILE_OPEN_NOT_FOUND)
					error_file(fname);
				else
					error_crc(fname);
				return 0;
			}

			msg_printf(TEXT(LOADING), fname);

			i = rom_load(snd1rom, memory_region_sound1, i, num_snd1rom);

			file_close();
		}
	}

	if (cache_candidate)
		msg_printf(TEXT(CACHE_USAGE_PCM),
			memory_length_sound1 / 1024, memory_length_sound1 / 1024);

	return 1;
}

/*--------------------------------------------------------
	SOUND2 (YM2610 Delta-T PCM ROM)
--------------------------------------------------------*/

static int load_rom_sound2(void)
{
	int i;
    int64_t res;
	char fname[32], *parent;

	if (memory_length_sound2 == 0 || !option_sound_enable || disable_sound)
	{
		memory_length_sound2 = 0;
		return 1;
	}

	if ((memory_region_sound2 = malloc(memory_length_sound2)) == NULL)
	{
		error_memory("REGION_SOUND2");
		return 0;
	}
	memset(memory_region_sound2, 0, memory_length_sound2);

	parent = strlen(parent_name) ? parent_name : NULL;

	for (i = 0; i < num_snd2rom; )
	{
		strcpy(fname, snd2rom[i].name);
		if ((res = file_open(game_name, parent, snd2rom[i].crc, fname)) < 0)
		{
			if (res == ROM_FILE_OPEN_NOT_FOUND)
				error_file(fname);
			else
				error_crc(fname);
			return 0;
		}

		msg_printf(TEXT(LOADING), fname);

		i = rom_load(snd2rom, memory_region_sound2, i, num_snd2rom);

		file_close();
	}

	return 1;
}

/*--------------------------------------------------------
	USER1 (M68000 BIOS ROM)
--------------------------------------------------------*/

/* Some cartridges and PCBs supply a private BIOS regardless of the
 * selection in the browser. Do not interpret their SRAM as UniBIOS. */
int mvs_uses_unibios3(void)
{
	return !num_usr1rom && machine_init_type != INIT_ms5pcb &&
		machine_init_type != INIT_svcpcb && machine_init_type != INIT_kf2k3pcb &&
		machine_init_type != INIT_jockeygp && unibios3_supported(neogeo_bios);
}

static int load_rom_user1(int reload)
{
	int64_t res;
	char fname[32];
	char *parent;
	uint32_t patch = 0;

	if (!reload)
	{
		if ((memory_region_user1 = malloc(memory_length_user1)) == NULL)
		{
			error_memory("REGION_USER1");
			return 0;
		}
		memset(memory_region_user1, 0, memory_length_user1);
	}

	parent = strlen(parent_name) ? parent_name : (char *)"neogeo";

	if (!num_usr1rom)
	{
		patch = bios_patch_address[neogeo_bios];

		strcpy(fname, bios_name[neogeo_bios]);
		if ((res = file_open(game_name, bios_zip, bios_crc[neogeo_bios], fname)) < 0)
		{
			if (res == ROM_FILE_OPEN_NOT_FOUND)
				error_file(fname);
			else
				error_crc(fname);
			neogeo_bios = -1;
			return 0;
		}
		if (!reload) msg_printf(TEXT(LOADING_BIOS), fname, bios_name[neogeo_bios]);
		file_read(memory_region_user1, memory_length_user1);
		file_close();
	}
	else if (!reload)
	{
		if (!strcmp(game_name, "irrmaze")) patch = 0x010d8c;

		strcpy(fname, usr1rom[0].name);
		if ((res = file_open(game_name, parent, usr1rom[0].crc, fname)) < 0)
		{
			if (res == ROM_FILE_OPEN_NOT_FOUND)
				error_file(fname);
			else
				error_crc(fname);
			return 0;
		}

		msg_printf(TEXT(LOADING), fname);

		file_read(memory_region_user1, memory_length_user1);
		file_close();

		if (encrypt_usr1)
		{
			if (machine_init_type == INIT_kf2k3pcb)
			{
				if (kf2k3pcb_sp1_decrypt() == 0)
				{
					msg_printf(TEXT(COULD_NOT_ALLOCATE_MEMORY_FOR_DECRYPT_ROM));
					msg_printf(TEXT(PRESS_ANY_BUTTON2));
					pad_wait_press(PAD_WAIT_INFINITY);
					Loop = LOOP_BROWSER;
					return 0;
				}
			}
		}
	}

	bios_amask = memory_length_user1 - 1;

	if (patch)
	{
		uint16_t *mem16 = (uint16_t *)memory_region_user1;
		uint16_t value;

		if (!neogeo_region)
			value = mem16[0x00400 >> 1] & 0x03;
		else
			value = neogeo_region - 1;

		if (!neogeo_machine_mode)
			value |= mem16[0x00400 >> 1] & 0x8000;
		else
			value |= (neogeo_machine_mode - 1) ? 0x8000 : 0;

		mem16[0x00400 >> 1] = value;
		mem16[(patch + 0) >> 1] = 0x4e71;
		mem16[(patch + 2) >> 1] = 0x4e71;
	}

	return 1;
}

/*--------------------------------------------------------
	USER2 (for kof10th/kf10thep only)
--------------------------------------------------------*/

#if !RELEASE
static int load_rom_user2(void)
{
	int i;
    int64_t res;
	char fname[32], *parent;

	if (memory_length_user2 == 0)
	{
		return 1;
	}

	if ((memory_region_user2 = malloc(memory_length_user2)) == NULL)
	{
		error_memory("REGION_USER2");
		return 0;
	}
	memset(memory_region_user2, 0, memory_length_user2);

	parent = strlen(parent_name) ? parent_name : NULL;

	for (i = 0; i < num_usr2rom; )
	{
		strcpy(fname, usr2rom[i].name);
		if ((res = file_open(game_name, parent, usr2rom[i].crc, fname)) < 0)
		{
			if (res == ROM_FILE_OPEN_NOT_FOUND)
				error_file(fname);
			else
				error_crc(fname);
			return 0;
		}

		msg_printf(TEXT(LOADING), fname);

		i = rom_load(usr2rom, memory_region_user2, i, num_usr2rom);

		file_close();
	}

	return 1;
}
#endif

/*--------------------------------------------------------
	Analyze ROM Information from Database
--------------------------------------------------------*/

static int load_rom_info(const char *game_name)
{
	int32_t fd;
	const char *rominfo_name = game_name;
	char path[PATH_MAX];
	char *buf;
	char linebuf[256];
	int i;
    off_t size;
	int rom_start = 0;
	int region = 0;

	num_cpu1rom = 0;
	num_cpu2rom = 0;
	num_gfx2rom = 0;
	num_gfx3rom = 0;
	num_snd1rom = 0;
	num_snd2rom = 0;
	num_usr1rom = 0;
#if !RELEASE
	num_usr2rom = 0;
#endif

	encrypt_cpu1 = 0;
	encrypt_cpu2 = 0;
	encrypt_snd1 = 0;
	encrypt_gfx2 = 0;
	encrypt_gfx3 = 0;
	encrypt_usr1 = 0;

	disable_sound = 0;

	/* Keep the legacy public set name used by the game list/cache table while
	 * accepting the newer rominfo name for Fatal Fury Special set 2. */
	if (strcmp(game_name, "fatfursa") == 0)
		rominfo_name = "fatfurspa";

	if (!path_format(path, sizeof(path), "%srominfo.mvs", launchDir)) return 0;

	if ((fd = open(path, O_RDONLY, 0777)) >= 0)
	{
		size = lseek(fd, 0, SEEK_END);
		lseek(fd, 0, SEEK_SET);

		if ((buf = (char *)malloc(size)) == NULL)
		{
			close(fd);
			return 3;	// Quick and dirty
		}

		{ ssize_t io_result = read(fd, buf, size); (void)io_result; }
		close(fd);

		i = 0;
		while (i < size)
		{
			char *p = &buf[i];

			while (buf[i] != '\n' && buf[i] != EOF)
				i++;

			buf[i++] = '\0';

			strcpy(linebuf, p);
			strcat(linebuf, "\n");

			if (linebuf[0] == '/' && linebuf[1] == '/')
				continue;

			if (linebuf[0] != '\t')
			{
				if (linebuf[0] == '\r' || linebuf[0] == '\n')
			{
				// Newline
				continue;
				}
				else if (str_cmp(linebuf, "FILENAME(") == 0)
				{
					char *name, *parent;
					char *machine, *input, *init, *rotate;

					strtok(linebuf, " ");
					name    = strtok(NULL, " ,");
					parent  = strtok(NULL, " ,");
					machine = strtok(NULL, " ,");
					input   = strtok(NULL, " ,");
					init    = strtok(NULL, " ,");
					rotate  = strtok(NULL, " ");

					if (strcasecmp(name, rominfo_name) == 0)
					{
						if (str_cmp(parent, "neogeo") == 0)
						{
							parent_name[0] = '\0';
						}
						else if (str_cmp(parent, "pcb") == 0)
						{
							parent_name[0] = '\0';
						}
						else
						{
							strcpy(parent_name, parent);
						}

						sscanf(machine, "%d", &machine_driver_type);
						sscanf(input, "%d", &machine_input_type);
						sscanf(init, "%d", &machine_init_type);
						sscanf(rotate, "%d", &machine_screen_type);
						rom_start = 1;
					}
				}
				else if (rom_start && str_cmp(linebuf, "END") == 0)
				{
					free(buf);
					return 0;
				}
			}
			else if (rom_start)
			{
				if (str_cmp(&linebuf[1], "REGION(") == 0)
				{
					char *size, *type, *flag;
					int encrypted = 0;

					strtok(&linebuf[1], " ");
					size = strtok(NULL, " ,");
					type = strtok(NULL, " ,");
					flag = strtok(NULL, " ");

					if (strstr(flag, "SOUND_DISABLE")) disable_sound = 1;
					if (strstr(flag, "ENCRYPTED")) encrypted = 1;

					if (strcmp(type, "CPU1") == 0)
					{
						sscanf(size, "%" SCNx32, &memory_length_cpu1);
						encrypt_cpu1 = encrypted;
						region = REGION_CPU1;
					}
					else if (strcmp(type, "CPU2") == 0)
					{
						sscanf(size, "%" SCNx32, &memory_length_cpu2);
						encrypt_cpu2 = encrypted;
						region = REGION_CPU2;
					}
					else if (strcmp(type, "GFX2") == 0)
					{
						sscanf(size, "%" SCNx32, &memory_length_gfx2);
						encrypt_gfx2 = encrypted;
						region = REGION_GFX2;
					}
					else if (strcmp(type, "GFX3") == 0)
					{
						sscanf(size, "%" SCNx32, &memory_length_gfx3);
						encrypt_gfx3 = encrypted;
						region = REGION_GFX3;
					}
					else if (strcmp(type, "SOUND1") == 0)
					{
						sscanf(size, "%" SCNx32, &memory_length_sound1);
						encrypt_snd1 = encrypted;
						region = REGION_SOUND1;
					}
					else if (strcmp(type, "SOUND2") == 0)
					{
						sscanf(size, "%" SCNx32, &memory_length_sound2);
						region = REGION_SOUND2;
					}
					else if (strcmp(type, "USER1") == 0)
					{
						sscanf(size, "%" SCNx32, &memory_length_user1);
						encrypt_usr1 = encrypted;
						region = REGION_USER1;
					}
#if !RELEASE
					else if (strcmp(type, "USER2") == 0)
					{
						sscanf(size, "%" SCNx32, &memory_length_user2);
						region = REGION_USER2;
					}
#endif
					else
					{
						region = REGION_SKIP;
					}
				}
				else if (str_cmp(&linebuf[1], "ROM(") == 0)
				{
					char *type, *name, *offset, *length, *crc;

					strtok(&linebuf[1], " ");
					type   = strtok(NULL, " ,");
					if (type[0] != '1')
						name = strtok(NULL, " ,");
					else
						name = NULL;
					offset = strtok(NULL, " ,");
					length = strtok(NULL, " ,");
					crc    = strtok(NULL, " ");

					switch (region)
					{
					case REGION_CPU1:
						sscanf(type, "%" SCNx32, &cpu1rom[num_cpu1rom].type);
						sscanf(offset, "%" SCNx32, &cpu1rom[num_cpu1rom].offset);
						sscanf(length, "%" SCNx32, &cpu1rom[num_cpu1rom].length);
						sscanf(crc, "%" SCNx32, &cpu1rom[num_cpu1rom].crc);
						if (name) strcpy(cpu1rom[num_cpu1rom].name, name);
						cpu1rom[num_cpu1rom].group = 0;
						cpu1rom[num_cpu1rom].skip = 0;
						num_cpu1rom++;
						break;

					case REGION_CPU2:
						sscanf(type, "%" SCNx32, &cpu2rom[num_cpu2rom].type);
						sscanf(offset, "%" SCNx32, &cpu2rom[num_cpu2rom].offset);
						sscanf(length, "%" SCNx32, &cpu2rom[num_cpu2rom].length);
						sscanf(crc, "%" SCNx32, &cpu2rom[num_cpu2rom].crc);
						if (name) strcpy(cpu2rom[num_cpu2rom].name, name);
						cpu2rom[num_cpu2rom].group = 0;
						cpu2rom[num_cpu2rom].skip = 0;
						num_cpu2rom++;
						break;

					case REGION_GFX2:
						sscanf(type, "%" SCNx32, &gfx2rom[num_gfx2rom].type);
						sscanf(offset, "%" SCNx32, &gfx2rom[num_gfx2rom].offset);
						sscanf(length, "%" SCNx32, &gfx2rom[num_gfx2rom].length);
						sscanf(crc, "%" SCNx32, &gfx2rom[num_gfx2rom].crc);
						if (name) strcpy(gfx2rom[num_gfx2rom].name, name);
						gfx2rom[num_gfx2rom].group = 0;
						gfx2rom[num_gfx2rom].skip = 0;
						num_gfx2rom++;
						break;

					case REGION_GFX3:
						sscanf(type, "%" SCNx32, &gfx3rom[num_gfx3rom].type);
						sscanf(offset, "%" SCNx32, &gfx3rom[num_gfx3rom].offset);
						sscanf(length, "%" SCNx32, &gfx3rom[num_gfx3rom].length);
						sscanf(crc, "%" SCNx32, &gfx3rom[num_gfx3rom].crc);
						if (name) strcpy(gfx3rom[num_gfx3rom].name, name);
						gfx3rom[num_gfx3rom].group = 0;
						gfx3rom[num_gfx3rom].skip = 0;
						num_gfx3rom++;
						break;

					case REGION_SOUND1:
						sscanf(type, "%" SCNx32, &snd1rom[num_snd1rom].type);
						sscanf(offset, "%" SCNx32, &snd1rom[num_snd1rom].offset);
						sscanf(length, "%" SCNx32, &snd1rom[num_snd1rom].length);
						sscanf(crc, "%" SCNx32, &snd1rom[num_snd1rom].crc);
						if (name) strcpy(snd1rom[num_snd1rom].name, name);
						snd1rom[num_snd1rom].group = 0;
						snd1rom[num_snd1rom].skip = 0;
						num_snd1rom++;
						break;

					case REGION_SOUND2:
						sscanf(type, "%" SCNx32, &snd2rom[num_snd2rom].type);
						sscanf(offset, "%" SCNx32, &snd2rom[num_snd2rom].offset);
						sscanf(length, "%" SCNx32, &snd2rom[num_snd2rom].length);
						sscanf(crc, "%" SCNx32, &snd2rom[num_snd2rom].crc);
						if (name) strcpy(snd2rom[num_snd2rom].name, name);
						snd2rom[num_snd2rom].group = 0;
						snd2rom[num_snd2rom].skip = 0;
						num_snd2rom++;
						break;

					case REGION_USER1:
						sscanf(type, "%" SCNx32, &usr1rom[num_usr1rom].type);
						sscanf(offset, "%" SCNx32, &usr1rom[num_usr1rom].offset);
						sscanf(length, "%" SCNx32, &usr1rom[num_usr1rom].length);
						sscanf(crc, "%" SCNx32, &usr1rom[num_usr1rom].crc);
						if (name) strcpy(usr1rom[num_usr1rom].name, name);
						usr1rom[num_usr1rom].group = 0;
						usr1rom[num_usr1rom].skip = 0;
						num_usr1rom++;
						break;

#if !RELEASE
					case REGION_USER2:
						sscanf(type, "%" SCNx32, &usr2rom[num_usr2rom].type);
						sscanf(offset, "%" SCNx32, &usr2rom[num_usr2rom].offset);
						sscanf(length, "%" SCNx32, &usr2rom[num_usr2rom].length);
						sscanf(crc, "%" SCNx32, &usr2rom[num_usr2rom].crc);
						if (name) strcpy(usr2rom[num_usr2rom].name, name);
						usr2rom[num_usr2rom].group = 0;
						usr2rom[num_usr2rom].skip = 0;
						num_usr2rom++;
						break;
#endif
					}
				}
				else if (str_cmp(&linebuf[1], "ROMX(") == 0)
				{
					char *type, *name, *offset, *length, *crc;
					char *group, *skip;

					strtok(&linebuf[1], " ");
					type   = strtok(NULL, " ,");
					if (type[0] != '1')
						name = strtok(NULL, " ,");
					else
						name = NULL;
					offset = strtok(NULL, " ,");
					length = strtok(NULL, " ,");
					crc    = strtok(NULL, " ,");
					group  = strtok(NULL, " ,");
					skip   = strtok(NULL, " ");

					switch (region)
					{
					case REGION_CPU1:
						sscanf(type, "%" SCNx32, &cpu1rom[num_cpu1rom].type);
						sscanf(offset, "%" SCNx32, &cpu1rom[num_cpu1rom].offset);
						sscanf(length, "%" SCNx32, &cpu1rom[num_cpu1rom].length);
						sscanf(crc, "%" SCNx32, &cpu1rom[num_cpu1rom].crc);
						sscanf(group, "%x", &cpu1rom[num_cpu1rom].group);
						sscanf(skip, "%x", &cpu1rom[num_cpu1rom].skip);
						if (name) strcpy(cpu1rom[num_cpu1rom].name, name);
						num_cpu1rom++;
						break;

					case REGION_GFX3:
						sscanf(type, "%" SCNx32, &gfx3rom[num_gfx3rom].type);
						sscanf(offset, "%" SCNx32, &gfx3rom[num_gfx3rom].offset);
						sscanf(length, "%" SCNx32, &gfx3rom[num_gfx3rom].length);
						sscanf(crc, "%" SCNx32, &gfx3rom[num_gfx3rom].crc);
						sscanf(group, "%x", &gfx3rom[num_gfx3rom].group);
						sscanf(skip, "%x", &gfx3rom[num_gfx3rom].skip);
						if (name) strcpy(gfx3rom[num_gfx3rom].name, name);
						num_gfx3rom++;
						break;
					}
				}
			}
		}
		free(buf);
		return 2;
	}
	return 3;
}


/******************************************************************************
	Memory Interface Functions
******************************************************************************/

/*------------------------------------------------------
	Memory Interface Initialization
-----------------------------------------------------*/

int memory_init(void)
{
	int64_t res;

	memory_region_cpu1   = NULL;
	memory_region_cpu2   = NULL;
	memory_region_gfx1   = NULL;
	memory_region_gfx2   = NULL;
	memory_region_gfx3   = NULL;
	memory_region_gfx4   = NULL;
	memory_region_sound1 = NULL;
	memory_region_sound2 = NULL;
	memory_region_user1  = NULL;
#if !RELEASE
	memory_region_user2  = NULL;
#endif
	memory_region_user3  = NULL;
	mvs_memory_plan_valid = 0;
	memset(&mvs_memory_shape, 0, sizeof(mvs_memory_shape));

	memory_length_cpu1   = 0;
	memory_length_cpu2   = 0;
	memory_length_gfx1   = 0x20000;
	memory_length_gfx2   = 0;
	memory_length_gfx3   = 0;
	memory_length_gfx4   = 0x20000;		//fix lorom length
	memory_length_sound1 = 0;
	memory_length_sound2 = 0;
	memory_length_user1  = 0x20000;
#if !RELEASE
	memory_length_user2  = 0;
#endif
	memory_length_user3  = 0x10000;

	gfx_pen_usage[0] = NULL;
	gfx_pen_usage[1] = NULL;
	gfx_pen_usage[2] = NULL;

	#ifdef ADHOC
	if (adhoc_enable)
	{
		bios_select(2);

		if (neogeo_bios == -1)
			return 0;
	}
#endif

#if USE_CACHE
	cache_init();
#endif
	pad_wait_clear();
	video_driver->clearScreen(video_data);
	msg_screen_init(WP_LOGO, ICON_SYSTEM, TEXT(LOAD_ROM));

	load_gamecfg(game_name);

	memset(neogeo_memcard, 0, 0x800);
	memset(neogeo_ram, 0, 0x10000);
	memset(neogeo_sram16, 0, 0x10000);

#ifdef ADHOC
	if (adhoc_enable)
	{
		/* Use fixed settings for some options during AdHoc communication */
		neogeo_raster_enable = 0;
		platform_performance_level    = power_get_highest_performance_level();
		option_vsync         = 0;
		option_autoframeskip = 0;
		option_frameskip     = 0;
		option_showfps       = 0;
		option_speedlimit    = 1;
		option_sound_enable  = 1;
		option_samplerate    = 1;
		neogeo_dipswitch     = 0xff;
	}
#endif

	power_set_performance_level(platform_performance_level);

	msg_printf(TEXT(CHECKING_BIOS));

	if ((res = neogeo_bios) != -1)
	{
		res = file_open(bios_zip, NULL, bios_crc[neogeo_bios], NULL);
		file_close();
	}
	if (res < 0)
	{
		pad_wait_clear();
		/* Keep the already-rendered "Load ROM / Checking BIOS" screen visible
		 * while bios_select() scans neogeo.zip. Clearing here left PS2 users
		 * staring at a black screen for several seconds on first boot. */
		bios_select(1);
		if (neogeo_bios == -1)
		{
			Loop = LOOP_BROWSER;
			return 0;
		}

		pad_wait_clear();
		video_driver->clearScreen(video_data);
		msg_screen_init(WP_LOGO, ICON_SYSTEM, TEXT(LOAD_ROM));
		msg_printf(TEXT(CHECKING_BIOS));
		msg_printf(TEXT(ALL_NVRAM_FILES_ARE_REMOVED));
	}

	msg_printf(TEXT(CHECKING_ROM_INFO));

	if ((res = load_rom_info(game_name)) != 0)
	{
		switch (res)
		{
		case 1: msg_printf(TEXT(THIS_GAME_NOT_SUPPORTED)); break;
		case 2: msg_printf(TEXT(ROM_NOT_FOUND)); break;
		case 3: msg_printf(TEXT(ROMINFO_NOT_FOUND_MVS)); break;
		}
		msg_printf(TEXT(PRESS_ANY_BUTTON2));
		pad_wait_press(PAD_WAIT_INFINITY);
		Loop = LOOP_BROWSER;
		return 0;
	}

	if (!configure_game_metadata())
	{
		msg_printf(TEXT(COULD_NOT_OPEN_GAME_METADATA), "mvs");
		msg_printf(TEXT(PRESS_ANY_BUTTON2));
		pad_wait_press(PAD_WAIT_INFINITY);
		Loop = LOOP_BROWSER;
		return 0;
	}

	if (parent_name[0])
	{
		msg_printf(TEXT(ROMSET_x_PARENT_x), game_name, parent_name);
	}
	else
	{
		msg_printf(TEXT(ROMSET_x), game_name);
	}

#ifdef ADHOC
	if (!adhoc_enable)
#endif
	{
#ifdef COMMAND_LIST
		if (parent_name[0])
			load_commandlist(game_name, parent_name);
		else
			load_commandlist(game_name, NULL);
#endif
	}

	if ((gfx_pen_usage[0] = malloc(memory_length_gfx1 / 32)) == NULL)
	{
		error_memory("GFX_PEN_USAGE (sfix)");
		return 0;
	}
	if ((gfx_pen_usage[1] = malloc(memory_length_gfx2 / 32)) == NULL)
	{
		error_memory("GFX_PEN_USAGE (fix)");
		return 0;
	}
	if ((gfx_pen_usage[2] = malloc(memory_length_gfx3 / 128)) == NULL)
	{
		error_memory("GFX_PEN_USAGE (spr)");
		return 0;
	}

#if !RELEASE
	if (load_rom_user2() == 0) return 0;
#endif
		if (load_rom_cpu1() == 0) return 0;
		if (load_rom_user1(0) == 0) return 0;
		if (load_rom_cpu2() == 0) return 0;
		if (load_rom_gfx1() == 0) return 0;
		if (load_rom_gfx2() == 0) return 0;
		if (load_rom_gfx4() == 0) return 0;

	/* Load non-cache sound regions before probing so the empirical shape sees the
	 * heap exactly as the C-ROM allocation will see it. SOUND_DISABLE sets keep
	 * SOUND1 as the secondary probe/cache region. */
	if (option_sound_enable && !disable_sound)
	{
		if (load_rom_sound1() == 0) return 0;
		if (load_rom_sound2() == 0) return 0;
	}

	{
		memory_probe_constraints_t constraints;
		game_memory_requirements_t requirements;
		memory_probe_constraints_default(&constraints);
		memset(&requirements, 0, sizeof(requirements));
		requirements.core = MEMORY_PLAN_CORE_MVS;
		requirements.gfx_or_crom_bytes = memory_length_gfx3;
		if (option_sound_enable && disable_sound)
			requirements.pcm_or_vrom_bytes = memory_length_sound1;

		mvs_memory_plan_valid = memory_plan_allocate_shape(&requirements, &constraints,
			&mvs_memory_shape);
		if (mvs_memory_plan_valid)
		{
			mvs_memory_plan = mvs_memory_shape.plan;
			memory_plan_log(&mvs_memory_plan);
		}
		else
		{
			printf("[memory_plan] MVS empirical probe has no viable cache shape\n");
			msg_printf(TEXT(MEMORY_NOT_ENOUGH));
			Loop = LOOP_BROWSER;
			return 0;
		}
	}

	if (option_sound_enable && disable_sound)
	{
		if (load_rom_sound1() == 0) return 0;
		if (load_rom_sound2() == 0) return 0;
	}
	if (load_rom_gfx3() == 0) return 0;

	if (disable_sound)
	{
		neogeo_save_sound_flag = option_sound_enable;
		option_sound_enable = 0;
	}
	else
	{
		neogeo_save_sound_flag = 0;
	}

	// Set FIX bank type
	switch (machine_init_type)
	{
	case INIT_garou:
	case INIT_garouh:
	case INIT_mslug4:
	case INIT_mslug3:
	case INIT_mslug3h:
	case INIT_samsho5:
	case INIT_samsh5sp:
		neogeo_fix_bank_type = 1;
		break;

	case INIT_kof2000:
	case INIT_kof2000n:
	case INIT_matrim:
	case INIT_svcpcb:
	case INIT_svc:
	case INIT_kf2k3pcb:
	case INIT_kof2003:
	case INIT_kof2003h:
#if !RELEASE
	case INIT_matrimbl:
#endif
		neogeo_fix_bank_type = 2;
		break;

	default:
		neogeo_fix_bank_type = 0;
		break;
	}

	neogeo_protection_r = neogeo_secondbank_r;
	neogeo_protection_w = neogeo_secondbank_w;

	switch (machine_init_type)
	{
	case INIT_fatfury2:
		neogeo_protection_r = fatfury2_protection_r;
		neogeo_protection_w = fatfury2_protection_w;
		break;

	case INIT_kof98:
		neogeo_protection_r = neogeo_secondbank_r;
		neogeo_protection_w = kof98_protection_w;
		break;

	case INIT_mslugx:
		mslugx_install_protection();
		break;

	case INIT_kof99:
		neogeo_protection_r = kof99_protection_r;
		neogeo_protection_w = kof99_protection_w;
		break;

	case INIT_garou:
		neogeo_protection_r = garou_protection_r;
		neogeo_protection_w = garou_protection_w;
		break;

	case INIT_garouh:
		neogeo_protection_r = garou_protection_r;
		neogeo_protection_w = garouh_protection_w;
		break;

	case INIT_mslug3:
		neogeo_protection_r = mslug3_protection_r;
		neogeo_protection_w = mslug3_protection_w;
		break;

	case INIT_kof2000:
		neogeo_protection_r = kof2000_protection_r;
		neogeo_protection_w = kof2000_protection_w;
		kof2000_AES_protection();
		break;

	case INIT_kof2000n:
		kof2000_AES_protection();
		break;

	case INIT_mslug5:
	case INIT_ms5pcb:
		neogeo_protection_r = pvc_protection_r;
		neogeo_protection_w = pvc_protection_w;
		mslug5_AES_protection();
		break;

	case INIT_svcpcb:
	case INIT_svc:
#if !RELEASE
	case INIT_svcboot:
	case INIT_svcsplus:
#endif
	case INIT_kof2003:
	case INIT_kof2003h:
		neogeo_protection_r = pvc_protection_r;
		neogeo_protection_w = pvc_protection_w;
		break;

	case INIT_kf2k3pcb:
		neogeo_protection_r = pvc_protection_r;
		neogeo_protection_w = pvc_protection_w;
		patch_kf2k3pcb();
		break;

	case INIT_sbp:
		patch_sbp();
		break;

	case INIT_vliner:
		neogeo_protection_r = vliner_r;
		neogeo_protection_w = brza_sram_w;
		neogeo_ngh = NGH_vliner;
		break;

	case INIT_jockeygp:
		neogeo_protection_r = brza_sram_r;
		neogeo_protection_w = brza_sram_w;
		neogeo_ngh = NGH_jockeygp;
		break;

	case INIT_nitd:
		nitd_AES_protection();
		break;

	case INIT_zupapa:
		zupapa_AES_protection();
		break;

	case INIT_sengoku3:
		sengoku3_AES_protection();
		break;

	case INIT_mslug4:
		mslug4_AES_protection();
		break;

	case INIT_rotd:
		rotd_AES_protection();
		break;

	case INIT_matrim:
		matrim_AES_protection();
		break;

#if !RELEASE
	case INIT_kof97pla:
		patch_kof97pla();
		break;

	case INIT_cthd2003:
	case INIT_ct2k3sp:
		patch_cthd2003();
		neogeo_protection_w = cthd2003_protection_w;
		cthd2003_AES_protection();
		break;

	case INIT_ct2k3sa:
		patch_cthd2003();
		cthd2003_AES_protection();
		break;

	case INIT_cthd2k3a:
		cthd2003_AES_protection();
		break;

	case INIT_mslug5b:
		neogeo_protection_r = pvc_protection_r;
		neogeo_protection_w = pvc_protection_w;
		mslug5_AES_protection();
		break;

	case INIT_ms5plus:
		neogeo_protection_r = ms5plus_protection_r;
		neogeo_protection_w = ms5plus_protection_w;
		mslug5_AES_protection();
		break;

	case INIT_kf2k3bl:
	case INIT_kf2k3upl:
		neogeo_protection_r = pvc_protection_r;
		neogeo_protection_w = kf2k3bl_protection_w;
		break;

	case INIT_kf2k3pl:
		neogeo_protection_r = pvc_protection_r;
		neogeo_protection_w = kf2k3pl_protection_w;
		break;

	case INIT_kof10th:
		neogeo_protection_r = pvc_protection_r;
		neogeo_protection_w = kof10th_protection_w;
		break;

	case INIT_matrimbl:
		matrim_AES_protection();
		break;

	case INIT_ms4plus:
		mslug4_AES_protection();
		break;

#endif
	}

	neogeo_sram = (uint8_t *)neogeo_sram16;

	return 1;
}


/*------------------------------------------------------
	Memory Interface Shutdown
------------------------------------------------------*/

void memory_shutdown(void)
{
	int i;

#if USE_CACHE
	cache_shutdown();
#endif
	memory_allocation_shape_release(&mvs_memory_shape);

	for (i = 0; i < 3; i++)
	{
		if (gfx_pen_usage[i])
			free(gfx_pen_usage[i]);
	}

	if (memory_region_cpu1)   free(memory_region_cpu1);
	if (memory_region_cpu2)   free(memory_region_cpu2);
	if (memory_region_gfx1)   free(memory_region_gfx1);
	if (memory_region_gfx2)   free(memory_region_gfx2);
	if (memory_region_gfx3)   free(memory_region_gfx3);
	if (memory_region_gfx4)   free(memory_region_gfx4);
	if (memory_region_sound1) free(memory_region_sound1);
	if (memory_region_sound2) free(memory_region_sound2);
	if (memory_region_user1)  free(memory_region_user1);
#if !RELEASE
	if (memory_region_user2)  free(memory_region_user2);
	#endif
	if (memory_region_user3)  free(memory_region_user3);
}


/******************************************************************************
	M68000 Memory Read/Write Functions
******************************************************************************/

/*------------------------------------------------------
	M68000 Memory Read (byte)
------------------------------------------------------*/

uint8_t m68000_read_memory_8(uint32_t offset)
{
	int shift = (~offset & 1) << 3;
	uint16_t mem_mask = ~(0xff << shift);

	offset &= M68K_AMASK;
#ifdef PS2_MVS_RAM_FASTPATH
	if ((offset >> 20) == 0x1)
		return READ_MIRROR_BYTE(neogeo_ram, offset, 0x00ffff);
#endif

	switch (offset >> 20)
	{
	case 0x0: return READ_BYTE(memory_region_cpu1, offset);
#ifndef PS2_MVS_RAM_FASTPATH
	case 0x1: return READ_MIRROR_BYTE(neogeo_ram, offset, 0x00ffff);
#endif
	case 0xc: return READ_MIRROR_BYTE(memory_region_user1, offset, bios_amask);
	case 0xd: return READ_MIRROR_BYTE(neogeo_sram, offset, 0x00ffff);

	case 0x2: return (*neogeo_protection_r)(offset >> 1, mem_mask) >> shift;
	case 0x4: return neogeo_paletteram_r(offset >> 1, mem_mask) >> shift;
	case 0x8: return neogeo_memcard16_r(offset >> 1, mem_mask) >> shift;

	case 0x3:
		switch (offset >> 16)
		{
		case 0x30: return neogeo_controller1and4_r(offset >> 1, mem_mask) >> shift;
		case 0x32: return neogeo_timer_r(offset >> 1, mem_mask) >> shift;
		case 0x34: return neogeo_controller2_r(offset >> 1, mem_mask) >> shift;
		case 0x38: return neogeo_controller3_r(offset >> 1, mem_mask) >> shift;
		case 0x3c: return neogeo_video_register_r(offset >> 1, mem_mask) >> shift;
		}
		break;
	}
	return 0xff;
}


/*------------------------------------------------------
	M68000 Read Memory (word)
------------------------------------------------------*/

uint16_t m68000_read_memory_16(uint32_t offset)
{
	offset &= M68K_AMASK;
#ifdef PS2_MVS_RAM_FASTPATH
	if ((offset >> 20) == 0x1)
		return READ_MIRROR_WORD(neogeo_ram, offset, 0x00ffff);
#endif

	switch (offset >> 20)
	{
	case 0x0: return READ_WORD(memory_region_cpu1, offset);
#ifndef PS2_MVS_RAM_FASTPATH
	case 0x1: return READ_MIRROR_WORD(neogeo_ram, offset, 0x00ffff);
#endif
	case 0xc: return READ_MIRROR_WORD(memory_region_user1, offset, bios_amask);
	case 0xd: return READ_MIRROR_WORD(neogeo_sram, offset, 0x00ffff);

	case 0x2: return (*neogeo_protection_r)(offset >> 1, 0);
	case 0x4: return neogeo_paletteram_r(offset >> 1, 0);
	case 0x8: return neogeo_memcard16_r(offset >> 1, 0);

	case 0x3:
		switch (offset >> 16)
		{
		case 0x30: return neogeo_controller1and4_r(offset >> 1, 0);
		case 0x32: return neogeo_timer_r(offset >> 1, 0);
		case 0x34: return neogeo_controller2_r(offset >> 1, 0);
		case 0x38: return neogeo_controller3_r(offset >> 1, 0);
		case 0x3c: return neogeo_video_register_r(offset >> 1, 0);
		}
		break;
	}
	return 0xffff;
}


/*------------------------------------------------------
	M68000 Write Memory (byte)
------------------------------------------------------*/

void m68000_write_memory_8(uint32_t offset, uint8_t data)
{
	int shift = (~offset & 1) << 3;
	uint16_t mem_mask = ~(0xff << shift);

	offset &= M68K_AMASK;
#ifdef PS2_MVS_RAM_FASTPATH
	if ((offset >> 20) == 0x1) {
		WRITE_MIRROR_BYTE(neogeo_ram, offset, data, 0x00ffff);
		return;
	}
#endif

	switch (offset >> 20)
	{
#ifndef PS2_MVS_RAM_FASTPATH
	case 0x1: WRITE_MIRROR_BYTE(neogeo_ram, offset, data, 0x00ffff); return;
#endif

	case 0x2: (*neogeo_protection_w)(offset >> 1, data << shift, mem_mask); return;
	case 0x4: neogeo_paletteram_w(offset >> 1, data << shift, mem_mask); return;
	case 0x8: neogeo_memcard16_w(offset >> 1, data << shift, mem_mask); return;
	case 0xd: neogeo_sram16_w(offset >> 1, data << shift, mem_mask); return;

	case 0x3:
		switch (offset >> 16)
		{
		case 0x30: watchdog_reset_w(offset >> 1, data << shift, mem_mask); return;
		case 0x32: neogeo_z80_w(offset >> 1, data << shift, mem_mask); return;
		case 0x38: io_control_w(offset >> 1, data << shift, mem_mask); return;
		case 0x3a: system_control_w(offset >> 1, data << shift, mem_mask); return;
		case 0x3c: neogeo_video_register_w(offset >> 1, data << shift, mem_mask); return;
		}
		break;
	}
}


/*------------------------------------------------------
	M68000 Write Memory (word)
------------------------------------------------------*/

void m68000_write_memory_16(uint32_t offset, uint16_t data)
{
	offset &= M68K_AMASK;
#ifdef PS2_MVS_RAM_FASTPATH
	if ((offset >> 20) == 0x1) {
		WRITE_MIRROR_WORD(neogeo_ram, offset, data, 0x00ffff);
		return;
	}
#endif

	switch (offset >> 20)
	{
#ifndef PS2_MVS_RAM_FASTPATH
	case 0x1: WRITE_MIRROR_WORD(neogeo_ram, offset, data, 0x00ffff); return;
#endif

	case 0x2: (*neogeo_protection_w)(offset >> 1, data, 0); return;
	case 0x4: neogeo_paletteram_w(offset >> 1, data, 0); return;
	case 0x8: neogeo_memcard16_w(offset >> 1, data, 0); return;
	case 0xd: neogeo_sram16_w(offset >> 1, data, 0); return;

	case 0x3:
		switch (offset >> 16)
		{
		case 0x30: watchdog_reset_w(offset >> 1, data , 0); return;
		case 0x32: neogeo_z80_w(offset >> 1, data, 0); return;
		case 0x38: io_control_w(offset >> 1, data, 0); return;
		case 0x3a: system_control_w(offset >> 1, data, 0); return;
		case 0x3c: neogeo_video_register_w(offset >> 1, data, 0); return;
		}
		break;
	}
}


/******************************************************************************
	Z80 Memory Read/Write Functions
******************************************************************************/

/*------------------------------------------------------
	Z80 Read Memory (byte)
------------------------------------------------------*/

uint8_t z80_read_memory_8(uint32_t offset)
{
	return memory_region_cpu2[offset & Z80_AMASK];
}


/*------------------------------------------------------
	Z80 Write Memory (byte)
------------------------------------------------------*/

void z80_write_memory_8(uint32_t offset, uint8_t data)
{
	offset &= Z80_AMASK;

	if (offset >= 0xf800)
		memory_region_cpu2[offset] = data;
}


/******************************************************************************
	Save/Load State
******************************************************************************/

#ifdef SAVE_STATE

STATE_SAVE( memory )
{
	state_save_long(&neogeo_bios, 1);
	state_save_long(&neogeo_region, 1);
	state_save_long(&neogeo_machine_mode, 1);

	state_save_byte(neogeo_ram, 0x10000);
	state_save_byte(&memory_region_cpu2[0xf800], 0x800);
	state_save_byte(neogeo_sram16, 0x10000);

	state_save_long(&neogeo_hard_dipsw, 1);
}

STATE_LOAD( memory )
{
	int bios, region, mode, harddip;

	state_load_long(&bios, 1);
	state_load_long(&region, 1);
	state_load_long(&mode, 1);

	state_load_byte(neogeo_ram, 0x10000);
	state_load_byte(&memory_region_cpu2[0xf800], 0x800);
	state_load_byte(neogeo_sram16, 0x10000);

	state_load_long(&harddip, 1);

	if (machine_init_type != INIT_ms5pcb
	&&	machine_init_type != INIT_svcpcb
	&&	machine_init_type != INIT_kf2k3pcb)
	{
		if (neogeo_bios != bios
		||	neogeo_region != region
		||	neogeo_machine_mode != mode)
		{
			neogeo_bios = bios;
			neogeo_region = region;
			neogeo_machine_mode = mode;
			state_reload_bios = 1;
		}
	}
	if (machine_init_type == INIT_ms5pcb
	||	machine_init_type == INIT_svcpcb
	||	machine_init_type == INIT_kf2k3pcb)
	{
		memcpy(memory_region_user1, memory_region_user1 + 0x20000 + neogeo_hard_dipsw * 0x20000, 0x20000);
	}
#if !RELEASE
	if (machine_init_type == INIT_kog)
	{
		memory_region_cpu1[0x1ffffc/2] = neogeo_hard_dipsw;
	}
#endif
}


int reload_bios(void)
{
	return load_rom_user1(1);
}

#endif /* SAVE_STATE */
