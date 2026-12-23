// Writes `parity/recorded/find.jsonl`: what Monaco finds with regular expressions, in texts and patterns made by chance.
//
// Usage: node oracle/find.mjs VSCODE OUTPUT [RECORDS [SEED]]
//
// Without RECORDS, it writes a small sample. With it, so many of them, for `find_replay`, which can play any file.
//
// Each line of the output has a `text`, a `pattern`, whether the case counts (`case`) and the letters that end a word
// (`words`, or null). `good` is false if JavaScript refuses the pattern, and then there is nothing more. `runs` has some
// searches: from a place to another one (`all`), or the first one from a place, going on from the top (`next`). A match is
// `[start, end, groups]` in bytes, and a group is its text or null. A pattern is left
// out if V8 needs more than a second, or if it finds something between the two halves of a letter of UTF-16.
import fs from 'node:fs';
import vm from 'node:vm';
import { monaco, random } from './lib.mjs';

const [vscode, output, records = '3000', seed = '1'] = process.argv.slice(2);
const { createTextModel } = await monaco(vscode, 'test/common/testTextModel.js');
const { USUAL_WORD_SEPARATORS } = await monaco(vscode, 'common/core/wordHelper.js');

const number = random(Number(seed));
const chance = () => number(1 << 20) / (1 << 20);
const pick = list => list[Math.floor(chance() * list.length)];
const upTo = count => Math.floor(chance() * (count + 1));

// Few letters, so that there are many matches. Some are the same as others in another case, with another size.
const letters = ['a', 'a', 'a', 'b', 'b', 'c', 'A', 'B', '1', '2', ' ', ' ', '_', '-', '(', ')', '=', '\t', 'ñ', 'Ñ', '你', '😀',
	's', 'S', 'ſ', 'k', 'K', '\u212a', '\u2028', '\u00a0', 'ß', 'é'];
const words = ['foo', 'Foo', 'bar', 'const', 'function', 'abab', 'x = x', 'aaaa', 'foo(', '// todo', '=>', 'Service'];
const piece = () => chance() < 0.4 ? pick(words) : Array.from({ length: 1 + upTo(4) }, () => pick(letters)).join('');
const line = () => Array.from({ length: upTo(5) }, piece).join(chance() < 0.5 ? ' ' : '');
const textOf = () => Array.from({ length: 1 + upTo(7) }, line).join('\n');

const escape = text => text.replace(/[\\^$.*+?()[\]{}|/]/g, '\\$&');
const classes = ['\\d', '\\w', '\\s', '\\D', '\\S', '.', '[a-c]', '[^a]', '[^\\s]', '[A-Z]', '[ab]', '[a-zñ]', '[^b-z]', '[\\w-]', '[^]', '[ſk]', '\\p{L}', '\\p{Lu}',
	'\\P{Ll}', '\\p{sc=Latin}', '[^\\p{L}]', '\\p{Script=Han}', '\\p{White_Space}', '[\\p{N}_]'];
const breaks = ['\\n', '\\W', '\\r?\\n', '[^\\n]', '\n', '[\\n ]', '\\s*\\n'];
const inside = ['?i:', '?-i:', '?s:', '?m:', '?-m:', '?i-s:', '?-ims:'];
const edges = ['^', '$', '\\b', '\\B', '^', '$'];
const times = ['*', '+', '?', '*?', '+?', '??', '{2}', '{1,2}', '{2,}', '{0,3}?', '{0}'];

