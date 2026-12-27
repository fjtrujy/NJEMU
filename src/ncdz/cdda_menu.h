#ifndef NCDZ_CDDA_MENU_H
#define NCDZ_CDDA_MENU_H

#include "common/mp3.h"
#include "ncdz/cdda.h"

/* The menu pauses only the decoder. CDDA_PAUSE belongs to the game and
 * must retain its track until the BIOS sends a resume command. */
static inline void cdda_menu_pause(void)
{
	if (cdda_playing == CDDA_PLAY)
		mp3_pause(1);
}

static inline void cdda_menu_return(void)
{
	if (!option_mp3_enable || cdda_playing == CDDA_STOP)
		cdda_stop();
	else if (cdda_playing == CDDA_PLAY)
		mp3_pause(0);
}

#endif
