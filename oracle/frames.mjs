// Writes `parity/recorded/frames.jsonl`: the rows of a view of Monaco with everything that it paints in them, for texts
// made by chance with wrapping, hidden lines, hints, decorations and selections.
//
// Usage: node oracle/frames.mjs VSCODE OUTPUT [TEXTS] [SEED]
//
// Each line of the output is one text, only of ASCII. Every place is a byte of it. `column` is where its rows are cut,
// or zero, and `indent` how: none, same, one more or two more. `hidden` has the first line and how many. A hint has
// its place, whether it goes after what sticks to it, its letters, and its width in narrow letters if it has none. A
// decoration has its range and what it paints: 1 its letters, 2 what is behind them, 4 something before, 8 something
// after, 16 whole lines. A selection has where it started and where its cursor is. After them come the rows, with their
// line, letters, blanks at the start, visible width before them, and `inline`: start, end, which one (hints go after
// the decorations), and 0 for letters, 1 before, 2 after, 4 only width. `parts` says where each decoration is, `ranges`
// each selection and `cursors` each cursor: row and byte, without the blanks.
import fs from 'node:fs';
import './page.mjs';
import { monaco, random as seeded } from './lib.mjs';

const [vscode, output, count = '400', seed = '5'] = process.argv.slice(2);
const { createTextModel } = await monaco(vscode, 'test/common/testTextModel.js');
const { testViewModelOfModel } = await monaco(vscode, 'test/browser/viewModel/testViewModel.js');
const { Position } = await monaco(vscode, 'common/core/position.js');
const { Range } = await monaco(vscode, 'common/core/range.js');
const { ModelDecorationOptions } = await monaco(vscode, 'common/model/textModel.js');
const { EditorOptions } = await monaco(vscode, 'common/config/editorOptions.js');

const random = seeded(Number(seed));
const words = ['a', 'word', 'long_name', '(', ') ', ' ', '  ', '\t', ', ', 'x = 1;', '\n', '\n', '\n    ', '\n\t'];
const optionsOf = (index, kind) => ModelDecorationOptions.register({
	description: 'recorded', stickiness: 1,
	inlineClassName: kind & 1 ? `d${index}` : null, className: kind & 2 ? 'back' : null,
	beforeContentClassName: kind & 4 ? `d${index}` : null, afterContentClassName: kind & 8 ? `d${index}` : null,
	isWholeLine: (kind & 16) !== 0, showIfCollapsed: true,
});

// What the tests of Monaco look at: `viewModelDecorations.test.ts` and `inlineDecorations.test.ts`.
const buffer = 'hello world, this is a buffer that will be wrapped';
const letters = 'abcdefghij';
const tested = [
	{ text: buffer, column: 13, decorations: [[1, 2], [1, 13], [1, 14], [1, 35], [1, 50], [13, 13], [13, 15], [13, 35], [13, 50],
		[15, 17], [15, 35], [15, 50], [35, 35], [35, 50], [39, 50]].map(x => [...x, 15]) },
	{ text: buffer, column: 13, decorations: [[49, 50, 4]] },
	{ text: '', decorations: [[0, 0, 12]] },
	{ text: 'hello world', decorations: [[1, 5, 13]] },
	{ text: 'line one\nline two\nline three', decorations: [[5, 23, 1], [0, 4, 1], [14, 17, 13]] },
	// Hints: in the middle, several, over two rows, and in a later one.
	{ text: letters, hints: [[5, 0, 'inject', 0]] },
	{ text: letters, hints: [[2, 0, 'AA', 0], [6, 0, 'BBB', 0]] },
	{ text: letters, column: 7, hints: [[4, 0, 'INJECTED', 0]] },
	{ text: `    ${letters}`, column: 9, indent: 1, hints: [[6, 0, 'INJECTED', 0], [12, 0, 'X', 0]] },
	// With only a width: in the middle, at the start, in an empty line, where two rows meet, at the end, and by another.
	{ text: letters, hints: [[5, 0, '', 7]] },
	{ text: letters, hints: [[0, 0, '', 7]] },
	{ text: '', hints: [[0, 0, '', 7]] },
	{ text: letters, column: 12, hints: [[5, 0, '', 7]] },
	{ text: letters, hints: [[10, 0, '', 7]] },
	{ text: letters, hints: [[5, 0, '', 7], [5, 0, 'x', 0]] },
];