// `state` counts the groups, and says whether the pattern may have line breaks.
function atom(state, depth) {
	const what = chance();
	if (what < 0.4) { return escape(chance() < 0.4 ? pick(words) : pick(letters)); }
	if (what < 0.62) { return pick(classes); }
	if (what < 0.7 && state.breaks) { return pick(breaks); }
	if (what < 0.75 && state.groups > 0) { return `\\${1 + upTo(state.groups - 1)}`; }
	if (depth === 0) { return pick(classes); }
	if (what < 0.86) { state.groups++; return `(${choice(state, depth - 1)})`; }
	if (what < 0.9) { return `(?:${choice(state, depth - 1)})`; }
	if (what < 0.94) { return `(${pick(inside)}${choice(state, depth - 1)})`; }
	return `(${pick(['?=', '?!', '?<=', '?<!'])}${choice(state, depth - 1)})`;
}
function sequence(state, depth) {
	let made = '';
	for (let left = 1 + upTo(3); left > 0; left--) {
		if (chance() < 0.15) { made += pick(edges); }
		const one = atom(state, depth);
		const isLook = /^\(\?[=!<]/.test(one);
		const isLong = one.length > 1 && !/^(\\?.|\\[a-zA-Z0-9]|\\p\{\w+\}|\[.*\]|\(.*\))$/su.test(one);
		made += isLong && chance() < 0.3 ? `(?:${one})${pick(times)}` : one + (!isLook && !isLong && chance() < 0.35 ? pick(times) : '');
	}
	return chance() < 0.1 ? made + pick(edges) : made;
}
function choice(state, depth) {
	const options = [sequence(state, depth)];
	while (chance() < 0.2) { options.push(chance() < 0.1 ? '' : sequence(state, depth)); }
	return options.join('|');
}

function isGood(pattern, flags) {
	try { new RegExp(pattern, flags); return true; } catch { return false; }
}

// Runs something, and answers false if it needs more than a second.
function inTime(run) {
	try {
		vm.runInNewContext('run()', { run }, { timeout: 1000 });
		return true;
	} catch (error) {
		if (error.code === 'ERR_SCRIPT_EXECUTION_TIMEOUT') { return false; }
		throw error;
	}
}

const isHalf = (text, at) => at > 0 && /^[\ud800-\udbff][\udc00-\udfff]$/.test(text.slice(at - 1, at + 1));

const file = fs.openSync(output, 'w');
let slow = 0, halves = 0;
for (let record = 0; record < Number(records); record++) {
	const text = textOf();
	// Some patterns are parts of the text, as when somebody looks for what they see.
	const from = upTo(text.length);
	const seen = [...text.slice(from, from + 1 + upTo(6))].join('').replace(/[\ud800-\udfff]/g, '');
	const state = { groups: 0, breaks: chance() < 0.25 };
	const pattern = chance() < 0.12 && seen ? escape(seen) : choice(state, 2);
	const isCase = chance() < 0.6;
	const separators = chance() < 0.25 ? pick([USUAL_WORD_SEPARATORS, '-', '=()ñ']) : null;
	const made = { text, pattern, case: isCase, words: separators, good: isGood(pattern, isCase ? 'gu' : 'giu') };
	if (made.good && pattern !== '') {
		const model = createTextModel(text);
		const bytes = Buffer.from(text);
		let hasHalf = false;
		const byteOf = position => {
			const at = model.getOffsetAt(position);
			hasHalf ||= isHalf(text, at);
			return Buffer.byteLength(text.slice(0, at));
		};
		const isLetter = byte => byte === bytes.length || (bytes[byte] & 0xc0) !== 0x80;
		const place = () => { let byte = upTo(bytes.length); while (!isLetter(byte)) { byte--; } return byte; };
		const positionOf = byte => model.getPositionAt(bytes.subarray(0, byte).toString().length);
		const matchOf = m => [byteOf(m.range.getStartPosition()), byteOf(m.range.getEndPosition()), m.matches.map(x => x ?? null)];
		const all = (start, end) => {
			const [a, b] = [positionOf(start), positionOf(end)];
			const range = { startLineNumber: a.lineNumber, startColumn: a.column, endLineNumber: b.lineNumber, endColumn: b.column };
			return { start, end, matches: model.findMatches(pattern, range, true, isCase, separators, true, 100_000).map(matchOf) };
		};
		const [one, other] = [place(), place()];
		const starts = [place(), place()];
		const isDone = inTime(() => {
			made.runs = [all(0, bytes.length), all(Math.min(one, other), Math.max(one, other))];
			for (const start of starts) {
				const found = model.findNextMatch(pattern, positionOf(start), true, isCase, separators, true);
				made.runs.push({ next: start, matches: found ? [matchOf(found)] : [] });
			}
		});
		model.dispose();
		if (!isDone) { slow++; continue; }
		if (hasHalf) { halves++; continue; }
	}
	fs.writeSync(file, JSON.stringify(made) + '\n');
}
fs.closeSync(file);
console.log(`${records} patterns, ${slow} of them too slow for V8, ${halves} with half a letter`);
process.exit(0);
