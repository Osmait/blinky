// Writes `parity/recorded/guides.jsonl`: the guides that Monaco paints in the rows of a view, with wrapping, hidden
// lines and hints, over texts made by chance.
//
// Usage: node oracle/guides.mjs VSCODE OUTPUT [TEXTS] [FIRST_SEED]
//
// Each line of the output is one text, with its language already converted, `tab` and `indent`, the `column` where its
// rows are cut or zero, `wrap` as `BLK_WRAP_INDENT_...`, its `hints` (line, byte, whether it goes after what sticks to
// it, letters), and the lines that are `hidden` (the first one and how many). Each one of its `asks` has the line and the
// byte of the cursor, the first row and how many, the flags as `BLK_GUIDES_...`, and the guides: the row, the kind as
// `BLK_GUIDE_...`, the level, whether it is active, where it starts and how wide it is, both in columns.
//
// Two answers of Monaco depend on where the screen ends (`docs/DIVERGENCES.md`), and here they do not:
//   the last line that is asked has no guide of a pair that goes on after it, so one line more is asked.
//   a wrapped line without indentation has guides in its last row if the screen starts there, so its first row is asked.
// And one is left out: with a hint at the end of a line that takes more rows, Monaco counts fewer rows for that line than
// it has, and gives the guides of each row after it to another one.
import fs from 'node:fs';
import './page.mjs';
import { convert } from './convert.mjs';
import { monaco, random as seeded } from './lib.mjs';

const [vscode, output, count = '400', firstSeed = '1'] = process.argv.slice(2);
const { createModelServices, instantiateTextModel } = await monaco(vscode, 'test/common/testTextModel.js');
const { testViewModelOfModel } = await monaco(vscode, 'test/browser/viewModel/testViewModel.js');
const { IndentGuidesOverlay } = await monaco(vscode, 'browser/viewParts/indentGuides/indentGuides.js');
const { DisposableStore } = await monaco(vscode, '../base/common/lifecycle.js');
const { ILanguageConfigurationService } = await monaco(vscode, 'common/languages/languageConfigurationRegistry.js');
const { ILanguageService } = await monaco(vscode, 'common/languages/language.js');
const { ModelDecorationOptions } = await monaco(vscode, 'common/model/textModel.js');
const { Position } = await monaco(vscode, 'common/core/position.js');
const { Range } = await monaco(vscode, 'common/core/range.js');

const conf = { brackets: [['{', '}'], ['[', ']'], ['(', ')']] };
const converted = convert({ name: 'one', language: { tokenizer: { root: [] } }, conf });
const language = { numbers: converted.numbers, text: converted.text.toString() };
const words = ['a', 'word', 'long_name', '{', '{', '}', '}', '(', ')', '[', ']', ' ', '  ', ', ', 'x = 1;', 'é', '漢', '\t', '\n', '\n',
	'\n  ', '\n    ', '\n\t', '\n      ', '\n\n', ' {\n    ', ' {\n        ', '\n  }', '\n}', '\n    }'];
const bytes = text => Buffer.byteLength(text);
const total = {};
let shifted = 0;

