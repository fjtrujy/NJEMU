#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stddef.h>

#include "common/input_driver.h"
#include "common/ticker_driver.h"
#include "common/video_driver.h"

/* Only the edge detector runs in this test. */
input_driver_t *const input_driver = NULL;
ticker_driver_t *const ticker_driver = NULL;
video_driver_t *video_driver;
void *ticker_data;
void *video_data;
volatile int Loop;

int main(void)
{
	const uint32_t shoulders = PLATFORM_PAD_L | PLATFORM_PAD_R;
	const uint32_t game = PLATFORM_PAD_START | PLATFORM_PAD_SELECT;
	assert(!pad_menu_combo_pressed(PLATFORM_PAD_SELECT));
	assert(!pad_menu_combo_pressed(PLATFORM_PAD_START));
	assert(!pad_menu_combo_pressed(game));
	assert(!pad_menu_combo_pressed(PLATFORM_PAD_L));
	assert(pad_menu_combo_pressed(shoulders));
	assert(!pad_menu_combo_pressed(shoulders));
	assert(!pad_menu_combo_pressed(PLATFORM_PAD_R));
	assert(pad_menu_combo_pressed(shoulders));
	assert(!pad_menu_combo_pressed(0));
#ifndef BUILD_NCDZ
	/* A service or dual-start chord must not turn into a menu press
	 * when the player releases Start or Select first. */
	assert(!pad_menu_combo_pressed(shoulders | PLATFORM_PAD_SELECT));
	assert(!pad_menu_combo_pressed(shoulders));
	assert(!pad_menu_combo_pressed(0));
	assert(!pad_menu_combo_pressed(PLATFORM_PAD_START));
	assert(!pad_menu_combo_pressed(shoulders | PLATFORM_PAD_START));
	assert(!pad_menu_combo_pressed(shoulders));
	assert(!pad_menu_combo_pressed(0));
	assert(pad_menu_combo_pressed(shoulders));
#endif
	return 0;
}
