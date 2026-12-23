// Writes `src/language/lookalike_tables.h` from the data of Monaco: the letters that look like one of ASCII, and the ones
// that are not seen. Usage: node oracle/lookalikes.mjs VSCODE > src/language/lookalike_tables.h
//
// The data is of https://github.com/hediet/vscode-unicode-data, which makes it from the confusables of Unicode and from
// the letters of each language. `THIRD_PARTY_NOTICES.md` has the license.
import path from 'node:path';

const { AmbiguousCharacters, InvisibleCharacters } =
	await import(path.resolve(process.argv[2], 'out/vs/base/common/strings.js'));
const data = AmbiguousCharacters.ambiguousCharacterData.value;
const pairs = list => Array.from({ length: list.length / 2 }, (_, i) => [list[2 * i], list[2 * i + 1]]);
const hex = number => '0x' + number.toString(16).toUpperCase().padStart(4, '0');

// Four spaces, and up to 100 letters.
function rows(items) {
	const lines = [''];
	for (const item of items) {
		if (lines.at(-1).length + item.length + 6 > 100) { lines.push(''); }
		lines[lines.length - 1] += (lines.at(-1) ? ' ' : '') + item + ',';
	}
	return lines.map(line => '    ' + line).join('\n');
}

const locales = ['_default', ...AmbiguousCharacters.getLocales()];
const some = new Map();
locales.forEach((locale, bit) => {
	for (const [point, ascii] of pairs(data[locale])) {
		const known = some.get(point) ?? { ascii, mask: 0 };
		if (known.ascii !== ascii) { throw new Error(`${point} is two letters`); }
		some.set(point, { ascii, mask: known.mask | 1 << bit });
	}
});
const common = pairs(data._common).sort((a, b) => a[0] - b[0]);
const ranges = [];
for (const point of [...InvisibleCharacters.codePoints].sort((a, b) => a - b)) {
	if (ranges.at(-1)?.[1] === point - 1) { ranges.at(-1)[1] = point; } else { ranges.push([point, point]); }
}

console.log(`// Made by \`oracle/lookalikes.mjs\`. Do not change it by hand.
#pragma once

#include <stdint.h>

// A letter, and in the last eight bits the one of ASCII that it looks like.
static const uint32_t lookalike_pairs[] = {
${rows(common.map(([point, ascii]) => hex(point * 256 + ascii)))}
};

typedef struct lookalike_some {
    uint32_t pair;
    uint16_t languages; // Where it is one: a bit for each language of \`lookalike_languages\`.
} lookalike_some;

static const lookalike_some lookalike_somes[] = {
${rows([...some].sort((a, b) => a[0] - b[0]).map(([point, { ascii, mask }]) => `{${hex(point * 256 + ascii)}, ${hex(mask)}}`))}
};

// The first one is for who says no language that is here. They are not pointers, which would not be
// constant in a library that is loaded.
static const char lookalike_languages[][9] = {
${rows(locales.map(locale => locale === '_default' ? '""' : `"${locale}"`))}
};

typedef struct invisible_range {
    uint32_t first;
    uint32_t last;
} invisible_range;

static const invisible_range invisible_ranges[] = {
${rows(ranges.map(([first, last]) => `{${hex(first)}, ${hex(last)}}`))}
};`);
