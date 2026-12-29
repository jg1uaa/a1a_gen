// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2025-2026 SASANO Takayoshi <uaa@uaa.org.uk>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <math.h>
#include "output.h"
#include "rng.h"

static struct params *ppar;

static int format_index;
static int64_t samples_counter;
static FILE *fp;
static double current_tone1_freq;
static double current_tone2_freq;
static double current_volume;
static int current_tone_index;

struct tone_cache {
	int64_t usec;
	void *buf;
	void *alt_buf;
};

enum tcache_index {
	TCACHE_OFF,
	TCACHE_ON,
	TCACHE_SIZE,
};
static struct tone_cache tcache[TCACHE_SIZE];

static double wave_sine(int, int);
static double wave_square(int, int);
static double wave_saw(int, int);
static double wave_triangle(int, int);

enum wave_type {
	WAVE_SINE,
	WAVE_SQUARE,
	WAVE_SAW,
	WAVE_TRIANGLE,
};

static double (* const wave_func[])(int, int) = {
	[WAVE_SINE] = wave_sine,
	[WAVE_SQUARE] = wave_square,
	[WAVE_SAW] = wave_saw,
	[WAVE_TRIANGLE] = wave_triangle,
};

struct format_funcs {
	void *(*fill)(void *, double);
	void *(*ramp)(void *, double);
	int bytes;
};

static void *fill_u8(void *, double);
static void *fill_s16(void *, double);
static void *fill_f32(void *, double);
static void *ramp_u8(void *, double);
static void *ramp_s16(void *, double);
static void *ramp_f32(void *, double);

enum output_format {
	FORMAT_U8,
	FORMAT_S16,
	FORMAT_F32,
};

static const struct format_funcs format[] = {
	[FORMAT_U8] = {fill_u8, ramp_u8, sizeof(uint8_t)},
	[FORMAT_S16] = {fill_s16, ramp_s16, sizeof(short)},
	[FORMAT_F32] = {fill_f32, ramp_f32, sizeof(float)},
};

static void calc_bufsize(int64_t usec, int64_t *samples, int64_t *bufsize)
{
	*samples = (ppar->sample_freq * usec) / 1000000;
	*bufsize = *samples * ppar->channels * format[format_index].bytes;
}

static void init_tone_cache(void)
{
	memset(tcache, 0, sizeof(tcache));
}

static bool tone_cache_needs_invalidate(void)
{
	return (current_tone1_freq != ppar->tone1_freq) ||
		(current_tone2_freq != ppar->tone2_freq) ||
		(current_volume != ppar->volume) ||
		(current_tone_index != ppar->tone_index);
}

static void add_tone_cache(bool on, int64_t usec, void *buf, void *alt_buf)
{
	struct tone_cache *t = &tcache[on ? TCACHE_ON : TCACHE_OFF];

	free(t->buf);
	free(t->alt_buf);
	t->usec = usec;
	t->buf = buf;
	t->alt_buf = alt_buf;
}

static void *find_tone_cache(bool on, int64_t usec, int64_t *bufsize, int64_t *samples)
{
	struct tone_cache *t = &tcache[on ? TCACHE_ON : TCACHE_OFF];

	if (t->usec < usec)
		return NULL; // need to reconstruct cache

	calc_bufsize(usec, samples, bufsize);
	memcpy(t->alt_buf, t->buf, *bufsize);
	return t->alt_buf;
}

static void free_tone_cache(void)
{
	int i;

	for (i = 0; i < TCACHE_SIZE; i++) {
		free(tcache[i].buf);
		free(tcache[i].alt_buf);
	}

	init_tone_cache();
}

static double wave_sine(int pos, int cycle)
{
	return sin(2 * M_PI * pos / cycle);
}

static double wave_square(int pos, int cycle)
{
	return ((pos % cycle) < (cycle / 2)) ? 1.0 : -1.0;
}

static double wave_saw(int pos, int cycle)
{
	double v = 2.0 * (pos %= cycle) / cycle;
	return (pos < cycle / 2) ? v : (v - 2.0);
}

static double wave_triangle(int pos, int cycle)
{
	double v = 4.0 * (pos %= cycle) / cycle;
	if (pos < cycle / 4) return v;
	else if (pos < cycle * 3 / 4) return 2.0 - v;
	else return v - 4.0;
}

static void *fill_u8(void *buf, double sample)
{
	int i;
	uint8_t s;
	uint8_t *p = buf;

	s = ((uint8_t)(SCHAR_MAX * sample)) ^ 0x80;

	for (i = 0; i < ppar->channels; i++)
		*p++ = s;

	return p;
}

static void *fill_s16(void *buf, double sample)
{
	int i;
	short s;
	short *p = buf;

	s = (short)(SHRT_MAX * sample);

	for (i = 0; i < ppar->channels; i++)
		*p++ = s;

	return p;
}

static void *fill_f32(void *buf, double sample)
{
	int i;
	float *p = buf;

	for (i = 0; i < ppar->channels; i++)
		*p++ = (float)sample;

	return p;
}

