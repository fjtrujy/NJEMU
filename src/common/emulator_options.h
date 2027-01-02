#ifndef COMMON_EMULATOR_OPTIONS_H
#define COMMON_EMULATOR_OPTIONS_H

extern int option_showfps;
extern int option_fps_offset_x;
extern int option_fps_offset_y;
extern int option_autoframeskip;
extern int option_frameskip;
extern int option_speedlimit;
extern int option_vsync;
extern int option_display_mode;
extern int option_video_output_mode;
extern int option_video_offset_x;
extern int option_video_offset_y;
extern int option_video_backend;
extern int option_video_filter;
extern int option_cache_read_size;
extern int option_audio_processor;
/* Desktop-only P1 physical-input source. Stored in the application INI. */
extern int option_desktop_p1_input;

enum
{
	DESKTOP_P1_INPUT_BOTH = 0,
	DESKTOP_P1_INPUT_KEYBOARD,
	DESKTOP_P1_INPUT_CONTROLLER,
	DESKTOP_P1_INPUT_COUNT
};

#define FPS_OVERLAY_OFFSET_MAX 96
#define VIDEO_OUTPUT_OFFSET_MAX 64

enum
{
	VSYNC_MODE_OFF = 0,
	VSYNC_MODE_ON,
	VSYNC_MODE_ADAPTIVE,
	VSYNC_MODE_COUNT
};

enum
{
	VIDEO_BACKEND_AUTO = 0,
	VIDEO_BACKEND_NATIVE,
	VIDEO_BACKEND_OPENGL,
	VIDEO_BACKEND_COUNT
};

/* Presentation filters applied when the frame is scaled onto the display. */
enum
{
	VIDEO_FILTER_NONE = 0,
#ifdef PS2
	VIDEO_FILTER_BILINEAR,
#else
	VIDEO_FILTER_CRT,
	VIDEO_FILTER_CRT_BLEEDING,
	VIDEO_FILTER_CRT_BLEEDING_FLAT,
#endif
	VIDEO_FILTER_COUNT
};

enum
{
	CACHE_READ_SIZE_AUTO = 0,
	CACHE_READ_SIZE_16K,
	CACHE_READ_SIZE_32K,
	CACHE_READ_SIZE_64K,
	CACHE_READ_SIZE_COUNT
};

enum
{
	AUDIO_PROCESSOR_AUTO = 0,
	AUDIO_PROCESSOR_MAIN_CPU,
	AUDIO_PROCESSOR_MEDIA_ENGINE,
	AUDIO_PROCESSOR_COUNT
};

enum
{
	VIDEO_OUTPUT_240P = 0,
	VIDEO_OUTPUT_480I,
	VIDEO_OUTPUT_480P,
	VIDEO_OUTPUT_MODE_COUNT
};

extern int option_sound_enable;
extern int option_samplerate;
extern int option_sound_volume;

extern int machine_driver_type;
extern int machine_input_type;
extern int machine_init_type;
extern int machine_screen_type;
extern int machine_sound_type;

#endif /* COMMON_EMULATOR_OPTIONS_H */
