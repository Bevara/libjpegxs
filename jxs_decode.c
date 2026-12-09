/*
 *  JPEG XS to RGB24, on top of SVT-JPEG-XS's synchronous decoder.
 *
 *  SVT-JPEG-XS's own API (svt_jpeg_xs_decoder_init / send_frame / get_frame)
 *  always runs its three decoding stages on worker threads, which never start
 *  in a side module (pthread_create starts nothing there): get_frame would
 *  wait forever.
 *  svt-jpeg-xs.patch adds svt_jpeg_xs_sync_decoder_*, the same stages called
 *  in order on the caller's thread, and that is what this file uses.
 *
 *  Colour: a JPEG XS codestream says how many components there are, their
 *  sampling and depth, and whether the reversible colour transform was used
 *  (Cpih = 1, decoded straight to R, G, B). It does not say which matrix the
 *  Y'CbCr components follow. They are taken here as BT.709 in video range,
 *  JPEG XS being a broadcast mezzanine codec (SMPTE ST 2110-22), with chroma
 *  repeated, never interpolated. The conversion is done in integers, so the
 *  native build and the wasm one give the same bytes. Grey is copied to the
 *  three channels and alpha dropped: a grey or RGBA pid has no adaptation
 *  path to writegen in this build.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "SvtJpegxsDec.h"
#include "jxs_decode.h"

struct jxs_rgb
{
	svt_jpeg_xs_sync_decoder_t *dec;
	svt_jpeg_xs_image_config_t cfg;
	svt_jpeg_xs_image_buffer_t img;
	char desc[64];
};

static const char *format_name(ColourFormat_t f)
{
	switch (f) {
	case COLOUR_FORMAT_PLANAR_YUV400: return "Y";
	case COLOUR_FORMAT_PLANAR_YUV420: return "YUV 4:2:0";
	case COLOUR_FORMAT_PLANAR_YUV422: return "YUV 4:2:2";
	case COLOUR_FORMAT_PLANAR_YUV444: return "YUV 4:4:4";
	case COLOUR_FORMAT_PLANAR_4_COMPONENTS: return "YUVA 4:4:4:4";
	case COLOUR_FORMAT_GRAY: return "grey";
	case COLOUR_FORMAT_PLANAR_YUV422_ALPHA: return "YUVA 4:2:2:4";
	case COLOUR_FORMAT_PLANAR_RGB: return "RGB (RCT)";
	case COLOUR_FORMAT_PLANAR_RGBA: return "RGBA (RCT)";
	default: return NULL;
	}
}

void jxs_rgb_close(jxs_rgb *d)
{
	if (!d) return;
	for (int c = 0; c < 4; c++)
		free(d->img.data_yuv[c]);
	svt_jpeg_xs_sync_decoder_close(d->dec);
	free(d);
}

int jxs_rgb_open(const unsigned char *frame, size_t size, unsigned long long cpu_flags, jxs_rgb **out)
{
	jxs_rgb *d;
	const char *name;
	*out = NULL;
	d = calloc(1, sizeof(*d));
	if (!d) return JXS_RGB_OUT_OF_MEM;
	if (svt_jpeg_xs_sync_decoder_open(frame, size, cpu_flags, 0, &d->cfg, &d->dec)) {
		free(d);
		return JXS_RGB_INVALID;
	}
	name = format_name(d->cfg.format);
	if (!name || d->cfg.components_num > 4 || d->cfg.bit_depth < 8 || d->cfg.bit_depth > 16 || !d->cfg.width || !d->cfg.height) {
		jxs_rgb_close(d);
		return JXS_RGB_UNSUPPORTED;
	}
	for (int c = 0; c < d->cfg.components_num; c++) {
		d->img.data_yuv[c] = malloc(d->cfg.components[c].byte_size);
		if (!d->img.data_yuv[c]) {
			jxs_rgb_close(d);
			return JXS_RGB_OUT_OF_MEM;
		}
		d->img.stride[c] = d->cfg.components[c].width;
		d->img.alloc_size[c] = d->cfg.components[c].byte_size;
	}
	snprintf(d->desc, sizeof(d->desc), "%s %u-bit", name, (unsigned)d->cfg.bit_depth);
	*out = d;
	return JXS_RGB_OK;
}

void jxs_rgb_size(const jxs_rgb *d, unsigned *w, unsigned *h)
{
	*w = d->cfg.width;
	*h = d->cfg.height;
}

const char *jxs_rgb_describe(const jxs_rgb *d)
{
	return d->desc;
}

unsigned jxs_rgb_planes(const jxs_rgb *d, unsigned *depth, unsigned w[4], unsigned h[4], const void *plane[4])
{
	*depth = d->cfg.bit_depth;
	for (int c = 0; c < d->cfg.components_num; c++) {
		w[c] = d->cfg.components[c].width;
		h[c] = d->cfg.components[c].height;
		plane[c] = d->img.data_yuv[c];
	}
	return d->cfg.components_num;
}

static inline int32_t sample(const jxs_rgb *d, int c, uint32_t x, uint32_t y)
{
	/* chroma sited with the first luma sample of its group, repeated */
	x = x * d->cfg.components[c].width / d->cfg.width;
	y = y * d->cfg.components[c].height / d->cfg.height;
	size_t i = (size_t)y * d->img.stride[c] + x;
	return d->cfg.bit_depth <= 8 ? ((const uint8_t *)d->img.data_yuv[c])[i] : ((const uint16_t *)d->img.data_yuv[c])[i];
}

