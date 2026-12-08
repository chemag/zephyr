/*
 * SPDX-FileCopyrightText: Copyright The Zephyr Project Contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <zephyr/sys/util.h>
#include <zephyr/ztest.h>

#include <H264SwDecApi.h>

#define WIDTH         64
#define HEIGHT        48
#define CHROMA_WIDTH  (WIDTH / 2)
#define CHROMA_HEIGHT (HEIGHT / 2)
#define FRAMES        4
#define MAX_CALLS     64

/*
 * Four 64x48 frames of the pattern in the luma(), cb() and cr() functions below, encoded by
 * x264 as Constrained Baseline at QP 20 (SPS, PPS, one IDR picture and three P pictures),
 * without the SEI message x264 adds:
 *
 * ffmpeg -f rawvideo -pix_fmt yuv420p -s 64x48 -r 30 -i pattern.yuv -c:v libx264
 *   -profile:v baseline -qp 20 -g 30 -threads 1 -x264-params psy=0:scenecut=0
 *   -bsf:v filter_units=remove_types=6 -f h264 stream.264
 */
static const uint8_t stream[] = {
	0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0xc0, 0x0a, 0xd9, 0x04, 0x7a, 0x10, 0x00, 0x00, 0x03,
	0x00, 0x10, 0x00, 0x00, 0x03, 0x03, 0xc0, 0xf1, 0x22, 0x64, 0x80, 0x00, 0x00, 0x00, 0x01,
	0x68, 0xcb, 0x81, 0xbc, 0x80, 0x00, 0x00, 0x01, 0x65, 0x88, 0x84, 0x3f, 0xc4, 0xa2, 0x25,
	0x22, 0x2f, 0xd4, 0x2e, 0x00, 0x02, 0x13, 0xea, 0x78, 0x7c, 0x9e, 0x1e, 0x78, 0x1e, 0x78,
	0x7e, 0x24, 0x3f, 0x85, 0xca, 0xa9, 0xe7, 0xc9, 0xe1, 0xe2, 0x20, 0x03, 0x88, 0x80, 0xd0,
	0x4f, 0x07, 0x00, 0x02, 0xb4, 0x00, 0xe0, 0x01, 0x88, 0xad, 0xed, 0xdd, 0xdd, 0xed, 0xed,
	0xdd, 0xdd, 0xc4, 0x41, 0x62, 0x13, 0xc0, 0x70, 0x00, 0x2b, 0x40, 0x0e, 0x00, 0x18, 0x89,
	0xdd, 0xdd, 0xdd, 0xdd, 0xdd, 0xdd, 0xdd, 0xdc, 0x44, 0xb9, 0x09, 0xe0, 0x38, 0x00, 0x15,
	0xa0, 0x07, 0x00, 0x0c, 0x44, 0xee, 0xee, 0xee, 0xee, 0xee, 0xee, 0xee, 0xee, 0x22, 0x0b,
	0x19, 0x4b, 0x28, 0x14, 0x83, 0x2d, 0x7c, 0x2e, 0x57, 0xc4, 0x87, 0x3c, 0x48, 0x72, 0x24,
	0x39, 0x12, 0x1c, 0xa2, 0x24, 0x84, 0xe1, 0x70, 0x02, 0xc8, 0xc8, 0x6e, 0x27, 0x26, 0x08,
	0x92, 0x1b, 0x89, 0x25, 0x5b, 0x22, 0x20, 0x91, 0x48, 0x8b, 0xc6, 0xbc, 0x48, 0x71, 0x7c,
	0x79, 0x57, 0x8f, 0x2c, 0x9c, 0xac, 0x9e, 0x7f, 0x11, 0x04, 0x84, 0xe1, 0x72, 0xc8, 0x6d,
	0x03, 0x2a, 0x24, 0x91, 0xf5, 0xa9, 0x49, 0x1e, 0x58, 0x00, 0x00, 0x00, 0x01, 0x41, 0x9a,
	0x39, 0xfc, 0x3c, 0xaf, 0xf5, 0x7f, 0xab, 0xfd, 0x5f, 0xaa, 0xbf, 0xd5, 0xfe, 0xaf, 0xd5,
	0x5f, 0x58, 0x78, 0x3e, 0xb1, 0xf1, 0xdc, 0xc8, 0xca, 0x28, 0x9c, 0x51, 0x38, 0x00, 0x00,
	0x00, 0x01, 0x41, 0x9a, 0x54, 0x7f, 0x82, 0x05, 0x7f, 0x75, 0x7f, 0xd5, 0x1d, 0xfd, 0x5f,
	0xed, 0x5f, 0xf5, 0x7f, 0xd5, 0xff, 0x57, 0xd7, 0x82, 0x00, 0xfa, 0xfc, 0xc7, 0x74, 0x01,
	0xc5, 0x13, 0x8a, 0x25, 0xe0, 0x00, 0x00, 0x00, 0x01, 0x41, 0x9a, 0x63, 0xfc, 0x10, 0x2b,
	0xfe, 0xaf, 0xfa, 0xbf, 0xea, 0xff, 0xab, 0xfe, 0xa8, 0xef, 0xea, 0xff, 0xab, 0xf4, 0x04,
	0x60, 0x52, 0xa3, 0xb7, 0x54, 0xa3, 0xb6, 0x28, 0x97, 0x8a, 0x25, 0xe0,
};

