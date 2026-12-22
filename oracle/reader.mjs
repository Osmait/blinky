// Writes `parity/recorded/reader.jsonl`: the page of text that Monaco gives to a screen reader.
//
// Usage: node oracle/reader.mjs VSCODE OUTPUT
//
// Each line of the output has a text, a selection in bytes, how many rows a page has, the `value` that a reader gets,
// where the selection starts and ends in it, in bytes too, and how many rows are before it in the page. Lines do not
// wrap. `SimplePagedScreenReaderStrategy` is the one of Monaco; what it asks of a text is answered here.
import fs from 'node:fs';
import { monaco, random as seeded } from './lib.mjs';

const [vscode, output] = process.argv.slice(2);
const { SimplePagedScreenReaderStrategy } = await monaco(vscode, 'browser/controller/editContext/screenReaderUtils.js');
const { Selection } = await monaco(vscode, 'common/core/selection.js');

const random = seeded(11);
const LETTERS = ['a', 'b', ' ', '\t', '你', '😀', 'é'];
const bytes = text => Buffer.byteLength(text);

function modelOf(text) {
	const lines = text.split('\n');
	const offset = (line, column) => lines.slice(0, line - 1).reduce((sum, each) => sum + each.length + 1, 0) + column - 1;
	// A range may go after the last line, and then it ends with the text.
	const value = r => text.slice(offset(r.startLineNumber, r.startColumn), r.endLineNumber > lines.length ? text.length : offset(r.endLineNumber, r.endColumn));
	return {
		getLineContent: line => lines[line - 1],
		getLineCount: () => lines.length,
		getLineMaxColumn: line => lines[line - 1].length + 1,
		getValueInRange: value,
		getValueLengthInRange: r => value(r).length,
		modifyPosition: () => { throw new Error('nothing is trimmed'); },
	};
}

const strategy = new SimplePagedScreenReaderStrategy();
const out = [];
for (let turn = 0; turn < 1500; turn++) {
	const lines = Array.from({ length: 1 + random(turn % 4 ? 12 : 60) }, () => Array.from({ length: random(5) }, () => LETTERS[random(LETTERS.length)]));
	const text = lines.map(line => line.join('')).join('\n');
	const place = () => { const line = random(lines.length); return [line + 1, lines[line].slice(0, random(lines[line].length + 1)).join('').length + 1]; };
	const one = place(), other = random(3) ? place() : one, rows = 1 + random(12);
	const selection = new Selection(...one, ...other);
	const state = strategy.fromEditorSelection(modelOf(text), selection, rows, false);
	const at = ([line, column]) => bytes(text.split('\n').slice(0, line - 1).map(each => each + '\n').join('') + text.split('\n')[line - 1].slice(0, column - 1));
	out.push(JSON.stringify({
		text, selection: [at(one), at(other)], rows, value: state.value,
		start: bytes(state.value.slice(0, state.selectionStart)), end: bytes(state.value.slice(0, state.selectionEnd)),
		before: state.newlineCountBeforeSelection,
	}));
}
fs.writeFileSync(output, out.join('\n') + '\n');
