// Writes the grammars of Monaco as data, one file of C for each one, in `grammars/`.
//
// Usage: node oracle/grammars-write.mjs DEFINITIONS OUTPUT
import fs from 'node:fs';
import path from 'node:path';
import { NONE, convert } from './convert.mjs';
import { grammarsLoad } from './grammars.mjs';

const [definitions, output] = process.argv.slice(2);
// A text of C, in lines of less than 100 letters. After a byte in hexadecimal, the next one starts another piece.
function textOf(bytes) {
	const lines = [];
	let line = '';
	for (const byte of bytes) {
		const letter = String.fromCharCode(byte);
		let part = letter === '"' || letter === '\\' ? `\\${letter}` : letter === '\n' ? '\\n' : letter === '\t' ? '\\t' : letter;
		const isHex = byte < 0x20 && part.length === 1 || byte > 0x7e;
		if (isHex) { part = `\\${byte.toString(8).padStart(3, '0')}`; }
		if (letter === '?' && line.endsWith('?')) { part = '\\?'; } // Three letters could be one, long ago.
		if (line.length + part.length > 92) { lines.push(line); line = ''; }
		line += part;
	}
	return [...lines, line].map(x => `    "${x}"`).join('\n');
}
function numbersOf(numbers) {
	const lines = [];
	let line = '   ';
	for (const number of numbers) {
		const part = number === NONE ? ' UINT32_MAX,' : ` ${number},`;
		if (line.length + part.length > 98) { lines.push(line); line = '   '; }
		line += part;
	}
	return [...lines, line].join('\n');
}

// The types that an attribute of a page may name, as `<script type="text/typescript">`.
const PAGE = ['javascript', 'css', 'json', 'typescript', 'scss', 'less'];
// `of_file.c` looks for these by hand, because nobody has compiled a pattern yet.
const FIRST_LINES = {
	javascript: '^#!.*\\bnode', python: '^#!/.*\\bpython[0-9.-]*\\b',
	shell: '^#!.*\\b(?:ba|da|k|z)?sh\\b',
	xml: '(\\<\\?xml.*)|(\\<svg)|(\\<\\!doctype\\s+svg)', makefile: '^#!\\s*/.*\\bmake\\b',
};
// The names after each `nextEmbedded` of a grammar.
function insideOf(value, names = new Set()) {
	if (value === null || typeof value !== 'object' || value instanceof RegExp) { return names; }
	for (const [key, each] of Object.entries(value)) {
		if (key === 'nextEmbedded') { names.add(each); } else { insideOf(each, names); }
	}
	return names;
}
// What goes inside of each language, and what goes inside of that. `isOpen` if it may be any of them.
function insides(grammars) {
	const find = name => grammars.findLastIndex(({ name: id, about }) =>
		[id, ...about.aliases ?? []].some(x => x.toLowerCase() === name.toLowerCase()) || (about.mimetypes ?? [`text/x-${id}`]).includes(name));
	const direct = grammars.map(({ name, language }) => {
		const names = [...insideOf(language)].filter(x => x !== '@pop');
		const isOpen = names.some(x => /^\$\d/.test(x));
		const isPage = !isOpen && names.some(x => /^\$S/.test(x));
		const known = [...names.filter(x => !x.startsWith('$')), ...isPage ? PAGE : []].map(find);
		if (known.includes(-1)) { throw new Error(`${name} has inside a language that nobody knows: ${names}`); }
		return { isOpen, known };
	});
	return direct.map(({ isOpen }, own) => {
		const all = [own];
		for (const each of all) { all.push(...direct[each].known.filter(x => !all.includes(x)).filter((x, at, list) => list.indexOf(x) === at)); }
		return { isOpen, all: all.slice(1) };
	});
}

