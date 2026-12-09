/*
 *			GPAC - Multimedia Framework C SDK
 *
 *  This file is part of GPAC / JPEG XS decoder filter, based on Intel's
 *  SVT-JPEG-XS (https://github.com/OpenVisualCloud/SVT-JPEG-XS,
 *  BSD-2-Clause-Patent).
 *
 *  JPEG XS (ISO/IEC 21122) is a low-latency, visually lossless wavelet intra
 *  codec for production links (SMPTE ST 2110-22, IPMX) and mezzanine files.
 *  This filter reads it two ways:
 *   - as a link in a chain: isobmff parses an MP4 whose sample entry is
 *     'jxsm' (ISO/IEC 21122-3) and, for a codec GPAC does not know, emits a
 *     pid whose codec id is that 4CC along with the picture size. The size is
 *     therefore known at configure_pid, where the output geometry is
 *     announced - GPAC resolves the graph there - and the chain can end in an
 *     encoder;
 *   - as a whole file: a .jxs raw codestream, decoded as a still picture (the
 *     first frame, if frames follow one another in the file).
 *
 *  The output is RGB24: an RGBA pid has no adaptation path to writegen in
 *  this build. The decoding itself is in
 *  jxs_decode.c, which knows nothing of GPAC.
 */

#include <gpac/filters.h>
#include <gpac/constants.h>
#include <string.h>

#include "jxs_decode.h"

typedef struct
{
	GF_FilterPid *ipid, *opid;
	jxs_rgb *dec;
	Bool whole_file;
	u32 width, height;
} GF_JxsDecCtx;

static GF_Err jxsdec_configure_pid(GF_Filter *filter, GF_FilterPid *pid, Bool is_remove)
{
	const GF_PropertyValue *p;
	GF_JxsDecCtx *ctx = (GF_JxsDecCtx *)gf_filter_get_udta(filter);

	if (is_remove)
	{
		if (ctx->opid)
		{
			gf_filter_pid_remove(ctx->opid);
			ctx->opid = NULL;
		}
		ctx->ipid = NULL;
		jxs_rgb_close(ctx->dec);
		ctx->dec = NULL;
		return GF_OK;
	}
	if (!gf_filter_pid_check_caps(pid))
		return GF_NOT_SUPPORTED;

	ctx->ipid = pid;
	p = gf_filter_pid_get_property(pid, GF_PROP_PID_STREAM_TYPE);
	ctx->whole_file = (p && p->value.uint == GF_STREAM_FILE) ? GF_TRUE : GF_FALSE;

	if (!ctx->opid)
		ctx->opid = gf_filter_pid_new(filter);

	if (ctx->whole_file)
	{
		/* the size is only known once the file is read: announce RGB now, the
		 * image path resolves on it (see dec_qoi.c) */
		gf_filter_pid_set_framing_mode(pid, GF_TRUE);
		gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_STREAM_TYPE, &PROP_UINT(GF_STREAM_VISUAL));
		gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_CODECID, &PROP_UINT(GF_CODECID_RAW));
		gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_PIXFMT, &PROP_UINT(GF_PIXEL_RGB));
		return GF_OK;
	}

	p = gf_filter_pid_get_property(pid, GF_PROP_PID_WIDTH);
	ctx->width = p ? p->value.uint : 0;
	p = gf_filter_pid_get_property(pid, GF_PROP_PID_HEIGHT);
	ctx->height = p ? p->value.uint : 0;
	if (!ctx->width || !ctx->height)
	{
		GF_LOG(GF_LOG_ERROR, GF_LOG_CODEC, ("[JXSDec] The pid carries no picture size\n"));
		return GF_NOT_SUPPORTED;
	}

	gf_filter_pid_copy_properties(ctx->opid, pid);
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_STREAM_TYPE, &PROP_UINT(GF_STREAM_VISUAL));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_CODECID, &PROP_UINT(GF_CODECID_RAW));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_PIXFMT, &PROP_UINT(GF_PIXEL_RGB));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_WIDTH, &PROP_UINT(ctx->width));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_HEIGHT, &PROP_UINT(ctx->height));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_STRIDE, &PROP_UINT(ctx->width * 3));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_DECODER_CONFIG, NULL);
	return GF_OK;
}

