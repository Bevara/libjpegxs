/*
 *  JPEG XS to RGB24, on top of SVT-JPEG-XS's synchronous decoder
 *  (third_parties/svt-jpeg-xs.patch). Knows nothing of GPAC, so that it also
 *  builds natively: test_signals/tools/jxs_rgb.c drives it the same way the
 *  filter does.
 */
#ifndef JXS_DECODE_H
#define JXS_DECODE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct jxs_rgb jxs_rgb;

#define JXS_RGB_OK 0
#define JXS_RGB_INVALID -1       /* not a JPEG XS codestream, or a damaged one */
#define JXS_RGB_OUT_OF_MEM -2
#define JXS_RGB_CONFIG_CHANGE -3 /* picture header differs from the first frame */
#define JXS_RGB_UNSUPPORTED -4   /* a layout this file does not convert to RGB */

/* Probe the first frame; cpu_flags as in SVT (0 = C only, ~0 = all detected). */
int jxs_rgb_open(const unsigned char *frame, size_t size, unsigned long long cpu_flags, jxs_rgb **out);
void jxs_rgb_close(jxs_rgb *dec);

/* Picture size of the stream, in pixels */
void jxs_rgb_size(const jxs_rgb *dec, unsigned *width, unsigned *height);

/* Short description of the coded layout, "YUV 4:2:2 10-bit" or the like */
const char *jxs_rgb_describe(const jxs_rgb *dec);

/* Decode one frame (SOC to EOC) starting at frame, into rgb (width * height * 3
 * bytes). *used, when given, gets the frame's length: the next frame of a
 * raw codestream file starts there. */
int jxs_rgb_decode(jxs_rgb *dec, const unsigned char *frame, size_t size, unsigned char *rgb, size_t *used);

/* The decoded planes of the last frame, before conversion, for checking.
 * Samples are bytes for 8-bit streams, otherwise 16-bit little-endian words
 * holding the value in their low bits. Returns the number of planes. */
unsigned jxs_rgb_planes(const jxs_rgb *dec, unsigned *bit_depth, unsigned width[4], unsigned height[4],
                        const void *plane[4]);

#ifdef __cplusplus
}
#endif

#endif
