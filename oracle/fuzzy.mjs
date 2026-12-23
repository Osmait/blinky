// How well some letters match a word, as the fuzzy filter of Monaco says it: what its tests ask, and others made by
// chance.
//
// Usage: node oracle/fuzzy.mjs VSCODE OUTPUT [HOW_MANY [SEED]]
//
// With HOW_MANY, only the ones made by chance. A line is [what, pattern, its start, word, its start, weak, boost, answer].
// The answer is null, or the score, the start of the word and where each letter matched, from the last one to the first.
import fs from 'node:fs';
import { registerHooks } from 'node:module';
import path from 'node:path';
import { random } from './lib.mjs';

const [vscode, output, howMany, firstSeed] = process.argv.slice(2);
const calls = [];
let depth = 0;
globalThis.__fuzzy = (what, original) => function (...args) {
	depth++;
	let answer;
	try { answer = original.apply(this, args); } finally { depth--; }
	if (depth === 0) { calls.push([what, args, answer === undefined ? null : [...answer]]); }
	return answer;
};
registerHooks({
	load(url, context, next) {
		const loaded = next(url, context);
		if (!url.endsWith('/vs/base/common/filters.js')) { return loaded; }
		const names = ['fuzzyScore', 'fuzzyScoreGraceful', 'fuzzyScoreGracefulAggressive', 'anyScore'];
		return { ...loaded, source: `${loaded.source}\n${names.map(name => `${name} = __fuzzy('${name}', ${name});`).join('\n')}\n` };
	},
});
const base = path.resolve(vscode, 'out/vs/base');
const filters = await import(path.join(base, 'common/filters.js'));

const short = { fuzzyScore: 0, fuzzyScoreGraceful: 1, fuzzyScoreGracefulAggressive: 2, anyScore: 3 };
const lines = [];
let leftOut = 0;
function take() {
	for (const [what, [pattern, patternLow, patternPos, word, wordLow, wordPos, options], answer] of calls.splice(0)) {
		// The low ones are always the ones of `toLowerCase`, and half a letter is no text here.
		if (patternLow !== pattern.toLowerCase() || wordLow !== word.toLowerCase()) { leftOut++; continue; }
		if (!pattern.isWellFormed() || !word.isWellFormed()) { leftOut++; continue; }
		const { firstMatchCanBeWeak = false, boostFullMatch = true } = options ?? {};
		lines.push(JSON.stringify([short[what], pattern, patternPos, word, wordPos, firstMatchCanBeWeak ? 1 : 0, boostFullMatch ? 1 : 0, answer]));
	}
}

if (howMany === undefined) {
	// The tests of Monaco, without the library that runs them.
	const quiet = { setup() { }, teardown() { }, suiteSetup() { }, suiteTeardown() { } };
	Object.assign(globalThis, quiet);
	const tests = [];
	globalThis.suite = (_, run) => run.call({ timeout() { } });
	globalThis.test = (name, run) => tests.push([name, run]);
	globalThis.suite.skip = globalThis.test.skip = () => { };
	registerHooks({
		resolve(name, context, next) {
			return name === 'assert' ? { url: 'node:assert', shortCircuit: true } : next(name, context);
		},
	});
	await import(path.join(base, 'test/common/filters.test.js'));
	for (const [name, run] of tests) {
		try { await run.call({ timeout() { } }); } catch (error) { throw new Error(`${name}: ${error.message}`); }
	}
	take();
}

// ---------------------------------------------------------------------------------------- By chance

const names = ['foo', 'Foo', 'FOO', 'bar', 'Bar', 'get', 'set', 'Value', 'value', 'index', 'Of', 'to', 'String', 'console', 'log',
	'X', 'a', 'b', 'A', 'B', '1', '22', 'ab', 'aB', 'request', 'Animation', 'Frame', 'HTML', 'Element', 'on', 'On', 'i', 'I'];
const marks = ['_', '-', '.', ' ', '/', '\\', '\'', '"', ':', '$', '<', '>', '(', ')', '[', ']', '{', '}', '\t', '#', '=', ',', ''];
// Letters that change their size, that depend on the ones around them, that are two units, and that are emojis.
const odd = ['é', 'É', 'ß', 'ẞ', 'İ', 'ı', 'Σ', 'σ', 'ς', 'ΟΔΟΣ', '\u0307', '\u0301', '\u{10400}', '\u{10428}', '😀', '⌚', '☀', '界', 'ﬀ', 'Ж', 'ж', 'ǅ', '\uE000', '\uFFFD',
	'\u{1F1E6}', '\u00AD', '’'];
function made(next, most) {
	let text = '';
	const kind = next(8);
	for (let left = 1 + next(most); left > 0; left--) {
		text += names[next(names.length)];
		if (next(3) === 0) { text += marks[next(marks.length)]; }
		if (kind === 0 || (kind === 1 && next(4) === 0)) { text += odd[next(odd.length)]; }
	}
	return text;
}
// Some letters of a word, in order or almost, in one case or another.
function part(next, word) {
	const letters = [...word];
	let text = '';
	const every = 1 + next(4);
	for (const letter of letters) {
		if (next(every + 1) !== 0 && next(5) !== 0) { continue; }
		const how = next(6);
		text += how === 0 ? letter.toUpperCase() : how === 1 ? letter.toLowerCase() : letter;
		if (text.length > 14 && next(20) !== 0) { break; }
	}
	if (text.length > 2 && next(4) === 0) {
		const swapped = [...text], at = next(swapped.length - 1);
		[swapped[at], swapped[at + 1]] = [swapped[at + 1], swapped[at]];
		text = swapped.join('');
	}
	if (next(12) === 0) { text = marks[next(marks.length)] + text; }
	if (next(12) === 0) { text += names[next(names.length)]; }
	return text;
}
function chance(count, seed) {
	const functions = [filters.fuzzyScore, filters.fuzzyScoreGraceful, filters.fuzzyScoreGracefulAggressive, filters.anyScore];
	const next = random(seed);
	while (lines.length < count) {
		const word = made(next, next(30) === 0 ? 40 : 1 + next(5));
		const pattern = next(10) === 0 ? made(next, 2) : part(next, word);
		const start = next(6) === 0 ? next(pattern.length + 1) : 0;
		const wordStart = next(8) === 0 ? next(word.length + 1) : 0;
		const options = next(3) === 0 ? undefined : { firstMatchCanBeWeak: next(2) === 0, boostFullMatch: next(4) !== 0 };
		functions[next(4)](pattern, pattern.toLowerCase(), start, word, word.toLowerCase(), wordStart, options);
		take();
	}
}
const stream = lines.length;
chance(howMany === undefined ? stream + 4000 : Number(howMany), Number(firstSeed ?? 1));
fs.writeFileSync(output, lines.join('\n') + '\n');
console.log(`${lines.length} questions, ${stream} of the tests of Monaco, ${leftOut} left out`);
