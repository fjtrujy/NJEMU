#ifndef NJEMU_PS2_NATIVE_240P_POLICY_H
#define NJEMU_PS2_NATIVE_240P_POLICY_H

/* GS framebuffers use 64-pixel units. Center the Neo Geo 304-pixel
 * crop in 320 pixels, leaving eight blank columns on either side. */
#define PS2_NATIVE_HEIGHT 224
#define PS2_CPS_NATIVE_WIDTH 384
#define PS2_NEOGEO_NATIVE_WIDTH 320

#if defined(BUILD_MVS) || defined(BUILD_NCDZ)
#define PS2_NATIVE_WIDTH PS2_NEOGEO_NATIVE_WIDTH
#else
#define PS2_NATIVE_WIDTH PS2_CPS_NATIVE_WIDTH
#endif

static inline int ps2_is_native_240p(int width, int height)
{
    return width == PS2_NATIVE_WIDTH && height == PS2_NATIVE_HEIGHT;
}

#endif
