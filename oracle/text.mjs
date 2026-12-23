// Turns what the tests of Monaco about text did into steps that the C tests can play.
//
// Usage: node oracle/text.mjs RECORDED OUTPUT
//
// Every step is an array: its name, the document, and then what went in and what came out. The whole
// text is saved after each change, but only as what is different from before. `tests/parity/` plays it.
// What phase 1 does not have is a `skip` with its name, so that it can be counted and never forgotten.
import fs from 'node:fs';
import { difference } from './lib.mjs';

const [input, output] = process.argv.slice(2);
const plain = value => value?.plain ?? value;

// The numbers of a place or a range, also when it comes as an object without a class.
function list(value) {
	if (value?.a) { return value.a; }
	const of = value?.plain;
	if (of?.startLineNumber !== undefined) { return [of.startLineNumber, of.startColumn, of.endLineNumber, of.endColumn]; }
	return of?.lineNumber !== undefined ? [of.lineNumber, of.column] : undefined;
}

// An argument that was the answer of an earlier step.
const resolve = (value, answers) => value?.answer
	? value.answer.reduce((at, key) => plain(at)[key], answers) : value;

// Some tests ask for the largest number there is.
const near = number => Math.min(number, 1e9);

const search = params => {
	const [pattern, isRegex, matchCase, separators] = list(params);
	return [pattern, isRegex, matchCase, separators];
};
const found = match => match === null ? null : list(plain(match).range);

// Calls of a model, and of the tree of pieces. `undefined` is a step that says nothing new.
const calls = {
	setEOL: s => ['newline', s.args[0] === 1],
	insert: s => ['insert', s.args[0], s.args[1]],
	delete: s => ['delete', s.args[0], s.args[1]],
	getOffsetAt: s => ['offset', ...(list(s.args[0]) ?? s.args), s.answer],
	getPositionAt: s => ['position', s.args[0], ...list(s.answer)],
	getLineCount: s => ['lines', s.answer],
	getLineContent: s => ['line', s.args[0], s.answer],
	getLineMaxColumn: s => ['line_end', s.args[0], s.answer],
	getLinesContent: s => ['value', [1, 1, 1e6, 1], s.answer.join('\n')],
	getLinesRawContent: s => ['value', [1, 1, 1e6, 1], s.answer],
	getValue: s => s.args.length === 0 || s.args[0] === 1 ? ['value', [1, 1, 1e6, 1], s.answer.replaceAll('\r\n', '\n')] : undefined,
	getValueInRange: s => list(s.args[0])?.every(Number.isInteger) && s.args.length === 1
		? ['value', list(s.args[0]), s.answer.replaceAll('\r\n', '\n')] : undefined,
	getValueLengthInRange: s => ['length', list(s.args[0]), s.args[1] ?? 0, s.answer],
	setValue: s => typeof s.args[0] === 'string' ? ['set', s.args[0]] : undefined,
	getFullModelRange: s => ['end', ...list(s.answer).slice(2)],
	getEOL: s => ['newline_is', s.answer === '\r\n'],
	validatePosition: s => list(s.args[0])?.every(Number.isInteger)
		? ['valid', ...list(s.args[0]).map(near), ...list(s.answer)] : undefined,
	modifyPosition: s => list(s.args[0])?.every(Number.isInteger) && Number.isInteger(s.args[1])
		? ['moved', ...list(s.args[0]), s.args[1], ...list(s.answer)] : undefined,
	validateRange: s => list(s.args[0])?.every(Number.isInteger)
		? ['valid_range', list(s.args[0]).map(near), list(s.answer)] : undefined,
	getLineCharCode: s => ['unit', ...s.args, s.answer],
	getLineRawContent: s => ['line', s.args[0], s.answer.replace(/\r?\n$/, '')],
};
const searches = {
	findMatches: s => ['find_all', ...search(s.args[1]), list(s.args[2]), s.args[4], s.answer.map(found)],
	findNextMatch: s => ['find_next', ...search(s.args[1]), list(s.args[2]), found(s.answer)],
	findPreviousMatch: s => ['find_previous', ...search(s.args[1]), list(s.args[2]), found(s.answer)],
};
const quiet = new Set(['dispose', 'PieceTreeTextBufferBuilder', 'create', 'acceptChunk', 'finish', 'getPieceTree', 'onDidChangeContent', 'getVersionId',
	'registerViewModel', 'unregisterViewModel']); // They do nothing to a text.

// Half a letter is a place for Monaco and not for us: `docs/DIVERGENCES.md`.
const isHalf = (text, at) => /^[\uD800-\uDBFF][\uDC00-\uDFFF]$/.test(text.slice(at - 1, at + 1));

// A tree of pieces does not check its ranges: a column after the end of a line takes its line break.
function wholeLines([line, column, endLine, endColumn], text) {
	const isAfter = endColumn > (text.split('\n')[endLine - 1]?.length ?? Infinity) + 1;
	return isAfter ? [line, column, endLine + 1, 1] : [line, column, endLine, endColumn];
}

function isInsideLetter(step, text) {
	if (step.call !== 'getOffsetAt' && step.call !== 'getPositionAt') { return false; }
	const [line, column] = step.call === 'getPositionAt' ? list(step.answer) : list(step.args[0]) ?? step.args;
	return isHalf(text.split('\n')[line - 1] ?? '', column - 1);
}

