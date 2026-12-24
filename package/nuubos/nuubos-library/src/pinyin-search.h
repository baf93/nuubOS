/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Included by libraryd.c. The Unicode pronunciation tables are generic and
 * compiled into the service; game titles and their identifiers stay intact. */
struct pinyin_phrase {
	const char *text;
	const char *full;
	const char *initials;
};
#include "pinyin-data.generated.h"

static int pinyin_character_compare(const void *a, const void *b)
{
	uint32_t key = *(const uint32_t *)a;
	uint32_t codepoint = *(const uint32_t *)b >> 9;

	return (key > codepoint) - (key < codepoint);
}

static int pinyin_phrase_compare(const void *a, const void *b)
{
	return strcmp(a, ((const struct pinyin_phrase *)b)->text);
}

/* Invalid UTF-8 consumes one byte, so a damaged filename remains searchable
 * by its original bytes and never stalls traversal. */
static size_t pinyin_utf8(const unsigned char *s, uint32_t *codepoint)
{
	unsigned char first = s[0];
	size_t n;
	uint32_t value;

	*codepoint = first;
	if (first < 0x80)
		return 1;
	if (first >= 0xc2 && first <= 0xdf) {
		n = 2;
		value = first & 0x1f;
	} else if (first >= 0xe0 && first <= 0xef) {
		n = 3;
		value = first & 0xf;
	} else if (first >= 0xf0 && first <= 0xf4) {
		n = 4;
		value = first & 7;
	} else {
		return 1;
	}
	for (size_t i = 1; i < n; i++) {
		if ((s[i] & 0xc0) != 0x80)
			return 1;
		value = (value << 6) | (s[i] & 0x3f);
	}
	if ((n == 3 && value < 0x800) || (n == 4 && value < 0x10000) ||
	    (value >= 0xd800 && value <= 0xdfff) || value > 0x10ffff)
		return 1;
	*codepoint = value;
	return n;
}

static bool pinyin_han(uint32_t cp)
{
	return cp == 0x3007 || (cp >= 0x3400 && cp <= 0x9fff) ||
	       (cp >= 0xf900 && cp <= 0xfaff) ||
	       (cp >= 0x20000 && cp <= 0x323af);
}

static const struct pinyin_phrase *pinyin_longest_phrase(const unsigned char *s, size_t first,
							size_t *bytes)
{
	char key[PINYIN_MAX_PHRASE * 4 + 1];
	size_t ends[PINYIN_MAX_PHRASE] = { first };
	size_t count = 1;

	while (count < PINYIN_MAX_PHRASE && s[ends[count - 1]]) {
		uint32_t cp;
		size_t len = pinyin_utf8(s + ends[count - 1], &cp);

		if (!pinyin_han(cp))
			break;
		ends[count] = ends[count - 1] + len;
		count++;
	}
	memcpy(key, s, ends[count - 1]);
	while (count > 1) {
		const struct pinyin_phrase *phrase;
		size_t len = ends[--count];

		key[len] = '\0';
		phrase = bsearch(key, pinyin_phrases, sizeof(pinyin_phrases) / sizeof(*pinyin_phrases),
				 sizeof(*pinyin_phrases), pinyin_phrase_compare);
		if (phrase) {
			*bytes = len;
			return phrase;
		}
	}
	return NULL;
}

static void pinyin_append(char **tail, const char *text)
{
	size_t n = strlen(text);

	memcpy(*tail, text, n);
	*tail += n;
}

/* Input is the live display title. Keep ASCII letters/digits for titles like
 * 洛克人X4, skip punctuation, and normalize full-width Latin letters/digits. */
static bool pinyin_title(const char *title, char *full, char *initials)
{
	bool found = false;
	const unsigned char *s = (const unsigned char *)title;

	while (*s) {
		uint32_t cp;
		size_t bytes = pinyin_utf8(s, &cp);

		if (pinyin_han(cp)) {
			const struct pinyin_phrase *phrase = pinyin_longest_phrase(s, bytes, &bytes);

			if (phrase) {
				pinyin_append(&full, phrase->full);
				pinyin_append(&initials, phrase->initials);
				found = true;
			} else {
				const uint32_t *c = bsearch(&cp, pinyin_characters,
					sizeof(pinyin_characters) / sizeof(*pinyin_characters),
					sizeof(*pinyin_characters), pinyin_character_compare);

				if (c) {
					const char *syllable = pinyin_syllables[*c & 0x1ff];

					pinyin_append(&full, syllable);
					*initials++ = syllable[0];
					found = true;
				}
			}
		} else {
			if (cp >= 0xff10 && cp <= 0xff5a)
				cp -= 0xfee0;
			if (cp < 128 && isalnum((unsigned char)cp)) {
				*full++ = (char)cp;
				*initials++ = (char)cp;
			}
		}
		s += bytes;
	}
	*full = '\0';
	*initials = '\0';
	return found;
}