static const char *jxs_err(int res)
{
	switch (res)
	{
	case JXS_RGB_OUT_OF_MEM: return "out of memory";
	case JXS_RGB_CONFIG_CHANGE: return "picture header differs from the first frame";
	case JXS_RGB_UNSUPPORTED: return "unsupported component layout";
	default: return "invalid codestream";
	}
}

/* open the decoder on the first frame; reopen on a change of picture header */
static GF_Err jxsdec_open(GF_JxsDecCtx *ctx, const u8 *data, u32 size)
{
	unsigned w, h;
	int res;
	jxs_rgb_close(ctx->dec);
	ctx->dec = NULL;
	res = jxs_rgb_open(data, size, 0, &ctx->dec);
	if (res != JXS_RGB_OK)
	{
		GF_LOG(GF_LOG_ERROR, GF_LOG_CODEC, ("[JXSDec] Cannot open the codestream (%s)\n", jxs_err(res)));
		return (res == JXS_RGB_OUT_OF_MEM) ? GF_OUT_OF_MEM : GF_NON_COMPLIANT_BITSTREAM;
	}
	jxs_rgb_size(ctx->dec, &w, &h);
	GF_LOG(GF_LOG_INFO, GF_LOG_CODEC, ("[JXSDec] %ux%u, %s\n", w, h, jxs_rgb_describe(ctx->dec)));
	if (ctx->whole_file)
	{
		ctx->width = w;
		ctx->height = h;
		gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_WIDTH, &PROP_UINT(w));
		gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_HEIGHT, &PROP_UINT(h));
		gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_STRIDE, &PROP_UINT(w * 3));
	}
	else if (w != ctx->width || h != ctx->height)
	{
		GF_LOG(GF_LOG_ERROR, GF_LOG_CODEC, ("[JXSDec] Codestream is %ux%u, the container says %ux%u\n", w, h, ctx->width, ctx->height));
		jxs_rgb_close(ctx->dec);
		ctx->dec = NULL;
		return GF_NON_COMPLIANT_BITSTREAM;
	}
	return GF_OK;
}

static GF_Err jxsdec_process(GF_Filter *filter)
{
	GF_FilterPacket *pck, *dst_pck;
	const u8 *data;
	u8 *output;
	u32 size;
	int res;
	GF_Err e;
	GF_JxsDecCtx *ctx = (GF_JxsDecCtx *)gf_filter_get_udta(filter);

	pck = gf_filter_pid_get_packet(ctx->ipid);
	if (!pck)
	{
		if (gf_filter_pid_is_eos(ctx->ipid))
		{
			gf_filter_pid_set_eos(ctx->opid);
			return GF_EOS;
		}
		return GF_OK;
	}
	data = gf_filter_pck_get_data(pck, &size);
	if (!data || !size)
	{
		gf_filter_pid_drop_packet(ctx->ipid);
		return GF_OK;
	}

	if (!ctx->dec)
	{
		e = jxsdec_open(ctx, data, size);
		if (e)
		{
			gf_filter_pid_drop_packet(ctx->ipid);
			return e;
		}
	}

	dst_pck = gf_filter_pck_new_alloc(ctx->opid, ctx->width * ctx->height * 3, &output);
	if (!dst_pck)
	{
		gf_filter_pid_drop_packet(ctx->ipid);
		return GF_OUT_OF_MEM;
	}

	res = jxs_rgb_decode(ctx->dec, data, size, output, NULL);
	if (res == JXS_RGB_CONFIG_CHANGE)
	{
		e = jxsdec_open(ctx, data, size);
		res = e ? JXS_RGB_INVALID : jxs_rgb_decode(ctx->dec, data, size, output, NULL);
	}
	if (res != JXS_RGB_OK)
	{
		gf_filter_pck_discard(dst_pck);
		gf_filter_pid_drop_packet(ctx->ipid);
		GF_LOG(GF_LOG_ERROR, GF_LOG_CODEC, ("[JXSDec] Failed to decode a frame (%s)\n", jxs_err(res)));
		return (res == JXS_RGB_OUT_OF_MEM) ? GF_OUT_OF_MEM : GF_NON_COMPLIANT_BITSTREAM;
	}

	if (ctx->whole_file)
	{
		gf_filter_pck_set_cts(dst_pck, 0);
	}
	else
	{
		/* source first: this carries the timing the demuxer put on the packet */
		gf_filter_pck_merge_properties(pck, dst_pck);
	}
	gf_filter_pck_set_sap(dst_pck, GF_FILTER_SAP_1); /* JPEG XS is intra only */
	gf_filter_pck_send(dst_pck);
	gf_filter_pid_drop_packet(ctx->ipid);

	if (ctx->whole_file)
	{
		gf_filter_pid_set_eos(ctx->opid);
		return GF_EOS;
	}
	return GF_OK;
}

