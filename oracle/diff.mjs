// Writes `parity/recorded/diff.jsonl`: what the default diff of Monaco answers for its 58 fixtures, for the texts of its
// unit tests, and for pairs of texts made by chance.
//
// Usage: node oracle/diff.mjs VSCODE OUTPUT [PAIRS [SEED]]
//
// Without PAIRS, it writes the fixtures, the unit tests and a small sample of the others. With it, only so many pairs made
// by chance, for `diff_replay`, which can play any file. If a check of Monaco fails, the run has `complains`, and if Monaco
// ends without an answer, `throws`.
//
// Each line of the output is a pair of texts and some `runs`, one for each group of options. A change is
// `[original start, original end, modified start, modified end, [parts]]` in lines from 0, and a part is where it starts and
// ends in both texts, in lines and units of UTF-16 from 0. A move is as a change, with its changes instead of parts.
import assert from 'node:assert';
import fs from 'node:fs';
import path from 'node:path';
import { monaco, random } from './lib.mjs';

const [vscode, output, pairs, seed] = process.argv.slice(2);
const { DefaultLinesDiffComputer } = await monaco(vscode, 'common/diff/defaultLinesDiffComputer/defaultLinesDiffComputer.js');
const { DateTimeout, InfiniteTimeout } = await monaco(vscode, 'common/diff/defaultLinesDiffComputer/algorithms/diffAlgorithm.js');
const { MyersDiffAlgorithm } = await monaco(vscode, 'common/diff/defaultLinesDiffComputer/algorithms/myersDiffAlgorithm.js');
const { LineRangeFragment } = await monaco(vscode, 'common/diff/defaultLinesDiffComputer/utils.js');
const { SetMap } = await monaco(vscode, '../base/common/map.js');
const { setUnexpectedErrorHandler } = await monaco(vscode, '../base/common/errors.js');
// In the editor, a check of Monaco that fails only writes to the log, and the answer is used. So it is here.
let complaint;
setUnexpectedErrorHandler(error => { complaint = error.message; });

// ---------------------------------------------------------------------------------------------- Steps

// Monaco stops by the clock, and here it stops after so many steps: each time that it looks at the clock counts one, and
// the work since the time before. `src/features/diff_side.h` counts the same.
let work = 0, left = Infinity, isOver = false;
function charge(steps) {
	left -= steps + work;
	work = 0;
	if (left < 0) { isOver = true; }
	return !isOver;
}
DateTimeout.prototype.isValid = () => charge(1);

const compute = MyersDiffAlgorithm.prototype.compute;
MyersDiffAlgorithm.prototype.compute = function (first, second, timeout) {
	if (!timeout || timeout === InfiniteTimeout.instance) { return compute.call(this, first, second, timeout); }
	const counted = { length: first.length, getElement: at => { work++; return first.getElement(at); } };
	let round = 0;
	// The diagonals of a round count before it starts.
	const isValid = () => {
		round++;
		const lowest = -Math.min(round, second.length + round % 2);
		const highest = Math.min(round, first.length + round % 2);
		return charge(1 + Math.floor((highest - lowest) / 2) + 1);
	};
	return compute.call(this, counted, second, { isValid });
};
const { computeSimilarity } = LineRangeFragment.prototype;
LineRangeFragment.prototype.computeSimilarity = function (other) {
	// Two texts of very different sizes cannot be similar enough, and that is seen without reading them.
	const isClose = 10 * Math.abs(this.totalCount - other.totalCount) < this.totalCount + other.totalCount;
	work += 1 + (isClose ? other.totalCount : 0);
	return computeSimilarity.call(this, other);
};
const { forEach } = SetMap.prototype;
SetMap.prototype.forEach = function (key, run) {
	return forEach.call(this, key, value => { work++; run(value); });
};

// ------------------------------------------------------------------------------------------------ Runs

const computer = new DefaultLinesDiffComputer();
const part = p => [p.originalRange, p.modifiedRange].flatMap(r => [
	r.startLineNumber - 1, r.startColumn - 1, r.endLineNumber - 1, r.endColumn - 1]);
const lines = m => [m.original.startLineNumber - 1, m.original.endLineNumberExclusive - 1,
	m.modified.startLineNumber - 1, m.modified.endLineNumberExclusive - 1];
