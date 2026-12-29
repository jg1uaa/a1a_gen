// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2025-2026 SASANO Takayoshi <uaa@uaa.org.uk>

#ifndef _MAIN_H_
#define _MAIN_H_

#include <stdbool.h>
#include <stdint.h>
#include <wchar.h>

#define IGNORE_CHARS 64

struct params {
	char *infile;
	char *outfile;
	void (*outfunc)(bool, int64_t);

	int sample_freq;
	int channels;
	double tone1_freq;
	double tone2_freq;
	double volume;
	void *arg;
	int tone_index;

	int64_t dot_usec;
	int64_t ramp_usec;
	int sent_chars;

	double dah_ratio;
	double wordspace_ratio;
	double charspace_ratio;
	int64_t charspace_usec;

	bool ignore_crlf;
	wchar_t ignore_char[IGNORE_CHARS + 1];
};

bool set_tone1_freq(double hz);
bool set_tone2_freq(double hz);
bool set_volume(double v);
bool set_tone_index_by_name(char *arg);
bool set_dot_msec(double ms);
bool set_dot_wpm(double wpm);
bool set_ramp_msec(double ms);
bool set_dah_ratio(double r);
bool set_wordspace_ratio(double r);
bool set_charspace_ratio(double r);
bool set_charspace_msec(double ms);
bool set_ignore_crlf(int ignore);
bool set_ignore_char(wchar_t *arg);

#endif
