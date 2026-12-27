/******************************************************************************

	menu/mvs.c

	PSP メニュー (MVS)

******************************************************************************/

#if defined(INCLUDE_GAMECFG_STRUCT)
#include "common/display_mode_options.h"

/*-----------------------------------------------------------------------------
	gamecfg 構造体
-----------------------------------------------------------------------------*/

static gamecfg2_t gamecfg_mvs[] =
{
	{ MACHINE_REGION, &neogeo_region,        CFG_RESTART,  3,  { DEFAULT,REGION_JAPAN,REGION_USA,REGION_EUROPE } , 0},
	{ MACHINE_MODE,   &neogeo_machine_mode,  CFG_RESTART,  2,  { DEFAULT,MODE_AES,MODE_MVS } , 0},
	MENU_BLANK,
	{ RASTER_EFFECTS, &neogeo_raster_enable, CFG_RESET,    1,  { OFF, ON } , 0},
	MENU_BLANK,
	{ DISPLAY_MODE, &option_display_mode, CFG_CONTINUE, DISPLAY_MENU_MAX, DISPLAY_MENU_VALUES, 0},
#if MVS_WIDESCREEN
	{ WIDESCREEN,     &option_mvs_widescreen, CFG_CONTINUE, 1, { OFF, ON } , 0},
#endif
	{ VIDEO_SYNC,     &option_vsync,         CFG_RESET,    2,  { OFF, ON, ADAPTIVE } , 0},
	{ AUTO_FRAMESKIP, &option_autoframeskip, CFG_CONTINUE, 1,  { DISABLE, ENABLE } , 0},
	{ FRAMESKIP,      &option_frameskip,     CFG_CONTINUE, 11, { OFF,SKIP1,SKIP2,SKIP3,SKIP4,SKIP5,SKIP6,SKIP7,SKIP8,SKIP9,SKIP10,SKIP11 } , 0},
	{ SHOW_FPS,       &option_showfps,       CFG_CONTINUE, 1,  { OFF, ON } , 0},
	{ FRAME_LIMIT,    &option_speedlimit,    CFG_CONTINUE, 1,  { OFF, ON } , 0},
	MENU_BLANK,
	{ ENABLE_SOUND,   &option_sound_enable,  CFG_RESTART,  1,  { NO, YES } , 0},
	{ SAMPLE_RATE,    &option_samplerate,    CFG_CONTINUE, 2,  { RATE11KHz,RATE22KHz,RATE44KHz } , 0},
	{ SOUND_VOLUME,   &option_sound_volume,  CFG_CONTINUE, 10, { VOL0,VOL10,VOL20,VOL30,VOL40,VOL50,VOL60,VOL70,VOL80,VOL90,VOL100 } , 0},
	MENU_BLANK,
	{ CONTROLLER,     &option_controller,    CFG_CONTINUE, 1,  { CONTROLLER1,CONTROLLER2 } , 0},
	MENU_BLANK,
	{ CPU_CLOCK, &platform_performance_level, CFG_CONTINUE, PLATFORM_PERFORMANCE_LEVEL_HIGHEST, { CLK222MHz,CLK266MHz,CLK300MHz,CLK333MHz }, POWER_CAP_PERFORMANCE },
	MENU_BLANK_POWER(POWER_CAP_PERFORMANCE),
	MENU_RETURN,
	MENU_END
};

#elif defined(INCLUDE_GAMECFG_MENU)

/*-----------------------------------------------------------------------------
	gamecfg menu 初期化
-----------------------------------------------------------------------------*/

	gamecfg2 = gamecfg_mvs;

	if (machine_init_type == INIT_ms5pcb
	||	machine_init_type == INIT_svcpcb
	||	machine_init_type == INIT_kf2k3pcb
	||	machine_init_type == INIT_jockeygp
	||	(neogeo_bios >= NEOGEO_GIT && !mvs_uses_unibios3()))
	{
		gamecfg[0].enable = 0;
		gamecfg[1].enable = 0;
	}
	if (neogeo_ngh == NGH_tpgolf
	||	neogeo_ngh == NGH_trally
	||	neogeo_ngh == NGH_spinmast
	||	neogeo_ngh == NGH_neodrift)
	{
		gamecfg[3].enable = 0;
	}

#elif defined(INCLUDE_KEYCFG_STRUCT)

/*-----------------------------------------------------------------------------
	keycfg 構造体
-----------------------------------------------------------------------------*/