const change = c => [...lines(c), c.innerChanges.map(part)];

function run(first, second, { trim = false, subwords = false, moves = true, raw = false, steps = 0 }) {
	const options = { ignoreTrimWhitespace: trim, extendToSubwords: subwords, computeMoves: moves, maxComputationTimeMs: steps };
	[work, left, isOver] = [0, steps === 0 ? Infinity : steps, false];
	const made = { trim, subwords, moves, raw, steps };
	complaint = undefined;
	try {
		const { diff, rawChanges } = raw ? computer.computeDiffWithRawChanges(first.split('\n'), second.split('\n'), options)
			: { diff: computer.computeDiff(first.split('\n'), second.split('\n'), options), rawChanges: [] };
		made.late = diff.hitTimeout;
		made.changes = diff.changes.map(change);
		made.moved = diff.moves.map(m => [...lines(m.lineRangeMapping), m.changes.map(change)]);
		if (raw) { made.rawParts = rawChanges.map(part); }
	} catch (error) {
		made.throws = error.message;
	}
	if (complaint) { made.complains = complaint; }
	return made;
}

// How many steps a run takes until its end. With them it ends, and with one less it does not.
function stepsOf(first, second, options) {
	run(first, second, { ...options, steps: 2 ** 50 });
	return 2 ** 50 - left;
}

// -------------------------------------------------------------------------------------------- Fixtures

const folder = path.join(vscode, 'src/vs/editor/test/node/diffing/fixtures');
const read = (name, start) => {
	const file = fs.readdirSync(path.join(folder, name)).find(x => x.startsWith(start));
	return fs.readFileSync(path.join(folder, name, file), 'utf8').replaceAll('\r\n', '\n').replaceAll('\r', '\n');
};
const numbers = text => text.match(/\d+/g).map(x => x - 1);
const partOfFile = p => [...numbers(p.originalRange), ...numbers(p.modifiedRange)];
const changeOfFile = c => [...numbers(c.originalRange), ...numbers(c.modifiedRange), c.innerChanges.map(partOfFile)];

function* fixtures() {
	for (const name of fs.readdirSync(folder).sort()) {
		const [first, second] = [read(name, '1.'), read(name, '2.')];
		const trim = name.includes('trimws');
		const file = JSON.parse(fs.readFileSync(path.join(folder, name, 'advanced.expected.diff.json'), 'utf8'));
		// What goes to C is what the file expects. The first run is the one of the test of Monaco.
		const expected = {
			trim, subwords: false, moves: true, raw: false, steps: 0, late: false,
			changes: file.diffs.map(changeOfFile),
			moved: (file.moves ?? []).map(m => [...numbers(m.originalRange), ...numbers(m.modifiedRange), m.changes.map(changeOfFile)]),
		};
		assert.deepStrictEqual(run(first, second, { trim }), expected, name);
		const others = [{ trim: !trim }, { trim: !trim, subwords: true, moves: false }, { subwords: true, raw: true },
			{ steps: 100 }, { steps: 10_000 }, { steps: 300_000 }, { steps: 300_000, trim: true, raw: true }];
		const all = stepsOf(first, second, {});
		if (all > 1) { others.push({ steps: all }, { steps: all - 1 }); }
		yield { name: `fixture ${name}`, a: first, b: second, runs: [expected, ...others.map(x => run(first, second, x))] };
	}
}

// The texts of `defaultLinesDiffComputer.test.ts` and `verifyLinesDiff.test.ts`.
function* units() {
	const all = [
		['a a a a', 'b b b b'], ['same', 'same'], ['', 'new\nfile\n'], ['old\nfile\n', ''], ['a\nb\nc', '\ta\nb\n\tc'],
		['first\n\nlast', 'FIRST\n\nLAST'], ['a a\nunchanged\nz z', 'b b\nunchanged\ny y'], ['\u{1f600}a\u{1f600}a', '\u{1f600}b\u{1f600}b'],
		['one\ntwo\nthree\nfour', 'three\nfour\none\ntwo'], ['a\n\tb\nc', 'a\n  B\nc'],
		['\t\t\t\t// ignore\n\t\t\t}\n\t}\n\t\tthis._recommendations = [];\n\t\tthis._ignoredRecommendations = [];\n\t\t\t\t\t}',
			'\t\tthis._recommendations = [];\n\t\tthis._ignoredRecommendations = [];\n\n\t\t\t\t// ignore\n\t\t\t}\n\t\t}'],
	];
	for (const [a, b] of all) {
		const runs = [{}, { raw: true, moves: false }, { raw: true, subwords: true }, { trim: true, moves: false }, { raw: true, moves: false, steps: 1 }];
		yield { name: 'unit test', a, b, runs: runs.map(x => run(a, b, x)) };
	}
}

