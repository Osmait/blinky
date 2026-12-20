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

fs.mkdirSync(output, { recursive: true });
const made = [];
for (const grammar of await grammarsLoad(definitions)) {
	const id = grammar.name.replace(/[^a-z0-9]+/gi, '_').toLowerCase();
	const { numbers, text } = convert(grammar);
	made.push(id);
	fs.writeFileSync(path.join(output, `${id}.c`), `// The grammar of ${grammar.name}, of ${grammar.isOwn ? 'oracle/own' : 'monaco-editor 0.57.0'}.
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

#ifdef __cplusplus
}
#endif
#endif
`);
console.log(`${made.length} grammars`);