static void alloc_tone(bool on, int64_t usec, int64_t *bufsize, int64_t *samples, void **buf, void **alt_buf)
{
	int64_t i;
	double t;
	void *p;

	calc_bufsize(usec, samples, bufsize);

	if ((*buf = p = malloc(*bufsize)) == NULL ||
	    (*alt_buf = malloc(*bufsize)) == NULL)
		abort();

	for (i = 0; i < *samples; i++) {
		if (on) {
			t = (*wave_func[ppar->tone_index])(i, ppar->sample_freq / ppar->tone1_freq);
			if (ppar->tone2_freq) {
				t += (*wave_func[ppar->tone_index])(i, ppar->sample_freq / ppar->tone2_freq);
				t /= 2.0;
			}
			t *= ppar->volume;
		} else {
			t = 0;
		}

		p = (*format[format_index].fill)(p, t);
	}
}

static void *ramp_u8(void *buf, double ratio)
{
	int i;
	int8_t s;
	uint8_t *p = buf;

	for (i = 0; i < ppar->channels; i++) {
		s = *p ^ 0x80;
		s *= ratio;
		*p++ = s ^ 0x80;
	}

	return p;
}

static void *ramp_s16(void *buf, double ratio)
{
	int i;
	short s;
	short *p = buf;

	for (i = 0; i < ppar->channels; i++) {
		s = *p;
		s *= ratio;
		*p++ = s;
	}

	return p;
}

static void *ramp_f32(void *buf, double ratio)
{
	int i;
	float *p = buf;

	for (i = 0; i < ppar->channels; i++)
		*p++ *= ratio;

	return p;
}

static void add_ramp(void *buf, int64_t bufsize, int64_t samples)
{
	uint64_t i;
	int64_t ramp_samples, ramp_bufsize;
	void *p_top, *p_bottom;
	double r;

	calc_bufsize(ppar->ramp_usec, &ramp_samples, &ramp_bufsize);

	/* need enough samples */
	if (samples < ramp_samples * 3)
		return;

	p_top = buf;
	p_bottom = buf + bufsize - ramp_bufsize;

	for (i = 0; i < ramp_samples; i++) {
		r = (double)i / ramp_samples;
		r = (1.0 - cos(M_PI * r)) / 2.0; // raised-cosine
		p_top = (*format[format_index].ramp)(p_top, r);
		p_bottom = (*format[format_index].ramp)(p_bottom, 1 - r);
	}
}

static void setup_tone(void)
{
	current_tone1_freq = ppar->tone1_freq;
	current_tone2_freq = ppar->tone2_freq;
	current_volume = ppar->volume;
	current_tone_index = ppar->tone_index;
}

static void play_tone(bool on, int64_t usec)
{
	int64_t bufsize, samples;
	void *buf, *alt_buf;

	if (tone_cache_needs_invalidate()) {
		free_tone_cache();
		setup_tone();
	}

	if ((buf = find_tone_cache(on, usec, &bufsize, &samples)) == NULL) {
		alloc_tone(on, usec, &bufsize, &samples, &buf, &alt_buf);
		add_tone_cache(on, usec, buf, alt_buf);
		memcpy(alt_buf, buf, bufsize);
		buf = alt_buf;
	}

	if (ppar->ramp_usec)
		add_ramp(buf, bufsize, samples);

	fwrite(buf, bufsize, 1, fp);
	samples_counter += samples;
}

int output_init(struct params *par)
{
	int64_t usec, bufsize, samples;
	void *buf, *alt_buf;

	if (par == NULL) {
		free_tone_cache();
		fclose(fp);
		return 0;
	}

	ppar = par;
	ppar->outfunc = play_tone;
	samples_counter = 0;
	format_index = FORMAT_S16;
	init_tone_cache();
	setup_tone();

	fp = strcmp("-", ppar->outfile) ? fopen(ppar->outfile, "w") : stdout;
	if (fp == NULL) {
		fprintf(stderr, "output_init: file open error\n");
		return -1;
	}

	if (ppar->arg != NULL) {
		if (!strcmp("u8", ppar->arg))
			format_index = FORMAT_U8;
		else if (!strcmp("f32", ppar->arg))
			format_index = FORMAT_F32;
	}

	// initial cache setup
	usec = ppar->dot_usec * ppar->wordspace_ratio * 2;
	alloc_tone(false, usec, &bufsize, &samples, &buf, &alt_buf);
	add_tone_cache(false, usec, buf, alt_buf);
	usec = ppar->dot_usec * ppar->dah_ratio * 2;
	alloc_tone(true, usec, &bufsize, &samples, &buf, &alt_buf);
	add_tone_cache(true, usec, buf, alt_buf);

	return 0;
}

double output_sec(void)
{
	return (double)samples_counter / ppar->sample_freq;
}

int output_tone_index(char *arg)
{
	enum wave_type w;

	if (!strcmp("sine", arg)) w = WAVE_SINE;
	else if (!strcmp("square", arg)) w = WAVE_SQUARE;
	else if (!strcmp("saw", arg)) w = WAVE_SAW;
	else if (!strcmp("triangle", arg)) w = WAVE_TRIANGLE;
	else if (!strcmp("random", arg))
		w = random_value_int(WAVE_SINE, WAVE_TRIANGLE);
	else w = WAVE_SINE;

	return w;
}