static keycfg2_t keycfg_mvs[] =
{
	{ BUTTON_LAYOUT,    KEYCFG_LAYOUT, NEOGEO_PAD  },
	MENU_BLANK,
	{ INPUT_UP,         KEYCFG_BUTTON, P1_UP       },
	{ INPUT_DOWN,       KEYCFG_BUTTON, P1_DOWN     },
	{ INPUT_LEFT,       KEYCFG_BUTTON, P1_LEFT     },
	{ INPUT_RIGHT,      KEYCFG_BUTTON, P1_RIGHT    },
	{ INPUT_BUTTON_A,    KEYCFG_BUTTON, P1_BUTTONA  },
	{ INPUT_BUTTON_B,    KEYCFG_BUTTON, P1_BUTTONB  },
	{ INPUT_BUTTON_C,    KEYCFG_BUTTON, P1_BUTTONC  },
	{ INPUT_BUTTON_D,    KEYCFG_BUTTON, P1_BUTTOND  },
	{ INPUT_START,      KEYCFG_BUTTON, P1_START    },
	{ INPUT_COIN,       KEYCFG_BUTTON, P1_COIN     },
	MENU_BLANK,
	{ INPUT_SERVCOIN,   KEYCFG_BUTTON, SERV_COIN   },
	{ INPUT_TESTSWITCH, KEYCFG_BUTTON, TEST_SWITCH },
	MENU_BLANK,
	{ AUTOFIRE_A,        KEYCFG_BUTTON, P1_AF_A     },
	{ AUTOFIRE_B,        KEYCFG_BUTTON, P1_AF_B     },
	{ AUTOFIRE_C,        KEYCFG_BUTTON, P1_AF_C     },
	{ AUTOFIRE_D,        KEYCFG_BUTTON, P1_AF_D     },
	{ AUTOFIRE_INV,     KEYCFG_NUMBER, 0           },
	MENU_BLANK,
	{ HOTKEY_AB,        KEYCFG_BUTTON, P1_AB       },
	{ HOTKEY_AC,        KEYCFG_BUTTON, P1_AC       },
	{ HOTKEY_AD,        KEYCFG_BUTTON, P1_AD       },
	{ HOTKEY_BC,        KEYCFG_BUTTON, P1_BC       },
	{ HOTKEY_BD,        KEYCFG_BUTTON, P1_BD       },
	{ HOTKEY_CD,        KEYCFG_BUTTON, P1_CD       },
	{ HOTKEY_ABC,       KEYCFG_BUTTON, P1_ABC      },
	{ HOTKEY_ABD,       KEYCFG_BUTTON, P1_ABD      },
	{ HOTKEY_ACD,       KEYCFG_BUTTON, P1_ACD      },
	{ HOTKEY_BCD,       KEYCFG_BUTTON, P1_BCD      },
	{ HOTKEY_ABCD,      KEYCFG_BUTTON, P1_ABCD     },
	MENU_BLANK,
	{ SAVE_SCREENSHOT,  KEYCFG_BUTTON, SNAPSHOT    },
	{ SWITCH_PLAYER,    KEYCFG_BUTTON, SWPLAYER    },
	{ _COMMAND_LIST,    KEYCFG_BUTTON, COMMANDLIST },
	MENU_BLANK,
	MENU_RETURN,
	MENU_END
};

static keycfg2_t keycfg_analog[] =
{
	{ BUTTON_LAYOUT,    KEYCFG_LAYOUT, NEOGEO_PAD  },
	MENU_BLANK,
	{ INPUT_UP,         KEYCFG_BUTTON, P1_UP       },
	{ INPUT_DOWN,       KEYCFG_BUTTON, P1_DOWN     },
	{ INPUT_LEFT,       KEYCFG_BUTTON, P1_LEFT     },
	{ INPUT_RIGHT,      KEYCFG_BUTTON, P1_RIGHT    },
	{ INPUT_BUTTON_A,    KEYCFG_BUTTON, P1_BUTTONA  },
	{ INPUT_BUTTON_B,    KEYCFG_BUTTON, P1_BUTTONB  },
	{ INPUT_BUTTON_C,    KEYCFG_BUTTON, P1_BUTTONC  },
	{ INPUT_BUTTON_D,    KEYCFG_BUTTON, P1_BUTTOND  },
	{ INPUT_START,      KEYCFG_BUTTON, P1_START    },
	{ INPUT_COIN,       KEYCFG_BUTTON, P1_COIN     },
	MENU_BLANK,
	{ ANALOG_SENS,      KEYCFG_ANALOG, 0           },
	MENU_BLANK,
	{ INPUT_SERVCOIN,   KEYCFG_BUTTON, SERV_COIN   },
	{ INPUT_TESTSWITCH, KEYCFG_BUTTON, TEST_SWITCH },
	MENU_BLANK,
	{ SAVE_SCREENSHOT,  KEYCFG_BUTTON, SNAPSHOT    },
	{ SWITCH_PLAYER,    KEYCFG_BUTTON, SWPLAYER    },
	{ _COMMAND_LIST,    KEYCFG_BUTTON, COMMANDLIST },
	MENU_BLANK,
	MENU_RETURN,
	MENU_END
};