// ------------------------------------------------------------------------------------------- By chance

const words = ['foo', 'Bar', 'fooBar', 'getValueOf', 'x', 'i', '42', 'return', 'if', 'HTTPServer', 'a1b2', 'const', 'the', 'end', 'line'];
const marks = [' ', ' ', ' ', '(', ')', ', ', '; ', '.', ' = ', '{', '}', '\t', '"', '/', ''];
const far = ['é', 'e\u0301', 'ñ', '漢', '字', '\u{1f600}', '\u{1f601}', '\u{1f468}\u200d\u{1f469}\u200d\u{1f467}', '\u{1f44d}\u{1f3fd}', '\u{1f1e9}\u{1f1f4}',
	'\u{1f1e9}\u{1f1ea}', '\u00a0', '\u3000', '\ufeff', '\u0301', 'क्ष', '각', 'ᄀ', '\u2028', '\u{20000}'];

const makers = {
	// A few kinds of lines, so that most of them are in several places.
	lines(next, pick) {
		const kinds = [...new Set(['', '}', 'a', 'b', ' a', '\ta', 'a ', 'return foo;', '\treturn foo;', '  return foo;', 'const bar = 1;', '{', 'if (x) {', '\t}'])]
			.sort(() => next(3) - 1).slice(0, 2 + next(6));
		const text = () => Array.from({ length: next(14) + 1 }, () => pick(kinds)).join('\n');
		return [text(), text()];
	},
	// One or a few lines of words, and some changes.
	words(next, pick) {
		const size = pick([4, 12, 30, 90, 200]);
		const items = Array.from({ length: next(size) + 1 }, () => next(9) === 0 ? '\n' : pick(next(2) ? words : marks));
		return [items.join(''), change_items(next, items, () => next(9) === 0 ? '\n' : pick(next(2) ? words : marks)).join('')];
	},
	// Letters of two or three kinds: everything looks like everything.
	letters(next, pick) {
		const kinds = pick(['ab', 'ab ', 'aA', 'a\n', 'ab\n', 'aB1 ', 'a, ', 'xyz;\n \t']);
		const text = () => Array.from({ length: next(pick([5, 20, 60, 400])) }, () => pick([...kinds])).join('');
		return [text(), text()];
	},
	// Letters that are not of ASCII, in the middle of others.
	far(next, pick) {
		const items = Array.from({ length: next(40) + 1 }, () => pick(next(2) ? far : [...words, ...marks, '\n']));
		return [items.join(''), change_items(next, items, () => pick(next(3) ? far : words)).join('')];
	},
	// Code, with lines that change, move and are written twice.
	code(next, pick) {
		const line = () => '\t'.repeat(next(4)) + Array.from({ length: next(8) }, () => pick(next(2) ? words : marks)).join('').trimStart();
		const items = Array.from({ length: next(pick([10, 40, 120])) + 1 }, line);
		return [items.join('\n'), change_lines(next, items, line).join('\n')];
	},
	// The same with real files: some lines of a fixture.
	real(next, pick) {
		const all = read(pick(names), pick(['1.', '2.'])).split('\n');
		const start = next(all.length);
		const items = all.slice(start, start + 5 + next(pick([20, 60, 200])));
		return [items.join('\n'), change_lines(next, items, () => pick(all)).join('\n')];
	},
	// More lines than what the table of Monaco takes, of few kinds.
	many(next, pick) {
		const kinds = Array.from({ length: pick([2, 5, 40, 400]) }, (_, at) => `${' '.repeat(at % 3)}line ${at}`);
		const items = Array.from({ length: 850 + next(300) }, () => pick(kinds));
		const others = change_lines(next, change_lines(next, items, () => pick(kinds)), () => pick(kinds));
		return [items.join('\n'), others.join('\n')];
	},
	// Blocks that go to another place, with some letters changed on the way.
	moved(next, pick) {
		const line = () => '\t'.repeat(next(3)) + Array.from({ length: 2 + next(7) }, () => pick(words)).join(pick([' ', '.', ', ']));
		const block = () => Array.from({ length: 2 + next(9) }, () => next(7) === 0 ? pick(['', '}', '{']) : line());
		const blocks = Array.from({ length: 2 + next(6) }, block);
		const others = blocks.map(b => next(2) ? b : b.map(l => next(4) ? l : l.replace(/\w+/, () => pick(words))));
		for (let step = next(4); step >= 0; step--) {
			const [taken] = others.splice(next(others.length), 1);
			others.splice(next(others.length + 1), 0, taken);
			if (next(5) === 0) { others.splice(next(others.length + 1), 0, block()); }
		}
		return [blocks.flat().join('\n'), others.flat().join('\n')];
	},
};
const names = fs.readdirSync(folder).sort();

