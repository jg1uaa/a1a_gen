// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2025-2026 SASANO Takayoshi <uaa@uaa.org.uk>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "player.h"
#include "table.h"

static struct params *ppar;

static FILE *fp;

static bool space_sent = true;
static bool disable_char_space = false;
static bool char_space_is_disabled = false;
static bool use_alt_code = false;

struct command {
	wchar_t *string;
	int (*function)(wchar_t *);
	bool allow_empty;
};

static int cmd_pause(wchar_t *);
static int cmd_chars(wchar_t *);
static int cmd_tone1_freq(wchar_t *);
static int cmd_tone2_freq(wchar_t *);
static int cmd_volume(wchar_t *);
static int cmd_tone_index_by_name(wchar_t *);
static int cmd_dot_msec(wchar_t *);
static int cmd_dot_wpm(wchar_t *);
static int cmd_ramp_msec(wchar_t *);
static int cmd_dah_ratio(wchar_t *);
static int cmd_wordspace_ratio(wchar_t *);
static int cmd_charspace_ratio(wchar_t *);
static int cmd_charspace_msec(wchar_t *);
static int cmd_ignore_crlf(wchar_t *);
static int cmd_ignore_char(wchar_t *);

static struct command keywords[] = {
	{L"pause", cmd_pause, false},
	{L"chars+", cmd_chars, false},
	{L"tone", cmd_tone1_freq, false},
	{L"tone2", cmd_tone2_freq, false},
	{L"volume", cmd_volume, false},
	{L"wave", cmd_tone_index_by_name, false},
	{L"dot_time", cmd_dot_msec, false},
	{L"wpm", cmd_dot_wpm, false},
	{L"ramp", cmd_ramp_msec, false},
	{L"dah", cmd_dah_ratio, false},
	{L"wordspace", cmd_wordspace_ratio, false},
	{L"charspace", cmd_charspace_ratio, false},
	{L"charspace_time", cmd_charspace_msec, false},
	{L"ignore_crlf", cmd_ignore_crlf, false},
	{L"ignore_char", cmd_ignore_char, false},
};

static int cmd_pause(wchar_t *arg)
{
	double d;

	if (disable_char_space)
		return 0;

	d = wcstod(arg, NULL);
	if (d < 0) d = 0;
	if (d > 15000) d = 15000;

	space_sent = true;
	(*ppar->outfunc)(false, d * 1000);

	return 0;
}

static int cmd_chars(wchar_t *arg)
{
	ppar->sent_chars += wcstol(arg, NULL, 10);
	return 0;
}

static int cmd_tone1_freq(wchar_t *arg)
{
	return set_tone1_freq(wcstod(arg, NULL));
}

static int cmd_tone2_freq(wchar_t *arg)
{
	return set_tone2_freq(wcstod(arg, NULL));
}

static int cmd_volume(wchar_t *arg)
{
	return set_volume(wcstod(arg, NULL));
}

static int cmd_tone_index_by_name(wchar_t *arg)
{
	size_t n;
	char *tmp;

	if ((n = wcstombs(NULL, arg, 0)) == (size_t)-1)
		return 1;

	tmp = alloca(n + 1);
	wcstombs(tmp, arg, n + 1);
	return set_tone_index_by_name(tmp);
}

static int cmd_dot_msec(wchar_t *arg)
{
	return set_dot_msec(wcstod(arg, NULL));
}

static int cmd_dot_wpm(wchar_t *arg)
{
	return set_dot_wpm(wcstod(arg, NULL));
}

static int cmd_ramp_msec(wchar_t *arg)
{
	return set_ramp_msec(wcstod(arg, NULL));
}

static int cmd_dah_ratio(wchar_t *arg)
{
	return set_dah_ratio(wcstod(arg, NULL));
}

static int cmd_wordspace_ratio(wchar_t *arg)
{
	return set_wordspace_ratio(wcstod(arg, NULL));
}

static int cmd_charspace_ratio(wchar_t *arg)
{
	return set_charspace_ratio(wcstod(arg, NULL));
}

static int cmd_charspace_msec(wchar_t *arg)
{
	return set_charspace_msec(wcstod(arg, NULL));
}

static int cmd_ignore_crlf(wchar_t *arg)
{
	return set_ignore_crlf(wcstol(arg, NULL, 10));
}