static keycfg2_t keycfg_vliner[] =
{
	{ BUTTON_LAYOUT,    KEYCFG_LAYOUT, NEOGEO_PAD  },
	MENU_BLANK,
	{ INPUT_UP,         KEYCFG_BUTTON, P1_UP       },
	{ INPUT_DOWN,       KEYCFG_BUTTON, P1_DOWN     },
	{ INPUT_LEFT,       KEYCFG_BUTTON, P1_LEFT     },
	{ INPUT_RIGHT,      KEYCFG_BUTTON, P1_RIGHT    },
	{ BIG,              KEYCFG_BUTTON, P1_BUTTONA  },
	{ SMALL,            KEYCFG_BUTTON, P1_BUTTONB  },
	{ DOUBLE_UP,        KEYCFG_BUTTON, P1_BUTTONC  },
	{ PAYOUT,           KEYCFG_BUTTON, P1_BUTTOND  },
	{ START_COLLECT,    KEYCFG_BUTTON, P1_START    },
	{ INPUT_COIN,       KEYCFG_BUTTON, P1_COIN     },
	MENU_BLANK,
	{ OPERATOR_MENU,    KEYCFG_BUTTON, OTHER1      },
	{ CLEAR_CREDIT,     KEYCFG_BUTTON, OTHER2      },
	{ HOPPER_OUT,       KEYCFG_BUTTON, OTHER3      },
	{ INPUT_TESTSWITCH, KEYCFG_BUTTON, TEST_SWITCH },
	MENU_BLANK,
	{ SAVE_SCREENSHOT,  KEYCFG_BUTTON, SNAPSHOT    },
	MENU_BLANK,
	MENU_RETURN,
	MENU_END
};

static keycfg2_t keycfg_jockeygp[] =
{
	{ BUTTON_LAYOUT,    KEYCFG_LAYOUT, NEOGEO_PAD  },
	MENU_BLANK,
	{ INPUT_UP,         KEYCFG_BUTTON, P1_UP       },
	{ INPUT_DOWN,       KEYCFG_BUTTON, P1_DOWN     },
	{ INPUT_LEFT,       KEYCFG_BUTTON, P1_LEFT     },
	{ INPUT_RIGHT,      KEYCFG_BUTTON, P1_RIGHT    },
	{ BET,              KEYCFG_BUTTON, P1_BUTTONA  },
	{ CANCEL,           KEYCFG_BUTTON, P1_BUTTONB  },
	{ BET_CANCEL_ALL,   KEYCFG_BUTTON, P1_BUTTONC  },
	{ PAYOUT,           KEYCFG_BUTTON, P1_BUTTOND  },
	{ INPUT_START,      KEYCFG_BUTTON, P1_START    },
	{ INPUT_COIN,       KEYCFG_BUTTON, P1_COIN     },
	MENU_BLANK,
	{ INPUT_TESTSWITCH, KEYCFG_BUTTON, TEST_SWITCH },
	MENU_BLANK,
	{ SAVE_SCREENSHOT,  KEYCFG_BUTTON, SNAPSHOT    },
	{ SWITCH_PLAYER,    KEYCFG_BUTTON, SWPLAYER    },
	{ _COMMAND_LIST,    KEYCFG_BUTTON, COMMANDLIST },
	MENU_BLANK,
	MENU_RETURN,
	MENU_END
};

#elif defined(INCLUDE_KEYCFG_MENU)

/*-----------------------------------------------------------------------------
	keycfg menu 初期化
-----------------------------------------------------------------------------*/

	switch (neogeo_ngh)
	{
	case NGH_irrmaze:
	case NGH_popbounc:
		keycfg2 = keycfg_analog;
		break;

	case NGH_vliner:
		keycfg2 = keycfg_vliner;
		break;

	case NGH_jockeygp:
		keycfg2 = keycfg_jockeygp;
		break;

	default:
		keycfg2 = keycfg_mvs;
		break;
	}

#elif defined(INCLUDE_LOAD_DIPSWITCH)

/*-----------------------------------------------------------------------------
	dipswitch menu 初期化
-----------------------------------------------------------------------------*/

	int old_value = neogeo_dipswitch & 0xff;
	int old_harddip = neogeo_hard_dipsw;

	if ((dipswitch = load_dipswitch()) == NULL)
	{
		ui_popup(TEXT(THIS_GAME_HAS_NO_DIP_SWITCHES));
		return 0;
	}

#elif defined(INCLUDE_SAVE_DIPSWITCH)

/*-----------------------------------------------------------------------------
	dipswitch menu 終了
-----------------------------------------------------------------------------*/

	save_dipswitch();

	if (neogeo_dipswitch != old_value)
	{
		menu_resetdip();
//		menu_restart();
		return 1;
	}
	if (neogeo_hard_dipsw != old_harddip)
	{
		menu_reset();
		return 1;
	}

#endif