function change_items(next, items, make) {
	const changed = [...items];
	for (let step = next(6) + 1; step > 0; step--) {
		const at = next(changed.length + 1);
		changed.splice(at, next(4), ...Array.from({ length: next(4) }, make));
	}
	return changed;
}
function change_lines(next, items, make) {
	const changed = [...items];
	for (let step = next(8); step >= 0; step--) {
		const at = next(changed.length + 1);
		switch (next(6)) {
			case 0: changed.splice(at, next(6)); break;
			case 1: changed.splice(at, 0, ...Array.from({ length: next(6) }, make)); break;
			case 2: changed.splice(at, 1, make()); break;
			case 3: for (let line = at; line < Math.min(at + 4, changed.length); line++) { changed[line] = `\t${changed[line]}`; } break;
			case 4: { const block = changed.splice(at, 3 + next(8)); changed.splice(next(changed.length + 1), 0, ...block); break; }
			case 5: if (at < changed.length) { changed[at] = changed[at].replace(/\w+/, () => words[next(words.length)]); } break;
		}
	}
	return changed.length === 0 ? [''] : changed;
}

function byChance(kind, number) {
	const next = random(number);
	// A model of Monaco has no mark of its encoding at the start of its text.
	const [a, b] = makers[kind](next, list => list[next(list.length)]).map(text => text.replace(/^\ufeff+/, ''));
	const options = { trim: next(3) === 0, subwords: next(3) === 0, moves: next(3) !== 0, raw: next(6) === 0, steps: next(5) === 0 ? 1 + next(10 ** (1 + next(5))) : 0 };
	if (next(12) === 0) { options.steps = Math.max(0, stepsOf(a, b, options) - next(2)); }
	return { name: `${kind} ${number}`, a, b, runs: [run(a, b, options)] };
}

const records = [];
const kinds = Object.keys(makers);
if (pairs === undefined) {
	records.push(...fixtures(), ...units());
	for (const kind of kinds) {
		const count = kind === 'many' ? 4 : kind === 'real' || kind === 'code' ? 60 : 150;
		for (let at = 0; at < count; at++) { records.push(byChance(kind, at + 1)); }
	}
} else {
	const first = Number(seed ?? 1);
	for (let at = 0; at < Number(pairs); at++) {
		// One of `many` for each 40 of the others, because it is as long as all of them.
		const kind = at % 40 === 39 ? 'many' : kinds.filter(x => x !== 'many')[at % (kinds.length - 1)];
		records.push(byChance(kind, first + at));
	}
}
fs.writeFileSync(output, records.map(x => JSON.stringify(x)).join('\n') + '\n');
const threw = records.flatMap(x => x.runs.map(r => [x.name, r.throws ?? r.complains])).filter(([, message]) => message);
console.log(`${records.length} pairs, ${records.reduce((sum, x) => sum + x.runs.length, 0)} runs, ${threw.length} errors of Monaco`);
console.log(threw.slice(0, 5));
