// Random sessions of edits, undo and markers in the text model of Monaco, as steps for `tests/parity/`.
//
// Usage: node oracle/sessions.mjs VSCODE OUTPUT COUNT [FIRST_SEED]
//
// Half of them undo and redo. The others follow markers, without undo: Monaco joins the changes of a group before it
// undoes them, so its markers inside of them end somewhere else.
import fs from 'node:fs';
import { difference, monaco, random } from './lib.mjs';

const [vscode, output, count, first = '1'] = process.argv.slice(2);
const { createTextModel } = await monaco(vscode, 'test/common/testTextModel.js');

const letters = ['a', 'b', 'word', ' ', '\t', '\n', '\r\n', '\r', 'ñ', '你', '😀', '(', 'x\ny\nz'];
const write = (below, size) => Array.from({ length: below(size + 1) }, () => letters[below(letters.length)]).join('');
const plainText = model => model.getValue(1);

// Places in order, so that no edit is over another one. Alone, a place may be inside of a letter.
function editsMake(model, below) {
	const edits = below(4) === 0 ? 1 + below(4) : 1;
	const length = model.getValueLength();
	const offsets = Array.from({ length: edits * 2 }, () => below(length + 1)).sort((a, b) => a - b);
	if (below(3) > 0) { for (let i = 0; i < offsets.length; i += 2) { offsets[i + 1] = offsets[i]; } }
	return Array.from({ length: edits }, (_, i) => {
		const [start, end] = [offsets[2 * i], offsets[2 * i + 1]].map(offset => {
			const place = model.getPositionAt(offset);
			return edits === 1 ? place : model.validatePosition(place);
		});
		const text = write(below, 3);
		const range = [start.lineNumber, start.column, end.lineNumber, end.column];
		// An edit that does nothing is one more undo in Monaco. `\r` may be one: it goes before its `\n`.
		const isEmpty = model.validatePosition(start).equals(model.validatePosition(end));
		const isNothing = (text === '' || text === '\r') && isEmpty;
		return { range, text: isNothing ? 'a' : text, moves: below(4) === 0 };
	});
}

const ranged = ([startLineNumber, startColumn, endLineNumber, endColumn]) => ({ startLineNumber, startColumn, endLineNumber, endColumn });

async function session(seed) {
	const below = random(seed);
	const withUndo = seed % 2 === 0;
	// Monaco opens a file that only has `\r` as two line breaks.
	const written = write(below, 60);
	const start = written === '\r' ? '' : written;
	const model = createTextModel(start);
	// Inside of a text that is replaced, its markers move by two units for each `\r\n` and here by one.
	if (!withUndo) { model.setEOL(0); }
	let text = plainText(model);
	const steps = [['open', 0, withUndo ? start : text, model.getEOL() === '\r\n'], ['is', 0, text]];
	const elements = () => model._undoRedoService.getElements(model.uri).past.length;
	const marks = [];
	// In Monaco a marker may stay between the two halves of a letter. Here it goes before it, so the session ends.
	const isCut = () => marks.map(id => model.getDecorationRange(id)).some(range =>
		!model.validatePosition(range.getStartPosition()).equals(range.getStartPosition()) ||
		!model.validatePosition(range.getEndPosition()).equals(range.getEndPosition()));
	const after = () => {
		const now = plainText(model);
		steps.push(['text', 0, ...difference(text, now)]);
		text = now;
		if (withUndo) {
			steps.push(['state', 0, model.getAlternativeVersionId(), model.canUndo(), model.canRedo(), model.getEOL() === '\r\n']);
		} else if (marks.length > 0) {
			steps.push(['marks', 0, marks.map(id => {
				const range = model.getDecorationRange(id);
				return [range.startLineNumber, range.startColumn, range.endLineNumber, range.endColumn];
			})]);
		}
	};
	let canJoin = false;
	for (let turn = 0; turn < 30; turn++) {
		const what = below(10);
		const before = elements();
		if (withUndo && what < 2) {
			if (!model.canUndo()) { continue; }
			await model.undo();
			steps.push(['undo', 0]);
			canJoin = false;
		} else if (withUndo && what < 4) {
			if (!model.canRedo()) { continue; }
			await model.redo();
			steps.push(['redo', 0]);
			canJoin = false;
		} else if (withUndo && what === 4) {
			// Alone in its group. With an edit, undo of Monaco leaves another text: `docs/DIVERGENCES.md`.
			const isPair = model.getEOL() !== '\r\n';
			model.pushStackElement();
			model.pushEOL(isPair ? 1 : 0);
			model.pushStackElement();
			steps.push(['newline_push', 0, isPair, false]);
			canJoin = false;
			after();
			continue;
		} else if (!withUndo && what < 2) {
			const [place] = editsMake(model, below);
			const range = model.validateRange(ranged(place.range));
			const stickiness = below(4);
			marks.push(...model.deltaDecorations([], [{ range, options: { description: 'mark', stickiness } }]));
			steps.push(['mark', 0, [range.startLineNumber, range.startColumn, range.endLineNumber, range.endColumn], stickiness]);
		} else {
			const edits = editsMake(model, below);
			model.pushEditOperations(null, edits.map(e => ({ range: ranged(e.range), text: e.text, forceMoveMarkers: e.moves })), () => null);
			if (isCut()) { break; }
			steps.push(['push', 0, edits.map(e => [...e.range, e.text, e.moves]), elements() === before]);
			canJoin = true;
		}
		after();
		if (below(3) === 0) { model.pushStackElement(); }
		if (below(12) === 0 && canJoin) { model.popStackElement(); }
	}
	model.dispose();
	return { file: 'sessions', title: `${withUndo ? 'undo' : 'markers'}, seed ${seed}`, steps };
}

const out = fs.createWriteStream(output);
for (let seed = Number(first); seed < Number(first) + Number(count); seed++) {
	out.write(JSON.stringify(await session(seed)) + '\n');
}
out.end();
