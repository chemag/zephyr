/*
 * SPDX-FileCopyrightText: Copyright The Zephyr Project Contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <zephyr/sys/util.h>
#include <zephyr/ztest.h>

#include <minih264e.h>

#define WIDTH         176
#define HEIGHT        144
#define CHROMA_WIDTH  (WIDTH / 2)
#define CHROMA_HEIGHT (HEIGHT / 2)
#define GOP           30

#define NAL_TYPE_SLICE 1U
#define NAL_TYPE_IDR   5U
#define NAL_TYPE_SPS   7U
#define NAL_TYPE_PPS   8U

#define PROFILE_BASELINE 66U
/* constraint_set0_flag and constraint_set1_flag: Constrained Baseline */
#define CONSTRAINTS_CBP  0xc0U

/* At 176x144 the encoder asks for about 111 KiB and 63 KiB */
static uint8_t persist[128 * 1024] __aligned(64);
static uint8_t scratch[64 * 1024] __aligned(64);

static uint8_t luma[WIDTH * HEIGHT];
static uint8_t cb[CHROMA_WIDTH * CHROMA_HEIGHT];
static uint8_t cr[CHROMA_WIDTH * CHROMA_HEIGHT];

struct nal_summary {
	uint32_t count[32];
	uint8_t profile;
	uint8_t constraints;
};

/* A diagonal luma ramp that moves with the frame number, over fixed chroma ramps */
static void fill_frame(int frame)
{
	for (int y = 0; y < HEIGHT; y++) {
		for (int x = 0; x < WIDTH; x++) {
			luma[(y * WIDTH) + x] = (uint8_t)(16 + (((x + y + (4 * frame)) * 200) /
								(WIDTH + HEIGHT + 16)));
		}
	}
	for (int y = 0; y < CHROMA_HEIGHT; y++) {
		for (int x = 0; x < CHROMA_WIDTH; x++) {
			cb[(y * CHROMA_WIDTH) + x] = (uint8_t)(84 + (x / 2));
			cr[(y * CHROMA_WIDTH) + x] = (uint8_t)(92 + (y / 2));
		}
	}
}

static void summarize(const uint8_t *data, size_t size, struct nal_summary *summary)
{
	memset(summary, 0, sizeof(*summary));

	for (size_t i = 0; (i + 3U) < size; i++) {
		if ((data[i] != 0U) || (data[i + 1U] != 0U) || (data[i + 2U] != 1U)) {
			continue;
		}

		uint8_t type = data[i + 3U] & 0x1fU;

		summary->count[type]++;
		if ((type == NAL_TYPE_SPS) && ((i + 5U) < size)) {
			summary->profile = data[i + 4U];
			summary->constraints = data[i + 5U];
		}
		i += 3U;
	}
}

static H264E_persist_t *encoder_create(void)
{
	H264E_create_param_t create = {0};
	int persist_bytes;
	int scratch_bytes;
	int ret;

	create.width = WIDTH;
	create.height = HEIGHT;
	create.gop = GOP;
	create.const_input_flag = 1;

	ret = H264E_sizeof(&create, &persist_bytes, &scratch_bytes);
	zassert_equal(ret, H264E_STATUS_SUCCESS, "H264E_sizeof failed: %d", ret);
	zassert_true((persist_bytes > 0) && ((size_t)persist_bytes <= sizeof(persist)),
		     "%d persistent bytes", persist_bytes);
	zassert_true((scratch_bytes > 0) && ((size_t)scratch_bytes <= sizeof(scratch)),
		     "%d scratch bytes", scratch_bytes);

	ret = H264E_init((H264E_persist_t *)persist, &create);
	zassert_equal(ret, H264E_STATUS_SUCCESS, "H264E_init failed: %d", ret);

	return (H264E_persist_t *)persist;
}

static size_t encode_frame(H264E_persist_t *enc, int frame, int frame_type, int qp,
			   struct nal_summary *summary)
{
	H264E_run_param_t run = {0};
	H264E_io_yuv_t yuv = {
		.yuv = {luma, cb, cr},
		.stride = {WIDTH, CHROMA_WIDTH, CHROMA_WIDTH},
	};
	unsigned char *coded;
	int coded_bytes = 0;
	int ret;

	run.frame_type = frame_type;
	run.qp_min = qp;
	run.qp_max = qp;