function record(seed) {
	const random = seeded(seed), pick = list => list[random(list.length)], store = new DisposableStore();
	const services = createModelServices(store);
	store.add(services.get(ILanguageService).registerLanguage({ id: 'one' }));
	store.add(services.get(ILanguageConfigurationService).register('one', conf));
	const text = Array.from({ length: random(pick([20, 60, 160])) }, () => pick(words)).join('');
	const tab = pick([2, 4, 8]), indent = pick([2, 4, tab]), byKind = random(2) === 1;
	const model = store.add(instantiateTextModel(services, text, 'one', { tabSize: tab, indentSize: indent }));
	model.tokenization.forceTokenization(model.getLineCount());
	const column = random(4) ? 6 + random(24) : 0, wrap = random(4), lines = model.getLineCount();
	const anywhere = () => model.validatePosition(model.getPositionAt(random(model.getValueLength() + 1)));
	const spot = p => [p.lineNumber - 1, bytes(model.getLineContent(p.lineNumber).slice(0, p.column - 1))];
	const hints = Array.from({ length: random(3) ? 0 : 1 + random(3) }, () => [anywhere(), random(2), pick(['i', ': int', 'a longer hint '])]);
	model.deltaDecorations([], hints.map(([place, after, content]) => ({ range: Range.fromPositions(place),
		options: ModelDecorationOptions.register({ description: 'hint', showIfCollapsed: true, [after ? 'after' : 'before']: { content } }) })));
	const hidden = Array.from({ length: random(3) }, () => { const line = random(lines); return [line, Math.min(1 + random(5), lines - line)]; })
		.sort((a, b) => a[0] - b[0]).filter(([line], i, all) => i === 0 || line > all[i - 1][0] + all[i - 1][1]);
	if (hidden.reduce((sum, x) => sum + x[1], 0) >= lines) { hidden.length = 0; }
	const made = { seed, languages: [language], text: model.getValue(), tab, indent, column, wrap,
		hints: hints.map(([place, ...rest]) => [...spot(place), ...rest]), hidden, asks: [] };
	const { getLinesBracketGuides } = model.guides;
	model.guides.getLinesBracketGuides = (first, last, ...rest) =>
		getLinesBracketGuides.call(model.guides, first, Math.min(last + 1, lines), ...rest).slice(0, last - first + 1);
	const options = { wordWrap: column ? 'wordWrapColumn' : 'off', wordWrapColumn: column, wrappingIndent: ['none', 'same', 'indent', 'deepIndent'][wrap],
		fontSize: 14, fontFamily: 'mono', autoIndent: 'none' };
	testViewModelOfModel(model, options, view => {
		// Making the view gives the model the usual one.
		model.updateOptions({ bracketColorizationOptions: { enabled: true, independentColorPoolPerBracketType: byKind } });
		if (model.getOptions().bracketPairColorizationOptions.independentColorPoolPerBracketType !== byKind) { throw new Error('the option was lost'); }
		view.setHiddenAreas(hidden.map(([line, many]) => new Range(line + 1, 1, line + many, 1)));
		const rows = view.getLineCount();
		const lineOf = row => view.coordinatesConverter.convertViewPositionToModelPosition(new Position(row, view.getLineMinColumn(row))).lineNumber;
		const { getLinesIndentGuides } = view;
		view.getLinesIndentGuides = (first, last) => {
			let from = first;
			while (from > 1 && lineOf(from - 1) === lineOf(first)) { from--; }
			for (let row = from; row <= rows && (row <= last || lineOf(row) === lineOf(last)); row++) {
				const line = lineOf(row), end = new Position(line, model.getLineMaxColumn(line));
				const isEnd = row === rows || lineOf(row + 1) !== line;
				if (isEnd && view.coordinatesConverter.convertModelPositionToViewPosition(end).lineNumber !== row) { isShifted = true; }
			}
			return getLinesIndentGuides.call(view, from, last).slice(first - from);
		};
		// Where a column of a row is, counting the ones of the letters before it.
		const left = (row, to) => {
			const { content, startVisibleColumn } = view.getViewLineData(row);
			let visible = startVisibleColumn, sum = 0;
			// The blanks before a row that is not the first one do not move its tabs.
			const blanks = view.getLineMinColumn(row) - 1;
			for (const letter of content.slice(blanks, Math.max(blanks, to - 1))) {
				const wide = letter === '\t' ? tab - visible % tab : letter === '漢' ? 2 : 1;
				visible += wide, sum += wide;
			}
			return sum + Math.min(blanks, to - 1);
		};
		let isShifted;
		for (let each = 0; each < 6; each++) {
			isShifted = false;
			const [indentation, pairs, across, lightPair, light] = [random(5) > 0, random(4), random(3), random(2) === 1, random(3)];
			const guides = { indentation, bracketPairs: [false, 'active', true, true][pairs], bracketPairsHorizontal: [false, true, 'active'][across],
				highlightActiveBracketPair: lightPair, highlightActiveIndentation: [false, true, 'always'][light] };
			const flags = (indentation ? 1 : 0) | [0, 4, 2, 2][pairs] | [0, 8, 16][across] | (lightPair ? 32 : 0) | [0, 64, 128][light] | (byKind ? 256 : 0);
			const place = anywhere(), cursor = view.coordinatesConverter.convertModelPositionToViewPosition(place);
			const first = 1 + random(rows), last = Math.min(rows, first + random(12));
			const found = IndentGuidesOverlay.prototype.getGuidesByLine.call(
				{ _bracketPairGuideOptions: guides, _context: { viewModel: view } }, first, Math.min(last + 1, rows), cursor);
			if (isShifted) { shifted++; continue; }
			const list = [];
			for (let row = first; row <= last; row++) {
				// `prepareRender`.
				for (const guide of found[row - first]) {
					const x = guide.column === -1 ? guide.visibleColumn - 1 : left(row, guide.column);
					if (column > 0 && x > column) { break; }
					const line = guide.horizontalLine;
					const isIndent = guide.className.startsWith('core-guide-indent');
					const kind = isIndent ? 0 : !line ? 1 : line.top ? 2 : 3;
					list.push(row - 1, kind, Number(/lvl-(\d+)/.exec(guide.className)[1]), Number(/indent-active/.test(guide.className)),
						x, line ? Math.max(0, left(row, line.endColumn) - x) : 1);
					total[kind] = (total[kind] ?? 0) + 1;
				}
			}
			made.asks.push([...spot(place), first - 1, last - first + 1, flags, list]);
		}
	});
	store.dispose();
	return made;
}

const out = [];
for (let seed = Number(firstSeed); seed < Number(firstSeed) + Number(count); seed++) { out.push(JSON.stringify(record(seed))); }
fs.writeFileSync(output, `${out.join('\n')}\n`);
console.log(`${out.length} texts, guides of each kind: ${JSON.stringify(total)}, ${shifted} questions left out`);
process.exit(0);
