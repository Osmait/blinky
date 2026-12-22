// Writes `parity/recorded/wrapping.jsonl`: where Monaco cuts long lines, for every line of its own tests and for lines
// made by chance, with other widths of letters, texts of hints in the middle, and each option.
//
// Usage: node oracle/wrapping.mjs VSCODE OUTPUT [LINES] [SEED]
//
// Each line of the output is one text. `hints` has the ones that are inside, in order: the byte where they are, their
// text, and their width or null. `cuts` has the end of each row, in bytes of UTF-8 of the text with its hints, and its
// visible width; it is null when Monaco says that the line has one row. A narrow letter has 3,700 units of width, which
// makes whole numbers of the widths of the tests.
import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';
import { monaco, random } from './lib.mjs';

const [vscode, output, count = '1500', seed = '1'] = process.argv.slice(2);
const NARROW = 3700;
const { MonospaceLineBreaksComputerFactory: Factory } = await monaco(vscode, 'common/viewModel/monospaceLineBreaksComputer.js');
const { LineInjectedText } = await monaco(vscode, 'common/textModelEvents.js');
const { EditorOptions } = await monaco(vscode, 'common/config/editorOptions.js');

const bytes = (text, units) => Buffer.byteLength(text.slice(0, units));
const lines = [];

// What the tests ask is recorded as they ask it, with the answer that they check.
let marks = null;
const create = Factory.prototype.createLineBreaksComputer;
Factory.prototype.createLineBreaksComputer = function (context, font, tab, column, indent, wordBreak, escapes, two) {
	const computer = create.call(this, context, font, tab, column, indent, wordBreak, escapes, two);
	const finalize = computer.finalize;
	computer.finalize = () => {
		const answer = finalize.call(computer);
		const text = context.getLineContent(1);
		const injected = context.getLineInjectedText(1) ?? [];
		const joined = LineInjectedText.applyInjectedText(text, injected);
		const narrow = font.typicalHalfwidthCharacterWidth;
		const units = columns => Math.round(columns * NARROW);
		const data = answer[0];
		lines.push({
			before: marks[0], after: marks[1], text, tab, column, indent, keep: wordBreak === 'keepAll', escapes,
			wide: units(font.typicalFullwidthCharacterWidth / narrow), two,
			hints: injected.map(x => [bytes(text, x.column - 1), x.options.content,
				x.options.widthInEm === undefined ? null : units(x.options.widthInEm * font.fontSize / narrow)]),
			cuts: data && data.breakOffsets.map((x, i) => [bytes(joined, x), units(data.breakOffsetsVisibleColumn[i] ?? 0)]),
			start: data ? data.wrappedTextIndentLength : 0,
		});
		return answer;
	};
	return computer;
};

// The constructor keeps no text, so the classes of the letters say which ones they were.
const classes = factory => {
	const found = [[], []];
	const { classifier } = factory;
	for (let code = 0; code < 256; code++) {
		const kind = classifier.get(code);
		if (kind === 1 || kind === 2) { found[kind - 1].push(code); }
	}
	for (const [code, kind] of classifier._map) { if (kind === 1 || kind === 2) { found[kind - 1].push(code); } }
	return found.map(codes => String.fromCharCode(...codes));
};
const recorded = Factory.prototype.createLineBreaksComputer;
Factory.prototype.createLineBreaksComputer = function (...options) {
	marks = classes(this);
	return recorded.apply(this, options);
};

globalThis.suite = (_, run) => run();
globalThis.test = (_, run) => run();
globalThis.setup = globalThis.teardown = () => { };
await import(pathToFileURL(path.resolve(vscode, 'out/vs/editor/test/common/viewModel/monospaceLineBreaksComputer.test.js')).href);
const tested = lines.length;

const next = random(Number(seed));
const pick = list => list[next(list.length)];
const factories = [
	new Factory(EditorOptions.wordWrapBreakBeforeCharacters.defaultValue, EditorOptions.wordWrapBreakAfterCharacters.defaultValue),
	new Factory('(+安', '\t). 。'),
	new Factory('', ''),
];
const pieces = ['a', 'b', 'word', 'x1', ' ', ' ', '  ', '\t', '(', ')', '.', ',', '+', '"', '\\n', '\\\\n', '\\', 'n', '安', 'あ', '。', 'ー', '「', '」', 'Ａ', '한', '🎈',
	'𐌀', 'e\u0301', 'ñ', '\u0001', '¢', '\u200b', '\u3000'];
const some = most => { let text = ''; for (let size = next(most); size > 0; size--) { text += pick(pieces); } return text; };
for (let index = 0; index < Number(count); index++) {
	const text = pick(['', '', '\t', '    ', '  \t ']) + some(30);
	const injected = [];
	if (next(3) === 0) {
		const places = Array.from({ length: 1 + next(4) }, () => next(text.length + 1)).sort((a, b) => a - b)
			.filter(at => !/[\udc00-\udfff]/.test(text[at] ?? ''));
		for (const [order, at] of places.entries()) {
			const content = pick(['', 'hint', 'a b', '\xa0', '(', '安', '\t', ' ', ': string ', '🎈']);
			const widthInEm = content === '' || next(3) === 0 ? pick([0.25, 0.5, 0.75, 1, 1.5, 4]) : undefined;
			injected.push(new LineInjectedText(0, 1, at + 1, { content, ...(widthInEm === undefined ? {} : { widthInEm }) }, order));
		}
	}
	const ratio = pick([1, 1.25, 1.5, 2, 2, 2, 3]);
	const font = { typicalHalfwidthCharacterWidth: 8, typicalFullwidthCharacterWidth: 8 * ratio, fontSize: 16 };
	const context = { getLineContent: () => text, getLineInjectedText: () => injected.length ? injected : null };
	const computer = pick(factories).createLineBreaksComputer(context, font, 1 + next(8), pick([1, 2, 3, 5, 8, 10, 13, 20, 40]), next(4),
		pick(['normal', 'normal', 'keepAll']), next(3) === 0, next(3) === 0);
	computer.addRequest(1, null);
	computer.finalize();
}
fs.writeFileSync(output, lines.map(x => JSON.stringify(x)).join('\n') + '\n');
console.log(`${tested} lines of the tests and ${lines.length - tested} more`);