	fill_frame(frame);
	ret = H264E_encode(enc, (H264E_scratch_t *)scratch, &run, &yuv, &coded, &coded_bytes);
	zassert_equal(ret, H264E_STATUS_SUCCESS, "frame %d: H264E_encode failed: %d", frame, ret);
	zassert_true(coded_bytes > 0, "frame %d: %d bytes", frame, coded_bytes);

	summarize(coded, (size_t)coded_bytes, summary);

	return (size_t)coded_bytes;
}

static void check_key_frame(const struct nal_summary *summary, int frame)
{
	zassert_equal(summary->count[NAL_TYPE_SPS], 1U, "frame %d: no SPS", frame);
	zassert_equal(summary->count[NAL_TYPE_PPS], 1U, "frame %d: no PPS", frame);
	zassert_equal(summary->count[NAL_TYPE_IDR], 1U, "frame %d: no IDR slice", frame);
	zassert_equal(summary->count[NAL_TYPE_SLICE], 0U, "frame %d: non-IDR slice", frame);
	zassert_equal(summary->profile, PROFILE_BASELINE, "frame %d: profile_idc %u", frame,
		      summary->profile);
	zassert_equal(summary->constraints, CONSTRAINTS_CBP, "frame %d: constraint flags 0x%02x",
		      frame, summary->constraints);
}

static void check_inter_frame(const struct nal_summary *summary, int frame)
{
	zassert_equal(summary->count[NAL_TYPE_SLICE], 1U, "frame %d: no non-IDR slice", frame);
	zassert_equal(summary->count[NAL_TYPE_IDR], 0U, "frame %d: IDR slice", frame);
	zassert_equal(summary->count[NAL_TYPE_SPS], 0U, "frame %d: SPS", frame);
	zassert_equal(summary->count[NAL_TYPE_PPS], 0U, "frame %d: PPS", frame);
}

ZTEST(minih264, test_stream_structure)
{
	H264E_persist_t *enc = encoder_create();
	struct nal_summary summary;

	encode_frame(enc, 0, H264E_FRAME_TYPE_DEFAULT, 26, &summary);
	check_key_frame(&summary, 0);

	for (int frame = 1; frame < 4; frame++) {
		encode_frame(enc, frame, H264E_FRAME_TYPE_DEFAULT, 26, &summary);
		check_inter_frame(&summary, frame);
	}
}

ZTEST(minih264, test_key_frame_on_request)
{
	H264E_persist_t *enc = encoder_create();
	struct nal_summary summary;

	encode_frame(enc, 0, H264E_FRAME_TYPE_DEFAULT, 26, &summary);
	encode_frame(enc, 1, H264E_FRAME_TYPE_DEFAULT, 26, &summary);
	check_inter_frame(&summary, 1);

	/* Well before the end of the GOP */
	encode_frame(enc, 2, H264E_FRAME_TYPE_KEY, 26, &summary);
	check_key_frame(&summary, 2);

	encode_frame(enc, 3, H264E_FRAME_TYPE_DEFAULT, 26, &summary);
	check_inter_frame(&summary, 3);
}

ZTEST(minih264, test_qp_range)
{
	struct nal_summary summary;
	size_t fine;
	size_t coarse;

	fine = encode_frame(encoder_create(), 0, H264E_FRAME_TYPE_DEFAULT, 10, &summary);
	coarse = encode_frame(encoder_create(), 0, H264E_FRAME_TYPE_DEFAULT, 51, &summary);

	zassert_true(coarse < fine, "QP 51 gave %zu bytes, QP 10 gave %zu", coarse, fine);
}

ZTEST(minih264, test_invalid_size)
{
	H264E_create_param_t create = {0};
	int persist_bytes;
	int scratch_bytes;
	int ret;

	create.width = 0;
	create.height = HEIGHT;
	create.gop = GOP;
	ret = H264E_sizeof(&create, &persist_bytes, &scratch_bytes);
	zassert_equal(ret, H264E_STATUS_BAD_PARAMETER, "zero width: %d", ret);

	create.width = WIDTH - 1;
	ret = H264E_sizeof(&create, &persist_bytes, &scratch_bytes);
	zassert_equal(ret, H264E_STATUS_SIZE_NOT_MULTIPLE_2, "odd width: %d", ret);
}

ZTEST_SUITE(minih264, NULL, NULL, NULL, NULL, NULL);
