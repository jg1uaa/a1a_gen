// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2025-2026 SASANO Takayoshi <uaa@uaa.org.uk>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <locale.h>
#include <unistd.h>
#include "player.h"
#include "output.h"
#include "rng.h"

extern char *optarg;
extern int optind;

struct params par = {
	.infile = NULL,
	.outfile = NULL,
	.outfunc = NULL,

	.sample_freq = 48000,
	.channels = 2,
	.tone1_freq = 600,
	.tone2_freq = 0,
	.volume = 0.8,
	.arg = NULL,
	.tone_index = 0,

	.dot_usec = 60000,
	.ramp_usec = 2500,
	.sent_chars = 0,

	.dah_ratio = 3,
	.wordspace_ratio = 6,
	.charspace_ratio = 3,
	.charspace_usec = 0,

	.ignore_crlf = false,
	.ignore_char = L"",
};

static bool set_sample_freq(int hz)
{
	if (hz < 8000 ||
	    hz <= (par.tone1_freq * 2) ||
	    hz <= (par.tone2_freq * 2)) return true;
	par.sample_freq = hz;
	return false;
}

bool set_tone1_freq(double hz)
{
	if (hz < 1.0 || par.sample_freq <= (hz * 2)) return true;
	par.tone1_freq = hz;
	return false;
}

bool set_tone2_freq(double hz)
{
	if (hz < 0.0 || par.sample_freq <= (hz * 2)) return true;
	par.tone2_freq = hz;
	return false;
}

bool set_volume(double v)
{
	if (v < 0.0) return true;
	par.volume = v;
	return false;
}

bool set_tone_index_by_name(char *arg)
{
	par.tone_index =
		(output_tone_index != NULL) ? output_tone_index(arg) : 0;
	return false;
}

bool set_dot_msec(double ms)
{
	if (ms < 1.0) return true;
	par.dot_usec = ms * 1000;
	return false;
}

bool set_dot_wpm(double wpm)
{
	if (wpm < 1.0 || wpm > 1200.0) return true;
	par.dot_usec = 1200000 / wpm;
	return false;
}

bool set_ramp_msec(double ms)
{
	if (ms < 0.0) return true;
	par.ramp_usec = ms * 1000;
	return false;
}

bool set_dah_ratio(double r)
{
	if (r < 1.0) return true;
	par.dah_ratio = r;
	return false;
}

bool set_wordspace_ratio(double r)
{
	if (r < 1.0) return true;
	par.wordspace_ratio = r;
	return false;
}

bool set_charspace_ratio(double r)
{
	if (r < 1.0) return true;
	par.charspace_ratio = r;
	par.charspace_usec = 0;
	return false;
}

bool set_charspace_msec(double ms)
{
	if (ms < 1.0) return true;
	par.charspace_ratio = 0;
	par.charspace_usec = ms * 1000;
	return false;
}

bool set_ignore_crlf(int ignore)
{
	par.ignore_crlf = !!ignore;
	return false;
}

bool set_ignore_char(wchar_t *arg)
{
	wcsncpy(par.ignore_char, arg, IGNORE_CHARS);
	par.ignore_char[IGNORE_CHARS] = L'\0';
	return false;
}

static void parse_value(char *str, double *v1, double *v2)
{
	char *p, *q;

	p = str;
	*v1 = *v2 = strtod(str, &p);
	if (str == p || *p != ',')
		return;

	p++;
	*v2 = strtod(p, &q);
	if (p == q)
		*v2 = *v1;
}

static double get_value(char *str)
{
	double v1, v2;

	parse_value(str, &v1, &v2);
	return random_value_double(v1, v2);
}

int main(int argc, char *argv[])
{
	int ch;
	size_t n;
	double d;
	int quiet = -1;
	bool bad = false;
	wchar_t tmp[IGNORE_CHARS + 1];

	initialize_random_generator();
	setlocale(LC_CTYPE, "C.UTF-8"); /* UTF-8 locale required */

	while ((ch = getopt(argc, argv,
			    "i:o:r:c:t:T:v:f:w:d:p:H:W:C:q:nI:U:R:")) != -1) {
		switch (ch) {
		case 'i': par.infile = optarg; break;
		case 'o': par.outfile = optarg; break;
		case 'r': bad |= set_sample_freq(atoi(optarg)); break;
		case 'c': par.channels = atoi(optarg); break;
		case 't': bad |= set_tone1_freq(get_value(optarg)); break;
		case 'T': bad |= set_tone2_freq(get_value(optarg)); break;
		case 'v': bad |= set_volume(get_value(optarg)); break;
		case 'f': par.arg = optarg; break;
		case 'w': bad |= set_tone_index_by_name(optarg); break;
		case 'd': bad |= set_dot_msec(get_value(optarg)); break;
		case 'p': bad |= set_dot_wpm(get_value(optarg)); break;
		case 'H': bad |= set_dah_ratio(get_value(optarg)); break;
		case 'W': bad |= set_wordspace_ratio(get_value(optarg)); break;
		case 'C': bad |= set_charspace_ratio(get_value(optarg)); break;
		case 'q': quiet = atoi(optarg); break;
		case 'n': bad |= set_ignore_crlf(1); break;
		case 'I':
			n = mbstowcs(tmp, optarg, IGNORE_CHARS);
			tmp[(n == (size_t)-1) ? 0 : n] = L'\0';
			bad |= set_ignore_char(tmp);
			break;
		case 'U': bad |= set_charspace_msec(get_value(optarg)); break;
		case 'R': bad |= set_ramp_msec(get_value(optarg)); break;
		}
	}

	if (bad || par.infile == NULL || par.outfile == NULL ||
	    par.channels < 1 || par.channels > 2) {
		fprintf(stderr,
			"usage: %s -i [infile] -o [outfile] "
			"-d [dot_msec] -p [paris_wpm]\n",
			argv[0]);
		goto fin0;
	}		

	if (player_init(&par)) goto fin0;
	if (output_init(&par)) goto fin1;

	switch (quiet) {
	default:
		fprintf(stderr, "tone %.2f hz", par.tone1_freq);
		if (par.tone2_freq > 0)
			fprintf(stderr," + %.2f hz", par.tone2_freq);
		fprintf(stderr, " volume %.2f\n", par.volume);

		fprintf(stderr, "dot %.2f ms (%.2f wpm) ",
			par.dot_usec / 1000.0, 1200000.0 / par.dot_usec);
		fprintf(stderr, "dah %.2f wordspace %.2f ",
			par.dah_ratio, par.wordspace_ratio);
		if (par.charspace_usec) {
			fprintf(stderr, "charspace %.2f (%.2f ms)\n",
				(double)par.charspace_usec / par.dot_usec,
				(double)par.charspace_usec / 1000);
		} else {
			fprintf(stderr, "charspace %.2f (%.2f ms)\n",
				par.charspace_ratio,
				par.dot_usec * par.charspace_ratio / 1000);
		}
		/*FALLTHROUGH*/
	case 1:
	case 0:
		break;
	}

	player_start();

	switch (quiet) {
	default:
	case 1:
		if ((d = output_sec())) {
			fprintf(stderr, "%d characters %.2f sec %.2f cpm\n",
				par.sent_chars, d, 60 * par.sent_chars / d);
		} else {
			fprintf(stderr, "%d characters\n", par.sent_chars);
		}
		/*FALLTHROUGH*/
	case 0:
		break;
	}		

//fin2:
	output_init(NULL);
fin1:
	player_init(NULL);
fin0:
	return 0;
}