/* The decoder removes emulation prevention bytes in place, so it decodes a copy */
static uint8_t work[sizeof(stream)];

struct decode_result {
	uint32_t pictures;
	uint32_t width;
	uint32_t height;
	bool stream_error;
	bool pattern_match[FRAMES];
};

static uint8_t luma(int x, int y, int frame)
{
	return (uint8_t)(16 + (((x + y + (4 * frame)) * 200) / (WIDTH + HEIGHT + (4 * FRAMES))));
}

static uint8_t cb(int x)
{
	return (uint8_t)(120 + (x / 2));
}

static uint8_t cr(int y)
{
	return (uint8_t)(122 + (y / 2));
}

/* PSNR of at least 40 dB: mean squared error at most 255^2 / 10^4 */
static bool close_enough(uint64_t squared_error, uint32_t samples)
{
	return (squared_error * 10000U) <= (65025ULL * samples);
}

static bool matches_pattern(const uint8_t *picture, int frame)
{
	const uint8_t *u = picture + (WIDTH * HEIGHT);
	const uint8_t *v = u + (CHROMA_WIDTH * CHROMA_HEIGHT);
	uint64_t y_error = 0U;
	uint64_t c_error = 0U;

	for (int y = 0; y < HEIGHT; y++) {
		for (int x = 0; x < WIDTH; x++) {
			int diff = (int)picture[(y * WIDTH) + x] - (int)luma(x, y, frame);

			y_error += (uint64_t)(diff * diff);
		}
	}
	for (int y = 0; y < CHROMA_HEIGHT; y++) {
		for (int x = 0; x < CHROMA_WIDTH; x++) {
			int diff_u = (int)u[(y * CHROMA_WIDTH) + x] - (int)cb(x);
			int diff_v = (int)v[(y * CHROMA_WIDTH) + x] - (int)cr(y);

			c_error += (uint64_t)((diff_u * diff_u) + (diff_v * diff_v));
		}
	}

	return close_enough(y_error, WIDTH * HEIGHT) &&
	       close_enough(c_error, 2U * CHROMA_WIDTH * CHROMA_HEIGHT);
}

static void collect_pictures(H264SwDecInst dec, uint32_t end_of_stream,
			     struct decode_result *result)
{
	H264SwDecPicture picture;

	while (H264SwDecNextPicture(dec, &picture, end_of_stream) == H264SWDEC_PIC_RDY) {
		if (result->pictures < FRAMES) {
			result->pattern_match[result->pictures] = matches_pattern(
				(const uint8_t *)picture.pOutputPicture, (int)result->pictures);
		}
		result->pictures++;
	}
}

static void decode(H264SwDecInst dec, const uint8_t *data, struct decode_result *result)
{
	H264SwDecInput input = {
		.pStream = work,
		.dataLen = (u32)sizeof(work),
	};
	H264SwDecOutput output;

	memcpy(work, data, sizeof(work));
	memset(result, 0, sizeof(*result));

	for (int calls = 0; (input.dataLen > 0U) && (calls < MAX_CALLS); calls++) {
		H264SwDecRet ret = H264SwDecDecode(dec, &input, &output);
		u32 used = (u32)(output.pStrmCurrPos - input.pStream);

		zassert_true((ret != H264SWDEC_PARAM_ERR) && (ret != H264SWDEC_NOT_INITIALIZED) &&
				     (ret != H264SWDEC_MEMFAIL),
			     "H264SwDecDecode returned %d", ret);
		zassert_true(used <= input.dataLen, "decoder consumed %u of %u bytes", used,
			     input.dataLen);

		if (ret == H264SWDEC_HDRS_RDY_BUFF_NOT_EMPTY) {
			H264SwDecInfo info;

			zassert_equal(H264SwDecGetInfo(dec, &info), H264SWDEC_OK);
			result->width = info.picWidth;
			result->height = info.picHeight;
		} else if ((ret == H264SWDEC_PIC_RDY) ||
			   (ret == H264SWDEC_PIC_RDY_BUFF_NOT_EMPTY)) {
			collect_pictures(dec, 0U, result);
		} else if (ret == H264SWDEC_STRM_ERR) {
			result->stream_error = true;
		}

		if (used == 0U) {
			break;
		}
		input.pStream += used;
		input.dataLen -= used;
	}

	collect_pictures(dec, 1U, result);
}