static inline uint8_t clip8(int64_t v)
{
	return v < 0 ? 0 : v > 255 ? 255 : (uint8_t)v;
}

/* BT.709 video range, coefficients times 2^16:
 *   R = 255/219 Y' + 255/224 * 1.5748 Cr
 *   G = 255/219 Y' - 255/224 * (0.1873 Cb + 0.4681 Cr)
 *   B = 255/219 Y' + 255/224 * 1.8556 Cb
 * with Y' = Y - 16 s, Cb = U - 128 s, Cr = V - 128 s, s = 2^(depth - 8),
 * and the whole divided by s. Kr = 0.2126, Kb = 0.0722. */
#define C_Y 76309  /* 255/219 */
#define C_RV 117489 /* 255/224 * 2 (1 - Kr) */
#define C_GU 13975  /* 255/224 * 2 Kb (1 - Kb) / (1 - Kr - Kb) */
#define C_GV 34925  /* 255/224 * 2 Kr (1 - Kr) / (1 - Kr - Kb) */
#define C_BU 138438 /* 255/224 * 2 (1 - Kb) */

static void to_rgb(const jxs_rgb *d, unsigned char *rgb)
{
	const uint32_t W = d->cfg.width, H = d->cfg.height, depth = d->cfg.bit_depth;
	const int64_t maxv = (1 << depth) - 1;
	const int shift = 16 + depth - 8;
	const int64_t half = (int64_t)1 << (shift - 1);
	const int64_t s = (int64_t)1 << (depth - 8);
	const ColourFormat_t f = d->cfg.format;

	for (uint32_t y = 0; y < H; y++) {
		unsigned char *o = rgb + (size_t)y * W * 3;
		for (uint32_t x = 0; x < W; x++, o += 3) {
			if (f == COLOUR_FORMAT_PLANAR_RGB || f == COLOUR_FORMAT_PLANAR_RGBA) {
				for (int c = 0; c < 3; c++)
					o[c] = (uint8_t)((sample(d, c, x, y) * 255 + maxv / 2) / maxv);
			}
			else if (f == COLOUR_FORMAT_GRAY || f == COLOUR_FORMAT_PLANAR_YUV400) {
				o[0] = o[1] = o[2] = (uint8_t)((sample(d, 0, x, y) * 255 + maxv / 2) / maxv);
			}
			else {
				int64_t Y = (sample(d, 0, x, y) - 16 * s) * C_Y;
				int64_t U = sample(d, 1, x, y) - 128 * s;
				int64_t V = sample(d, 2, x, y) - 128 * s;
				o[0] = clip8((Y + C_RV * V + half) >> shift);
				o[1] = clip8((Y - C_GU * U - C_GV * V + half) >> shift);
				o[2] = clip8((Y + C_BU * U + half) >> shift);
			}
		}
	}
}

int jxs_rgb_decode(jxs_rgb *d, const unsigned char *frame, size_t size, unsigned char *rgb, size_t *used)
{
	uint32_t n = 0;
	SvtJxsErrorType_t err = svt_jpeg_xs_sync_decoder_decode(d->dec, frame, size, &d->img, &n);
	if (err == SvtJxsErrorDecoderConfigChange) return JXS_RGB_CONFIG_CHANGE;
	if (err) return JXS_RGB_INVALID;
	if (used) *used = n;
	if (rgb) to_rgb(d, rgb);
	return JXS_RGB_OK;
}