const out = [];
for (let turn = 0; turn < tested.length + Number(count); turn++) {
	const asked = tested[turn];
	const text = asked ? asked.text : Array.from({ length: random(40) }, () => words[random(words.length)]).join('');
	const column = asked ? asked.column ?? 0 : random(4) ? 6 + random(24) : 0, indent = asked ? asked.indent ?? 0 : random(4);
	const model = createTextModel(text);
	const at = () => random(text.length + 1);
	const range = () => { const a = at(), b = random(3) ? a + random(12) : a; return [a, Math.min(b, text.length)]; };
	const place = ([a, b]) => Range.fromPositions(model.getPositionAt(a), model.getPositionAt(b));
	const decorations = asked ? asked.decorations ?? [] : Array.from({ length: random(6) }, () => [...range(), 1 + random(31)]);
	const hints = asked ? asked.hints ?? [] : Array.from({ length: random(4) }, () => {
		const letters = ['', 'i', ': int', 'a longer hint '][random(4)];
		return [at(), random(2), letters, letters ? 0 : 7 * (1 + random(2))];
	});
	const lines = model.getLineCount();
	const hidden = Array.from({ length: asked ? 0 : random(3) }, () => { const line = random(lines); return [line, Math.min(1 + random(3), lines - line)]; })
		.sort((a, b) => a[0] - b[0]).filter(([line], i, all) => i === 0 || line > all[i - 1][0] + all[i - 1][1]);
	if (hidden.reduce((sum, x) => sum + x[1], 0) >= lines) { hidden.length = 0; }
	const selections = Array.from({ length: 1 + random(3) }, () => [at(), at()]);
	const looks = decorations.map(([, , kind], i) => optionsOf(i, kind));
	model.deltaDecorations([], decorations.map(([a, b], i) => ({ range: place([a, b]), options: looks[i] })));
	model.deltaDecorations([], hints.map(([a, after, content, width], i) => ({
		range: place([a, a]),
		options: ModelDecorationOptions.register({
			description: 'hint', showIfCollapsed: true,
			[after ? 'after' : 'before']: { content, inlineClassName: `h${i}`, ...(content ? {} : { widthInEm: width * 10 / 14 }) },
		}),
	})));
	const options = {
		wordWrap: column ? 'wordWrapColumn' : 'off', wordWrapColumn: column, wrappingIndent: ['none', 'same', 'indent', 'deepIndent'][indent],
		fontSize: 14, fontFamily: 'mono',
	};
	testViewModelOfModel(model, options, view => {
		view.setHiddenAreas(hidden.map(([line, many]) => new Range(line + 1, 1, line + many, 1)));
		const converter = view.coordinatesConverter;
		const which = name => name[0] === 'd' ? Number(name.slice(1)) : decorations.length + Number(name.slice(1));
		const ours = x => /^[dh][0-9]+$/.test(x.inlineClassName); // Brackets have their own.
		// As the editor asks: for one row alone, Monaco does not find what starts in the next rows of its line.
		const screen = new Range(1, 1, view.getLineCount(), view.getLineMaxColumn(view.getLineCount()));
		const starts = [], rows = [];
		for (let line = 1; line <= view.getLineCount(); line++) {
			const data = view.getViewportViewLineRenderingData(screen, line), inline = data.inlineDecorations.filter(ours);
			const blanks = data.minColumn - 1;
			starts.push(blanks);
			const first = converter.convertViewPositionToModelPosition(new Position(line, data.minColumn));
			rows.push({
				line: first.lineNumber - 1, text: data.content.slice(blanks), blanks, width: data.startVisibleColumn, more: data.continuesWithWrappedLine,
				inline: inline.map(x => [x.range.startColumn - 1 - blanks, x.range.endColumn - 1 - blanks, which(x.inlineClassName), x.type]),
			});
			// One over several rows is the same object for all of them, with places outside of this one.
			for (const [i, x] of inline.entries()) {
				const row = rows.at(-1).inline[i];
				if (x.range.startLineNumber < line) { row[0] = 0; }
				if (x.range.endLineNumber > line) { row[1] = data.content.length - blanks; }
			}
		}
		const spot = p => [p.lineNumber - 1, p.column - 1 - starts[p.lineNumber - 1]];
		const all = view.getDecorationsInViewport(screen);
		const parts = decorations.map(() => null);
		for (const x of all) {
			const index = looks.indexOf(x.options);
			if (index >= 0) { parts[index] = [...spot(x.range.getStartPosition()), ...spot(x.range.getEndPosition())]; }
		}
		out.push({
			text, column, indent, hidden, hints, decorations, selections, rows, parts,
			ranges: selections.map(([a, b]) => { const r = converter.convertModelRangeToViewRange(place([Math.min(a, b), Math.max(a, b)])); return [...spot(r.getStartPosition()), ...spot(r.getEndPosition())]; }),
			cursors: selections.map(([, b]) => spot(converter.convertModelPositionToViewPosition(model.getPositionAt(b)))),
		});
	});
	model.dispose();
}
const first = { before: EditorOptions.wordWrapBreakBeforeCharacters.defaultValue, after: EditorOptions.wordWrapBreakAfterCharacters.defaultValue };
fs.writeFileSync(output, [first, ...out].map(x => JSON.stringify(x)).join('\n') + '\n');
console.log(`${out.length} texts, ${out.reduce((sum, x) => sum + x.rows.length, 0)} rows`);
process.exit(0);