fs.mkdirSync(output, { recursive: true });
const origin = ({ isOwn, isMended }) => isOwn ? 'oracle/own' : `monaco-editor 0.57.0${isMended ? ', with the changes of oracle/own/mends.mjs' : ''}`;
const made = [];
const loaded = await grammarsLoad(definitions);
for (const grammar of loaded) {
	const id = grammar.name.replace(/[^a-z0-9]+/gi, '_').toLowerCase();
	const { numbers, text } = convert(grammar);
	made.push(id);
	fs.writeFileSync(path.join(output, `${id}.c`), `// The grammar of ${grammar.name}, of ${origin(grammar)}.
// Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
${numbersOf(numbers)}
};

static const uint8_t text[] =
${textOf(text)};

const blk_grammar *blk_grammar_${id}(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
`);
}
fs.writeFileSync(path.join(output, 'all.c'), `// Every grammar together. Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <blinky.h>

#include <stdint.h>

typedef const blk_grammar *(*grammar_give)(void);

static const grammar_give gives[] = {
${made.map(id => `    blk_grammar_${id},`).join('\n')}
};

uint32_t blk_grammars_all(const blk_grammar **grammars, uint32_t grammars_max) {
    const uint32_t count = sizeof(gives) / sizeof(gives[0]);
    for (uint32_t index = 0; index < count && index < grammars_max; index += 1) {
        grammars[index] = gives[index]();
    }
    return count;
}
`);
const lines = Object.fromEntries(loaded.filter(x => x.about.firstLine).map(x => [x.name, x.about.firstLine]));
if (JSON.stringify(lines) !== JSON.stringify(FIRST_LINES)) { throw new Error(`other first lines: ${JSON.stringify(lines)}`); }
const files = loaded.flatMap(({ about }, grammar) => [
	...(about.extensions ?? []).map(x => [x, 0, grammar]), ...(about.filenames ?? []).map(x => [x, 1, grammar])]);
const inside = insides(loaded);
fs.writeFileSync(path.join(output, 'files.c'), `// Which files are of each language, and what goes inside of it. Written by oracle/grammars-write.mjs.
#include "files.h"

#include <stdint.h>

// Without capitals. The numbers are places in the list of \`blk_grammars_all\`.
const grammar_file bk_grammar_files[] = {
${files.map(([text, isName, grammar]) => `    {"${text.toLowerCase()}", ${Buffer.byteLength(text)}, ${isName}, ${grammar}}, // ${loaded[grammar].name}`).join('\n')}
};
const uint32_t bk_grammar_files_count = sizeof(bk_grammar_files) / sizeof(bk_grammar_files[0]);

const grammar_inside bk_grammar_insides[] = {
${inside.flatMap(({ all }, outer) => all.map(x => `    {${outer}, ${x}}, // ${loaded[outer].name}: ${loaded[x].name}`)).join('\n')}
};
const uint32_t bk_grammar_insides_count = sizeof(bk_grammar_insides) / sizeof(bk_grammar_insides[0]);

// These may have any other one.
const uint32_t bk_grammars_open[] = {
${inside.flatMap(({ isOpen }, outer) => isOpen ? [`    ${outer}, // ${loaded[outer].name}`] : []).join('\n')}
};
const uint32_t bk_grammars_open_count = sizeof(bk_grammars_open) / sizeof(bk_grammars_open[0]);

const grammar_first_lines bk_grammar_lines = {
${Object.keys(FIRST_LINES).map(x => `    .${x} = ${loaded.findIndex(y => y.name === x)},`).join('\n')}
};
`);
fs.writeFileSync(path.join(output, 'blinky_grammars.h'), `// The grammars of monaco-editor 0.57.0, and the ones of oracle/own. Written by
// oracle/grammars-write.mjs.
//
// Each one is data that never changes. An app links only the ones that it names.
#ifndef BLINKY_GRAMMARS_H
#define BLINKY_GRAMMARS_H

#include <blinky.h>

#ifdef __cplusplus
extern "C" {
#endif

${made.map(id => `const blk_grammar *blk_grammar_${id}(void);`).join('\n')}

// All of them, in the order of above. It says how many there are, also if they do not fit. An app
// that calls it links the data of every language, about 1 MiB.
uint32_t blk_grammars_all(const blk_grammar **grammars, uint32_t grammars_max);

// The ones that a file needs, so an app loads a few and not all: it takes less than a millisecond
// and some KiB for most languages, and not 50 ms and 7 MiB. The first one is the language of the
// file, as \`blk_lexer_language_of_file\` says it, and so its number is 0 after
// \`blk_languages_create\` with this list. After it are the ones that go inside of it. In Markdown and
// MDX that is all of them, with the ones that they name first.
//
// It says how many there are, also if they do not fit, and 0 if nobody knows the file. In a page, a
// script of an unusual type, as \`text/x-python\`, has no colours. It links the data of every language.
uint32_t blk_grammars_of_file(const uint8_t *path, uint64_t path_bytes, const uint8_t *first_line,
    uint64_t first_line_bytes, const blk_grammar **grammars, uint32_t grammars_max);

#ifdef __cplusplus
}
#endif
#endif
`);
console.log(`${made.length} grammars`);