static void jxsdec_finalize(GF_Filter *filter)
{
	GF_JxsDecCtx *ctx = (GF_JxsDecCtx *)gf_filter_get_udta(filter);
	jxs_rgb_close(ctx->dec);
	ctx->dec = NULL;
}

static const GF_FilterCapability JxsDecCaps[] =
	{
		CAP_UINT(GF_CAPS_INPUT, GF_PROP_PID_STREAM_TYPE, GF_STREAM_VISUAL),
		CAP_UINT(GF_CAPS_INPUT, GF_PROP_PID_CODECID, GF_4CC('j', 'x', 's', 'm')),
		CAP_UINT(GF_CAPS_OUTPUT, GF_PROP_PID_STREAM_TYPE, GF_STREAM_VISUAL),
		CAP_UINT(GF_CAPS_OUTPUT, GF_PROP_PID_CODECID, GF_CODECID_RAW),
		{0},
		CAP_UINT(GF_CAPS_INPUT, GF_PROP_PID_STREAM_TYPE, GF_STREAM_FILE),
		CAP_STRING(GF_CAPS_INPUT, GF_PROP_PID_FILE_EXT, "jxs"),
		CAP_STRING(GF_CAPS_INPUT, GF_PROP_PID_MIME, "image/jxs"),
		CAP_UINT(GF_CAPS_OUTPUT, GF_PROP_PID_STREAM_TYPE, GF_STREAM_VISUAL),
		CAP_UINT(GF_CAPS_OUTPUT, GF_PROP_PID_CODECID, GF_CODECID_RAW),
};

GF_FilterRegister JxsDecoderRegister = {
	.name = "jxsdec",
	GF_FS_SET_DESCRIPTION("JPEG XS decoder")
		GF_FS_SET_HELP("This filter decodes JPEG XS (ISO/IEC 21122) - YUV 4:2:0, 4:2:2, 4:4:4, RGB with the reversible colour transform, grey, with or without alpha, 8 to 16 bits - to RGB, through Intel's SVT-JPEG-XS. It reads MP4 files ('jxsm' sample entry, demuxed by isobmff) and .jxs raw codestreams, of which it decodes the first frame. Y'CbCr is taken as BT.709 video range; alpha is dropped.")
			.private_size = sizeof(GF_JxsDecCtx),
	SETCAPS(JxsDecCaps),
	.configure_pid = jxsdec_configure_pid,
	.process = jxsdec_process,
	.finalize = jxsdec_finalize,
};

const GF_FilterRegister *EMSCRIPTEN_KEEPALIVE jxsdec_register(GF_FilterSession *session)
{
	return &JxsDecoderRegister;
}

#include "filter_register.h"
__attribute__((constructor))
void register_jxsdec(void) {
    gf_filter_auto_register("jxsdec", jxsdec_register);
}
