// Writes the grammars of Monaco as data, one file of C for each one, in `grammars/`.
//
// Usage: node oracle/grammars-write.mjs DEFINITIONS OUTPUT
//
// It does the same as `monarchCompile.ts`, but a case becomes an operation and a value, and not a function. Then it adds
// the rules of the language: brackets, comments, what Enter does, and so on. The tables are the ones of
// `src/rules/grammar.h`, which says what each number is.
import fs from 'node:fs';
import path from 'node:path';
import { grammarsLoad } from './grammars.mjs';

const [definitions, output] = process.argv.slice(2);
const NONE = 0xffffffff;
const sanitize = text => text.replace(/[&<>'"_]/g, '-');

// What a language has when it says nothing, as `wordHelper.ts`, `characterPair.ts` and `onEnter.ts` say it.
const usualWord = /(-?\d*\.\d\w*)|([^\`\~\!\@\#\$\%\^\&\*\(\)\-\=\+\[\{\]\}\\\|\;\:\'\"\,\.\<\>\/\?\s]+)/;
const usualEnter = [['(', ')'], ['{', '}'], ['[', ']']];
const PAIR = { brackets: 0, enter: 1, colored: 2, closing: 3, surrounding: 4 };

// The rules of a language, as tables. `string` gives the number of a text.
function rulesConvert(conf, about, string) {
	const patterns = [], pairs = [], enters = [], files = [];
	// The number of a pattern, and 0 is none.
	const pattern = source => {
		if (!source) { return 0; }
		const { source: text, flags } = typeof source === 'string' ? { source, flags: '' } : source;
		const row = [string(text), (flags.includes('i') ? 1 : 0) | (flags.includes('u') ? 2 : 0) | (flags.includes('m') ? 4 : 0)
			| (flags.includes('s') ? 8 : 0)];
		const same = patterns.findIndex(x => x[0] === row[0] && x[1] === row[1]);
		return same >= 0 ? same + 1 : patterns.push(row);
	};
	const pair = (kind, values) => {
		for (const value of values ?? []) {
			const { open, close, notIn = [], beforeText } = Array.isArray(value) ? { open: value[0], close: value[1] } : value;
			const flags = ['string', 'comment', 'regex'].reduce((sum, each, index) => sum | (notIn.includes(each) ? 1 << index : 0), 0);
			pairs.push([PAIR[kind], string(open), string(close), flags, pattern(beforeText)]);
		}
	};
	const closing = conf.autoClosingPairs ?? conf.brackets;
	pair('brackets', conf.brackets);
	pair('enter', conf.brackets ?? (conf.indentationRules || conf.onEnterRules ? usualEnter : []));
	pair('colored', conf.colorizedBracketPairs ?? conf.brackets);
	pair('closing', closing);
	pair('surrounding', conf.surroundingPairs ?? closing);
	for (const { beforeText, afterText, previousLineText, action } of conf.onEnterRules ?? []) {
		enters.push([pattern(beforeText), pattern(afterText), pattern(previousLineText), action.indentAction, string(action.appendText ?? ''),
			action.removeText ?? 0]);
	}
	for (const each of about.extensions ?? []) { files.push([0, string(each.toLowerCase())]); }
	for (const each of about.filenames ?? []) { files.push([1, string(each.toLowerCase())]); }
	const { lineComment, blockComment } = conf.comments ?? {};
	const line = typeof lineComment === 'string' ? { comment: lineComment } : lineComment ?? { comment: '' };
	const indentation = conf.indentationRules ?? {}, markers = conf.folding?.markers ?? {};
	const hasBefore = typeof conf.autoCloseBefore === 'string';
	const head = [(line.noIndent ? 1 : 0) | (conf.folding?.offSide ? 2 : 0) | (hasBefore ? 4 : 0), string(line.comment),
		string(blockComment?.[0] ?? ''), string(blockComment?.[1] ?? ''), string(conf.autoCloseBefore ?? ''),
		...[conf.wordPattern ?? usualWord, indentation.increaseIndentPattern, indentation.decreaseIndentPattern,
			indentation.indentNextLinePattern, indentation.unIndentedLinePattern, markers.start, markers.end, about.firstLine?.replace(/^\^?/, '^')].map(pattern)];
	return { head, tables: [patterns, pairs, enters, files] };
}

function convert({ name, language: json, about, conf = {} }) {
	const strings = new Map();
	const string = text => { if (!strings.has(text)) { strings.set(text, strings.size); } return strings.get(text); };
	string('');
	const states = [], rules = [], actions = [], guards = [], words = [], brackets = [], lists = [];
	const list = values => { const from = lists.length; lists.push(...values); return [from, values.length]; };
	const ignoresCase = json.ignoreCase === true;
	const postfix = typeof json.tokenPostfix === 'string' ? json.tokenPostfix : `.${name}`;
	const defaultToken = typeof json.defaultToken === 'string' ? json.defaultToken : 'source';
	const fix = text => ignoresCase && text ? text.toLowerCase() : text;

	// `@name` in a pattern is the pattern of that attribute.
	const expand = source => {
		source = source.replace(/@@/g, '\x01');
		for (let turn = 0, more = true; more && turn < 5; turn++) {
			more = false;
			source = source.replace(/@(\w+)/g, (_, attribute) => {
				more = true;
				const value = json[attribute];
				const inside = typeof value === 'string' ? value : value instanceof RegExp ? value.source : undefined;
				if (inside === undefined) { throw new Error(`${name}: @${attribute} in ${source}`); }
				return inside === '' ? '' : `(?:${inside})`;
			});
		}
		return source.replace(/\x01/g, '@');
	};
	// What a token is: 0 as it is, 1 @rematch, 2 @brackets and something more, 3 with `$` inside.
	const token = (text, mayReplace) => {
		if (mayReplace && text.includes('$')) { return [3, string(text)]; }
		if (text === '@rematch') { return [1, 0]; }
		if (text.startsWith('@brackets')) { return [2, string(text.slice(9))]; }
		return [0, string(text === '' ? '' : sanitize(text + postfix))];
	};
	// Where it goes: 0 nowhere, 1 @push, 2 @pop, 3 @popall, 4 a name, 5 a name with `$` inside.
	const next = text => {
		if (!text) { return [0, 0]; }
		const special = ['@push', '@pop', '@popall'].indexOf(text);
		if (special >= 0) { return [special + 1, 0]; }
		if (text[0] === '@') { text = text.slice(1); }
		return text.includes('$') ? [5, string(text)] : [4, string(text)];
	};
	const simple = (kind, text) => [kind, ...token(text, false), 0, 0, 0, 0, 0, 0];
	const action = value => {
		const at = actions.length;
		actions.push(null);
		if (!value) { value = { token: '' }; }
		if (typeof value === 'string') {
			actions[at] = simple(0, value);
		} else if (value.token || value.token === '') {
			const embedded = value.nextEmbedded === '@pop' ? [2, 0]
				: value.nextEmbedded ? [value.nextEmbedded.includes('$') ? 5 : 4, string(value.nextEmbedded)] : [0, 0];
			const to = value.switchTo?.[0] === '@' ? value.switchTo.slice(1) : value.switchTo;
			// A change of state is 6, or 7 with `$` inside.
			const where = to ? [to.includes('$') ? 7 : 6, string(to)] : next(value.next);
			actions[at] = [1, ...token(value.token, true), ...where, ...embedded, value.goBack || 0, 0];
		} else if (Array.isArray(value)) {
			actions[at] = [2, ...list(value.map(action)), 0, 0, 0, 0, 0, 0];
		} else if (value.cases) {
			const made = Object.entries(value.cases).map(([key, then]) => guard(key, action(then)));
			const from = guards.length;
			guards.push(...made);
			const last = actions.push(simple(0, defaultToken)) - 1;
			actions[at] = [3, from, made.length, last, 0, 0, 0, 0, 0];
		} else { throw new Error(`${name}: an action ${JSON.stringify(value)}`); }
		return at;
	};
	const wordsOf = values => { words.push(list(values.map(word => string(fix(word))))); return words.length - 1; };
	// What is looked at, the operation, its value, and the action. Operations: 0 always, 1 at the end of the line, 2 ==,
	// 3 !=, 4 one of some words, 5 none of them, 6 a pattern, 7 not that pattern. 8 more if the value has `$` inside.
	const guard = (key, then) => {
		if (key === '@default' || key === '@' || key === '') { return [0, 0, 0, then]; }
		if (key === '@eos') { return [0, 1, 0, then]; }
		let looked = NONE, pattern = key;
		const subject = key.match(/^\$(([sS]?)(\d\d?)|#)(.*)$/);
		if (subject) {
			if (subject[3]) { looked = parseInt(subject[3]) + (subject[2] ? 100 : 0); }
			pattern = subject[4];
		}
		let op = '~', value = pattern;
		const parts = pattern.match(/^(@|!@|~|!~|==|!=)(.*)$/);
		if (!pattern) { op = '!='; value = ''; } else if (/^\w*$/.test(value)) { op = '=='; } else if (parts) { [, op, value] = parts; }
		const not = op[0] === '!' ? 1 : 0;
		if ((op === '~' || op === '!~') && /^(\w|\|)*$/.test(value)) { return [looked, 4 + not, wordsOf(value.split('|')), then]; }
		if (op === '@' || op === '!@') { return [looked, 4 + not, wordsOf(json[value]), then]; }
		const late = value.includes('$') ? 8 : 0;
		if (op === '~' || op === '!~') { return [looked, 6 + not + late, string(late ? value : expand(`^${value}$`)), then]; }
		return [looked, 2 + not + late, string(fix(value)), then];
	};
	const endsEmbedded = value => {
		if (!value || typeof value !== 'object' || Array.isArray(value)) { return false; }
		if (!value.cases) { return value.nextEmbedded === '@pop'; }
		return Object.values(value.cases).some(x => x && typeof x === 'object'
			&& ((x.cases && endsEmbedded(x)) || ['@pop', '@popall'].includes(x.nextEmbedded)));
	};
	const rulesOf = (found, from) => {
		for (const rule of from) {
			if (rule.include) { rulesOf(found, json.tokenizer[rule.include.replace(/^@/, '')]); continue; }
			let [pattern, then] = Array.isArray(rule) ? rule : [rule.regex, rule.action];
			if (Array.isArray(rule) && rule.length >= 3) {
				// With a list of actions, Monaco loses the third one.
				then = typeof then === 'string' ? { token: then, next: rule[2] } : Array.isArray(then) ? then : { ...then, next: rule[2] };
			}
			let source = typeof pattern === 'string' ? pattern : pattern.source;
			const isAtStart = source[0] === '^';
			const inside = expand(isAtStart ? source.slice(1) : source);
			const isLate = /\$[sS](\d\d?)/.test(inside), ends = endsEmbedded(then);
			found.push([string(`^(?:${inside})`), ends ? string(inside) : 0, (isAtStart ? 1 : 0) | (isLate ? 2 : 0) | (ends ? 4 : 0), action(then)]);
		}
		return found;
	};
	for (const key of Object.keys(json.tokenizer)) {
		const found = rulesOf([], json.tokenizer[key]);
		states.push([string(key), rules.length, found.length]);
		rules.push(...found);
	}
	const pairs = json.brackets ?? [['{', '}', 'delimiter.curly'], ['[', ']', 'delimiter.square'], ['(', ')', 'delimiter.parenthesis'],
		['<', '>', 'delimiter.angle']];
	for (const pair of pairs) {
		const [open, close, kind] = Array.isArray(pair) ? pair : [pair.open, pair.close, pair.token];
		brackets.push([string(fix(open)), string(fix(close)), string(kind + postfix)]);
	}
	// As Monaco looks for an embedded language: by id, by its other names, and by type.
	const names = [...new Set([name, ...about.aliases ?? []].map(x => x.toLowerCase())), ...about.mimetypes ?? [`text/x-${name}`]];
	const flags = (json.includeLF === true ? 1 : 0) | (ignoresCase ? 2 : 0) | (json.unicode === true ? 4 : 0);
	const head = [string(name), string(postfix), string(json.start ?? Object.keys(json.tokenizer)[0]), token(defaultToken, false)[1]];
	const own = rulesConvert(conf, about, string);
	const tables = [states, rules, actions, guards, words, brackets, names.map(x => [string(x)]), lists.map(x => [x]), ...own.tables];
	const texts = [...strings.keys()].map(text => Buffer.from(text));
	const numbers = [2, flags, texts.length, ...tables.map(x => x.length), ...head, ...own.head, ...texts.map(x => x.length), ...tables.flat(2)];
	return { numbers, text: Buffer.concat(texts) };
}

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

#ifdef __cplusplus
}
#endif
#endif
`);
console.log(`${made.length} grammars`);