function edits(operations) {
	return operations.map(plain).map(o => [...list(o.range).map(near), o.text ?? '', o.forceMoveMarkers === true]);
}

// What the app is told about a change. The lines that changed, for a view, are work of another phase.
function heard(step, id) {
	const told = [];
	for (const [, [event]] of step.events ?? []) {
		const inside = plain(event);
		if (inside.rawContentChangedEvent) { told.push(['skip', 'rawContentChangedEvent']); }
		const content = inside.contentChangedEvent ? plain(inside.contentChangedEvent) : inside;
		if (content.isEolChange) { continue; } // Nothing changes inside.
		told.push(['changes', id, content.changes.map(plain).map(change => [...list(change.range), change.rangeOffset,
			change.rangeLength, change.text.replaceAll('\r\n', '\n')])]);
	}
	return told;
}

function convert(test) {
	const steps = [], texts = {}, answers = [], factories = {}, models = new Set(), inside = new Set();
	// The text as it comes, how it ends its lines, and what there is once it is open.
	const open = (id, text, pair) => {
		texts[id] = text.replace(/^\uFEFF/, '').replace(/\r\n?/g, '\n');
		steps.push(['open', Number(id), text, pair], ['is', Number(id), texts[id]]);
	};
	let different;
	test.steps.forEach((recorded, index) => {
		const step = { ...recorded, args: recorded.args?.map(x => resolve(x, answers)) };
		answers[index] = step.answer;
		const id = step.on?.o ?? step.args?.[0]?.o;
		// The tree inside of a model is not one more text.
		if (step.call === 'getPieceTree' && models.has(String(id))) { inside.add(String(step.answer.new)); }
		if (step.call === 'createSnapshot' && models.has(String(id))) {
			Object.keys(step.state ?? {}).forEach(own => inside.add(own));
			steps.push(['snapshot', id]);
			return;
		}
		const states = Object.entries(step.state ?? {}).filter(([own, s]) => s.text !== undefined && !inside.has(own));
		if (step.make === 'TextModel') {
			const [[own, state]] = states;
			models.add(own);
			open(own, step.args[0], state.eol === '\r\n');
		} else if (step.function === 'createTextBuffer') {
			const own = plain(step.answer).textBuffer.o;
			const eol = test.steps.find(s => s.on?.o === own && s.call === 'getEOL');
			open(own, step.args[0], eol?.answer === '\r\n');
		} else if (step.function === 'createTextBufferFactory') {
			factories[step.answer.new] = step.args[0];
		} else if (step.call === 'create' && factories[id] !== undefined) {
			const own = plain(step.answer).textBuffer.o;
			const eol = test.steps.find(s => s.on?.o === own && s.call === 'getEOL');
			open(own, factories[id], eol?.answer === '\r\n');
		} else if (step.function === 'isMultilineRegexSource') {
			steps.push(['multiline', step.args[0], step.answer]);
		} else if (step.call === 'applyEdits') {
			steps.push([step.throws ? 'refused' : 'edit', id, edits(step.args[0])]);
		} else if (step.static === 'TextModelSearch' && searches[step.call]) {
			const [name, ...rest] = searches[step.call](step);
			steps.push([name, id, ...rest]);
		} else {
			const made = texts[id] !== undefined && !step.throws && calls[step.call]?.(step);
			if (made?.[0] === 'value' && !models.has(String(id))) { made[1] = wholeLines(made[1], texts[id]); }
			if (made && isInsideLetter(step, texts[id])) {
				steps.push(['skip', 'a place inside a letter']);
			} else if (made) {
				steps.push([made[0], id, ...made.slice(1)]);
			} else if (!quiet.has(step.call ?? step.make)) {
				steps.push(['skip', step.call ?? step.function ?? step.make ?? `language ${step.language}`]);
			}
		}
		for (const [own, state] of states) {
			// Both write `\r\n` only when saving, but a model of Monaco also shows it.
			if (models.has(own)) { state.text = state.text.replaceAll('\r\n', '\n'); }
			if (texts[own] === undefined) { open(own, state.text, state.eol === '\r\n'); continue; }
			const change = difference(texts[own], state.text);
			if (change[1] > 0 || change[2] !== '') { steps.push(['text', Number(own), ...change]); }
			texts[own] = state.text;
		}
		steps.push(...heard(step, id));
		if (states.some(([, s]) => s.text.includes('\r'))) { different = 'the text keeps `\\r` inside'; }
	});
	const line = { file: test.file, title: test.title };
	return different ? { ...line, different, steps: [] } : { ...line, steps };
}

const lines = fs.readFileSync(input, 'utf8').trim().split('\n').map(line => JSON.parse(line));
const tests = lines.map(({ file, title, steps, reasons }) => reasons.length === 0
	? convert({ file, title, steps }) : { file, title, different: `not recorded: ${reasons[0]}`, steps: [] });
fs.writeFileSync(output, tests.map(test => JSON.stringify(test)).join('\n') + '\n');
const count = {};
for (const { steps } of tests) { for (const [name, what] of steps) { const key = name === 'skip' ? `skip ${what}` : name; count[key] = (count[key] ?? 0) + 1; } }
console.log(`${tests.length} tests, ${tests.filter(t => t.different).length} different`, count);
