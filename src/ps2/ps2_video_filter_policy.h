#ifndef NJEMU_PS2_VIDEO_FILTER_POLICY_H
#define NJEMU_PS2_VIDEO_FILTER_POLICY_H

/* The GS can sample point texels at any scale. Keep 1:1 copies exact,
 * including intermediate flip passes before rotating a vertical game. */
static inline int ps2_presentation_uses_bilinear(int enabled,
    int src_width, int src_height, int dst_width, int dst_height)
{
    return enabled && (src_width != dst_width || src_height != dst_height);
}

#endif