static int cmd_ignore_char(wchar_t *arg)
{
	return set_ignore_char(arg);
}

static int parse_command(wchar_t *ptr, int len)
{
	int i, n;
	wchar_t *cmd, *arg;

	cmd = alloca(sizeof(wchar_t) * (len + 1));
	for (i = n = 0; i < len; i++) {
		if (ptr[i] != L' ')
			cmd[n++] = ptr[i];
	}
	cmd[n] = L'\0';

	/* "#..." as comment */
	if (*cmd == L'#')
		return 0;

	if ((arg = wcschr(cmd, L'=')) != NULL)
		*arg++ = L'\0';

	for (i = 0; i < sizeof(keywords) / sizeof(struct command); i++) {
		if (!wcscmp(cmd, keywords[i].string))
			return (keywords[i].allow_empty ||
				(arg != NULL && *arg)) ?
				(*keywords[i].function)(arg) : -1;
	}

	return -1;
}

static int64_t calc_charspace_usec(void)
{
	return ppar->charspace_ratio ?
		(ppar->dot_usec * ppar->charspace_ratio) :
		ppar->charspace_usec;
}

static void play_char(const char *code)
{
	int i, code_len = strlen(code);

	for (i = 0; i < code_len; i++) {
		switch (code[i]) {
		case '.':
			(*ppar->outfunc)(true, ppar->dot_usec);
			break;
		case '-':
			(*ppar->outfunc)(true, ppar->dot_usec *
					 ppar->dah_ratio);
			break;
		case ' ':
			if (!char_space_is_disabled)
				(*ppar->outfunc)(false, calc_charspace_usec());
			continue;
		}

		if (i < code_len - 1 && code[i + 1] != ' ')
			(*ppar->outfunc)(false, ppar->dot_usec);
	}
}

static const struct morse_table *fetch_code(wchar_t c)
{
	int i;

	for (i = 0; i < codetable_entry; i++) {
		if (wcschr(codetable[i].characters, c) != NULL)
			return &codetable[i];
	}

	return NULL;
}

static void play_line(wchar_t *buf)
{
	wchar_t *p, *q;
	const struct morse_table *t;

	/* skip preceding space */
	for (p = buf; *p && fetch_code(*p) == NULL; p++);

	for (; *p; p++) {
		/* ignore after '#' */
		if (*p == L'#')
			break;

		if (ppar->ignore_crlf && (*p == L'\n' || *p == L'\r'))
			continue;

		if (*p == L'<') {
			disable_char_space = true;
			char_space_is_disabled = space_sent;
			continue;
		} else if (*p == L'>') {
			disable_char_space = false;
			char_space_is_disabled = false;
			continue;
		} else if (*p == L'{') {
			use_alt_code = true;
			continue;
		} else if (*p == L'}') {
			use_alt_code = false;
			continue;
		} else if (*p == L'[') {
			for (q = ++p; *p && *p != L']'; p++);
			if (!*p) break;
			/* p - q: command length (without trailing L'\0') */
			parse_command(q, p - q);
			continue;
		}

		if (!disable_char_space &&
		    wcschr(ppar->ignore_char, *p) != NULL)
			continue;

		if ((t = fetch_code(*p)) == NULL) {
			if (space_sent || disable_char_space) continue;
			space_sent = true;
			(*ppar->outfunc)(false, ppar->dot_usec *
					 ppar->wordspace_ratio);
		} else {
			if (!space_sent) {
				(*ppar->outfunc)(false,
						 char_space_is_disabled ?
						 ppar->dot_usec :
						 calc_charspace_usec());
				char_space_is_disabled =
					disable_char_space;
			}
			space_sent = false;
			play_char((use_alt_code && t->alt_code != NULL) ?
				  t->alt_code : t->code);
			ppar->sent_chars += t->count;
		}
	}
}

void player_start(void)
{
	wchar_t buf[1024];

	while (fgetws(buf, sizeof(buf) / sizeof(wchar_t), fp) != NULL)
		play_line(buf);
}

int player_init(struct params *par)
{
	if (par == NULL) {
		fclose(fp);
		return 0;
	}

	ppar = par;
	ppar->sent_chars = 0;

	fp = strcmp("-", ppar->infile) ? fopen(ppar->infile, "r") : stdin;
	if (fp == NULL) {
		fprintf(stderr, "player_init: file open error\n");
		return -1;
	}

	return 0;
}