static H264SwDecInst decoder_create(void)
{
	H264SwDecInst dec = NULL;
	H264SwDecRet ret = H264SwDecInit(&dec, 0U);

	zassert_equal(ret, H264SWDEC_OK, "H264SwDecInit failed: %d", ret);
	zassert_not_null(dec);

	return dec;
}

static bool size_within_limits(void)
{
	return (WIDTH <= CONFIG_H264SWDEC_MAX_FRAME_WIDTH) &&
	       (HEIGHT <= CONFIG_H264SWDEC_MAX_FRAME_HEIGHT) &&
	       ((WIDTH * HEIGHT) <= CONFIG_H264SWDEC_MAX_FRAME_SIZE);
}

ZTEST(h264swdec, test_decode)
{
	struct decode_result result;
	H264SwDecInst dec;

	if (!size_within_limits()) {
		ztest_test_skip();
	}

	dec = decoder_create();
	decode(dec, stream, &result);
	H264SwDecRelease(dec);

	zassert_false(result.stream_error, "stream error");
	zassert_equal(result.width, WIDTH, "width %u", result.width);
	zassert_equal(result.height, HEIGHT, "height %u", result.height);
	zassert_equal(result.pictures, FRAMES, "%u pictures", result.pictures);
	for (int i = 0; i < FRAMES; i++) {
		zassert_true(result.pattern_match[i], "picture %d does not match the source", i);
	}
}

ZTEST(h264swdec, test_corrupt_stream)
{
	static uint8_t corrupt[sizeof(stream)];
	struct decode_result result;
	H264SwDecInst dec;

	if (!size_within_limits()) {
		ztest_test_skip();
	}

	/* Keep the parameter sets, damage the slice data */
	memcpy(corrupt, stream, sizeof(stream));
	for (size_t i = 40U; i < sizeof(corrupt); i += 7U) {
		corrupt[i] ^= 0x55U;
	}

	/* decode() fails the test on a parameter or memory error */
	dec = decoder_create();
	decode(dec, corrupt, &result);
	H264SwDecRelease(dec);
	zassert_true(result.pictures <= FRAMES, "%u pictures", result.pictures);

	/* The error paths returned all their memory to the heap */
	dec = decoder_create();
	decode(dec, stream, &result);
	H264SwDecRelease(dec);
	zassert_equal(result.pictures, FRAMES, "%u pictures", result.pictures);
	for (int i = 0; i < FRAMES; i++) {
		zassert_true(result.pattern_match[i], "picture %d does not match the source", i);
	}
}

ZTEST(h264swdec, test_memory_released)
{
	struct decode_result result;

	if (!size_within_limits()) {
		ztest_test_skip();
	}

	/* The heap holds one decoder, so a leak makes a later iteration fail */
	for (int i = 0; i < 16; i++) {
		H264SwDecInst dec = decoder_create();

		decode(dec, stream, &result);
		H264SwDecRelease(dec);
		zassert_equal(result.pictures, FRAMES, "iteration %d: %u pictures", i,
			      result.pictures);
	}
}

ZTEST(h264swdec, test_size_limit)
{
	struct decode_result result;
	H264SwDecInst dec;

	if (size_within_limits()) {
		ztest_test_skip();
	}

	dec = decoder_create();
	decode(dec, stream, &result);
	H264SwDecRelease(dec);

	zassert_true(result.stream_error, "an oversized SPS was accepted");
	zassert_equal(result.pictures, 0U, "%u pictures", result.pictures);
}

ZTEST_SUITE(h264swdec, NULL, NULL, NULL, NULL, NULL);
