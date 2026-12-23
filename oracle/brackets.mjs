// Writes `parity/recorded/brackets.jsonl`: what Monaco answers about the brackets of a text, in its own tests and in
// random sessions of edits, over two small languages made by chance, one inside of the other.
//
// Usage: node oracle/brackets.mjs VSCODE OUTPUT [SESSIONS] [FIRST_SEED]
//
// Each line of the output is one text: its languages already converted, the text, and its steps. A place is a byte of
// the text, and a bracket its start and its end. The steps are:
//   tokens    of each line: byte, kind and language of each token. Without it, the languages colour the text.
//   edit      where, how many bytes go, and what comes.
//   done      whether Monaco had the tokens of every line. Until then it reads the text without them.
//   match     `matchBracket`: the place, and the pair. `around`: `findEnclosingBrackets`.
//   previous  `findPrevBracket`: the place, and the bracket. `next`: `findNextBracket`.
//   up        `findMatchingBracketUp`: the text that closes, the place, and where the bracket starts.
//   unmatched `hasUnmatchedClosingBracketAfter`: the text that opens, the place, and 0 or 1.
//   marks     `getBracketsInRange`: the range, whether only the ones with colours, and for each one its place, its level,
//             the level among its equals, and whether nothing opens or closes it.
//   pairs     `getBracketPairsInRange`: the range, and for each pair both brackets, or -1, its end, and both levels.
//   guides    `getLinesBracketGuides`: the lines, the active place or -1, whether the others come, whether the active one
//             is marked, the ones across, and whether each kind has its colours. Then, for each guide: its line, its
//             visible column or -1, the byte where it starts or -1, the byte where one across ends or -1, the bytes that
//             say in which rows of a wrapped line it is or -1, its level, and whether it is across, at the top and active.
//   set       the selections that the editor gets, before it joins some. One is where it started and where its cursor is.
//   jump, select, inside, remove
//             the commands: the selections after, and what the last one leaves of the text.
//   show      `matchBrackets`: 1 near or 2 always, and both brackets of each pair and if the ruler has it.
import fs from 'node:fs';
import './page.mjs';
import { convert } from './convert.mjs';
import { difference, monaco, random as seeded } from './lib.mjs';

const [vscode, output, count = '300', firstSeed] = process.argv.slice(2);
// Of the seeds up to 32,000, one that notices what the first 300 do not: a bracket that closes a pair where the range of
// `getBracketsInRange` ends. It is added when no first seed is given.
const RARE = [1519];
const { createModelServices, instantiateTextModel } = await monaco(vscode, 'test/common/testTextModel.js');
const { createCodeEditorServices, instantiateTestCodeEditor } = await monaco(vscode, 'test/browser/testCodeEditor.js');
const { BracketMatchingController } = await monaco(vscode, 'contrib/bracketMatching/browser/bracketMatching.js');
const { BracketPairsTextModelPart } = await monaco(vscode, 'common/model/bracketPairsTextModelPart/bracketPairsImpl.js');
const { DisposableStore } = await monaco(vscode, '../base/common/lifecycle.js');
const { ILanguageConfigurationService } = await monaco(vscode, 'common/languages/languageConfigurationRegistry.js');
const { ILanguageService } = await monaco(vscode, 'common/languages/language.js');
const { TokenizationRegistry } = await monaco(vscode, 'common/languages.js');
const { TokenTheme } = await monaco(vscode, 'common/languages/supports/tokenization.js');
const { compile } = await monaco(vscode, 'standalone/common/monarch/monarchCompile.js');
const { MonarchTokenizer } = await monaco(vscode, 'standalone/common/monarch/monarchLexer.js');
const { Position } = await monaco(vscode, 'common/core/position.js');
const { Range } = await monaco(vscode, 'common/core/range.js');
const { Selection } = await monaco(vscode, 'common/core/selection.js');

const out = [], counts = {};
let stale = 0;

// What Monaco says, in bytes ---------------------------------------------------------------------

const bytes = text => Buffer.byteLength(text);
const byteOf = (model, line, column) => {
	let sum = 0;
	for (let each = 1; each < line; each++) { sum += bytes(model.getLineContent(each)) + model.getEOL().length; }
	return sum + bytes(model.getLineContent(line).slice(0, column - 1));
};
const place = (model, p) => byteOf(model, p.lineNumber, p.column);
const ends = (model, r) => [byteOf(model, r.startLineNumber, r.startColumn), byteOf(model, r.endLineNumber, r.endColumn)];
const sorted = pair => pair ? [...pair].sort(Range.compareRangesUsingStarts) : [];
const cursors = (model, list) => list.flatMap(x =>
	[byteOf(model, x.selectionStartLineNumber, x.selectionStartColumn), byteOf(model, x.positionLineNumber, x.positionColumn)]);

const read = {
	match: (m, p, found) => [place(m, p), sorted(found).flatMap(x => ends(m, x))],
	around: (m, p, found) => [place(m, p), sorted(found).flatMap(x => ends(m, x))],
	previous: (m, p, found) => [place(m, p), found ? ends(m, found.range) : []],
	next: (m, p, found) => [place(m, p), found ? ends(m, found.range) : []],
	up: (m, text, p, found) => [text, place(m, p), found ? [ends(m, found)[0]] : []],
	unmatched: (m, p, text, found) => [text, place(m, p), [Number(found)]],
	marks: (m, range, only, found) => [...ends(m, range), Number(only), found.flatMap(x =>
		[...ends(m, x.range), x.nestingLevel, x.nestingLevelOfEqualBracketType, Number(x.isInvalid)])],
	pairs: (m, range, found) => [...ends(m, range), found.flatMap(x => [...ends(m, x.openingBracketRange),
		...(x.closingBracketRange ? ends(m, x.closingBracketRange) : [-1, -1]), ends(m, x.range)[1], x.nestingLevel, x.nestingLevelOfEqualBracketType])],
	guides: (m, first, last, active, options, found) => [first - 1, last - 1, active ? place(m, active) : -1, Number(options.includeInactive),
		Number(options.highlightActive), options.horizontalGuides, Number(m.getOptions().bracketPairColorizationOptions.independentColorPoolPerBracketType),
		found.flatMap((guides, at) => guides.flatMap(x => {
			const byte = column => column === -1 ? -1 : byteOf(m, first + at, column);
			return [first - 1 + at, x.visibleColumn, byte(x.column), byte(x.horizontalLine?.endColumn ?? -1), byte(x.forWrappedLinesAfterColumn),
				byte(x.forWrappedLinesBeforeOrAtColumn), Number(/lvl-(\d+)/.exec(x.className)[1]), Number(!!x.horizontalLine),
				Number(!!x.horizontalLine?.top), Number(/ indent-active$/.test(x.className))];
		}))],
};
function add(record, name, ...given) {
	record.steps.push([name, ...read[name](...given)]);
	counts[name] = (counts[name] ?? 0) + 1;
}
const grammar = (name, language, conf) => {
	const { numbers, text } = convert({ name, language, conf });
	return { numbers, text: text.toString() };
};

// The tests of Monaco ----------------------------------------------------------------------------

// Each question that they ask to a model is a step, with the text and the tokens of then.
let test, asking = 0;
const records = new Map();
function recordOf(model) {
	const key = `${test} ${model.id} ${model.getVersionId()}`;
	const id = model.getLanguageId();
	const lines = Array.from({ length: model.getLineCount() }, (_, at) => model.tokenization.getLineTokens(at + 1));
	const names = [id];
	const tokens = lines.map((line, at) => Array.from({ length: line.getCount() }, (_, i) => {
		const language = line.getLanguageId(i);
		if (!names.includes(language)) { names.push(language); }
		return [bytes(model.getLineContent(at + 1).slice(0, line.getStartOffset(i))), line.getStandardTokenType(i), names.indexOf(language)];
	}).flat());
	const languages = names.map(x => grammar(x, { tokenizer: { root: [] } },
		model._languageConfigurationService.getLanguageConfiguration(x).underlyingConfig));
	const now = JSON.stringify([tokens, languages]);
	const last = records.get(key);
	if (last?.now === now) { return last.record; }
	const record = { title: test, languages, text: model.getValue(), steps: [['tokens', tokens]] };
	records.set(key, { now, record });
	out.push(record);
	return record;
}
const asked = { matchBracket: 'match', findEnclosingBrackets: 'around', findPrevBracket: 'previous', findNextBracket: 'next', findMatchingBracketUp: 'up',
	hasUnmatchedClosingBracketAfter: 'unmatched', getBracketsInRange: 'marks', getBracketPairsInRange: 'pairs' };
const real = {};
for (const [name, step] of Object.entries(asked)) {
	const run = real[name] = BracketPairsTextModelPart.prototype[name];
	BracketPairsTextModelPart.prototype[name] = function (...given) {
		asking++;
		const found = run.apply(this, given);
		asking--;
		if (test === undefined || asking > 0) { return found; }
		const model = this.textModel, isDone = model.tokenization.hasAccurateTokensForLine(model.getLineCount());
		const record = recordOf(model);
		record.steps.push(['done', Number(isDone)]);
		const list = typeof found?.toArray === 'function' ? found.toArray() : found;
		if (step === 'marks') { given = [given[0], given[1] ?? false]; }
		add(record, step, model, ...given.map(x => x && typeof x === 'object' && 'column' in x ? Position.lift(x) : x), list);
		return typeof found?.toArray === 'function' ? run.apply(this, given) : found;
	};
}
const commands = { jumpToBracket: () => 'jump', selectToBracket: brackets => brackets ? 'select' : 'inside', removeBrackets: () => 'remove' };
const doing = {};
function command(record, model, editor, name, run) {
	asking++;
	run();
	asking--;
	record.steps.push([name, cursors(model, editor.getSelections()), ...(name === 'remove' ? [model.getValue()] : [])]);
	counts[name] = (counts[name] ?? 0) + 1;
}
for (const [name, step] of Object.entries(commands)) {
	const run = doing[name] = BracketMatchingController.prototype[name];
	BracketMatchingController.prototype[name] = function (...given) {
		const model = this._editor.getModel();
		if (test === undefined) { return run.apply(this, given); }
		const record = recordOf(model);
		record.steps.push(['set', cursors(model, this._editor.getSelections())]);
		command(record, model, this._editor, step(...given), () => run.apply(this, given));
		if (step(...given) === 'remove') { records.clear(); }
	};
}

const tests = [];
let titles = [];
globalThis.suite = (name, body) => { titles.push(name); body(); titles.pop(); };
globalThis.test = (name, body) => tests.push([[...titles, name].join(': '), body]);
globalThis.setup = body => tests.push([undefined, body, titles.join(': ')]);
globalThis.teardown = globalThis.suiteSetup = globalThis.suiteTeardown = () => { };
for (const file of ['test/common/model/bracketPairColorizer/getBracketPairsInRange.test.js', 'test/common/model/textModelWithTokens.test.js',
	'contrib/bracketMatching/test/browser/bracketMatching.test.js']) {
	tests.length = 0;
	await monaco(vscode, file);
	for (const [title, body] of tests.filter(x => x[0])) {
		for (const [, before, of] of tests.filter(x => !x[0])) { if (title.startsWith(of)) { before(); } }
		test = title;
		records.clear();
		await body();
		test = undefined;
	}
}
const fromTests = Object.values(counts).reduce((sum, x) => sum + x, 0);

// By chance --------------------------------------------------------------------------------------

const pool = [['(', ')'], ['[', ']'], ['{', '}'], ['<', '>'], ['begin', 'end'], ['if', 'end if'], ['<x', 'x>'], ['«', '»'], ['[', ')'], ['Do', 'od'], ['((', '))'], ['{', 'end']];
const words = ['(', ')', '[', ']', '{', '}', '(', ')', '[', ']', '{', '}', '<', '>', 'begin', 'end', 'if', 'end if', 'If', '<x', 'x>', '«', '»', 'do', 'od', '((', '))', 'BEGIN ',
	'\n', '\n', '\n', ' ', ' ', '\t', '  ', '\n    ', '\n  ', 'x', 'word ', '"', '"', '/*', '*/', '//', '`', '<%', '%>', '漢', 'é'];
// So many that some are too deep, in one session of every 20. After an edit, Monaco uses again the parts of its tree that it
// made at another depth, so which ones are text depends on the edits before. In these sessions it reads the text from its
// start, as here (`docs/DIVERGENCES.md`).
const deep = [...words, ...['(', '[', '{', '([{'].map(x => x.repeat(40)), ...[')', ']', '}', '}])'].map(x => x.repeat(30))];
// The same rules in both, but the second goes back to the first.
const colouring = outside => ({
	tokenizer: {
		root: [
			[/"[^"]*"?/, 'string'], [/`[^`]*`?/, 'regexp'], [/\/\/.*$/, 'comment'], [/\/\*/, { token: 'comment', next: '@comment' }],
			...(outside ? [[/<%/, { token: '', next: '@inside', nextEmbedded: outside }]] : []), [/./, ''],
		],
		comment: [[/\*\//, { token: 'comment', next: '@pop' }], [/[^*]+/, 'comment'], [/\*/, 'comment']],
		inside: [[/%>/, { token: '', next: '@pop', nextEmbedded: '@pop' }]],
	},
});
const theme = { getColorTheme: () => ({ tokenTheme: TokenTheme.createFromRawTokenTheme([], []) }) };
const configuration = { getValue: () => 20000, onDidChangeConfiguration: () => ({ dispose() { } }) };

function session(seed) {
	const random = seeded(seed), pick = list => list[random(list.length)], store = new DisposableStore();
	const services = createCodeEditorServices(store), service = services.get(ILanguageService);
	const isDeep = seed % 20 === 0;
	const pairs = () => Array.from({ length: 1 + random(4) }, () => pick(random(3) ? pool.slice(0, 3) : pool));
	const languages = ['one', 'two'].map(id => {
		const conf = { brackets: pairs() };
		if (random(3) === 0) { conf.colorizedBracketPairs = pairs(); }
		const language = colouring(id === 'one' ? 'two' : undefined);
		store.add(service.registerLanguage({ id }));
		store.add(services.get(ILanguageConfigurationService).register(id, conf));
		store.add(TokenizationRegistry.register(id, new MonarchTokenizer(service, theme, id, compile(id, language), configuration)));
		return grammar(id, language, conf);
	});
	const made = most => Array.from({ length: random(most) }, () => pick(isDeep ? deep : words)).join('');
	const same = random(2) === 1, tabSize = 1 + random(8);
	const text = made(pick([10, 60, 200]));
	const model = store.add(instantiateTextModel(services, text, 'one',
		{ tabSize, bracketPairColorizationOptions: { enabled: true, independentColorPoolPerBracketType: same } }));
	const editor = store.add(instantiateTestCodeEditor(services, model, { matchBrackets: 'always' }));
	editor.hasWidgetFocus = () => true; // It shows none without it.
	const controller = store.add(editor.registerAndInstantiateContribution(BracketMatchingController.ID, BracketMatchingController));
	// `removeBrackets` would read what another cursor left with the old tokens in their new places. Here they are the
	// tokens of the text of then, which is what it reads when the cursors come one by one (`docs/DIVERGENCES.md`).
	const { pushUndoStop } = editor;
	editor.pushUndoStop = () => { model.tokenization.forceTokenization(model.getLineCount()); return pushUndoStop.call(editor); };
	const record = { title: `seed ${seed}`, languages, tab: tabSize, text: model.getValue(), steps: [] };
	const anywhere = () => model.validatePosition(model.getPositionAt(random(model.getValueLength() + 1)));
	const between = () => {
		const [a, b] = [random(model.getValueLength() + 1), random(3) ? random(30) : random(model.getValueLength() + 1)];
		return Range.fromPositions(...[a, Math.min(a + b, model.getValueLength())].map(x => model.validatePosition(model.getPositionAt(x))));
	};
	// Whether a model with this text, opened now, has other brackets.
	const isStale = () => {
		const fresh = instantiateTextModel(services, model.getValue(), 'one', { tabSize });
		fresh.tokenization.forceTokenization(fresh.getLineCount());
		const [now, then] = [model, fresh].map(x => JSON.stringify(read.marks(x, x.getFullModelRange(), false,
			x.bracketPairs.getBracketsInRange(x.getFullModelRange(), false).toArray())));
		fresh.dispose();
		return now !== then;
	};
	const turns = 1 + random(6);
	for (let turn = 0; turn < turns; turn++) {
		if (turn > 0) {
			const before = model.getValue(), from = between();
			model.applyEdits([{ range: random(2) ? from : Range.fromPositions(from.getStartPosition()), text: made(8) }]);
			record.steps.push(['edit', ...difference(before, model.getValue())]);
		}
		if (isDeep) { model.setValue(model.getValue()); }
		model.tokenization.forceTokenization(model.getLineCount());
		// Beside an edit, Monaco may also start to read in the middle of a bracket of two words, as `end if`, and find another
		// one there. These texts are opened again too (`docs/DIVERGENCES.md`), and counted.
		if (isStale()) {
			stale++;
			model.setValue(model.getValue());
			model.tokenization.forceTokenization(model.getLineCount());
		}
		if (model.tokenization.backgroundTokenizationState !== 2) { throw new Error('it still has lines to colour'); }
		const asks = model.bracketPairs;
		for (let each = 0; each < 4; each++) {
			// Beside a bracket, half of the times.
			const near = random(2) ? asks.findNextBracket(anywhere())?.range : undefined;
			const p = near ? (random(2) ? near.getStartPosition() : near.getEndPosition()) : anywhere();
			add(record, 'match', model, p, asks.matchBracket(p));
			add(record, 'around', model, p, asks.findEnclosingBrackets(p));
			add(record, 'previous', model, p, asks.findPrevBracket(p));
			add(record, 'next', model, p, asks.findNextBracket(p));
			const [open, close] = pick(pool);
			add(record, 'up', model, close.toLowerCase(), p, asks.findMatchingBracketUp(close.toLowerCase(), p));
			add(record, 'unmatched', model, p, open.toLowerCase(), asks.hasUnmatchedClosingBracketAfter(p, open.toLowerCase()));
		}
		for (let each = 0; each < 2; each++) {
			const range = between(), only = random(2) === 1;
			add(record, 'marks', model, range, only, asks.getBracketsInRange(range, only).toArray());
			add(record, 'pairs', model, range, asks.getBracketPairsInRange(range).toArray());
			const first = 1 + random(model.getLineCount()), last = Math.min(model.getLineCount(), first + random(12));
			const active = random(4) ? anywhere() : null;
			const options = { includeInactive: random(3) > 0, highlightActive: random(2) === 1, horizontalGuides: random(3) };
			add(record, 'guides', model, first, last, active, options, model.guides.getLinesBracketGuides(first, last, active, options));
		}
		const selections = Array.from({ length: isDeep ? 1 : 1 + random(3) }, () => Selection.fromPositions(anywhere(), random(2) ? undefined : anywhere()));
		// From one cursor, as the place of the last one added depends on how the edits before were made, and an `edit` only has
		// what they changed.
		editor.setSelection(selections[0]);
		editor.setSelections(selections);
		record.steps.push(['set', cursors(model, selections)]);
		const way = random(2) ? 'always' : 'near';
		controller._matchBrackets = way;
		controller._lastBracketsData = [];
		controller._recomputeBrackets();
		record.steps.push(['show', way === 'always' ? 2 : 1, controller._lastBracketsData.filter(x => x.brackets)
			.flatMap(x => [...sorted(x.brackets).flatMap(r => ends(model, r)), Number(x.options.overviewRuler !== null)])]);
		counts.show = (counts.show ?? 0) + 1;
		const what = pick([['jump', 'jumpToBracket'], ['select', 'selectToBracket', true], ['inside', 'selectToBracket', false], ['remove', 'removeBrackets']]);
		command(record, model, editor, what[0], () => doing[what[1]].call(controller, what[2]));
	}
	store.dispose();
	return record;
}
const seeds = Array.from({ length: Number(count) }, (_, index) => index + Number(firstSeed ?? 1));
if (firstSeed === undefined) { seeds.push(...RARE); }
for (const seed of seeds) { out.push(session(seed)); }
fs.writeFileSync(output, out.map(x => JSON.stringify(x)).join('\n') + '\n');
const sum = Object.values(counts).reduce((total, x) => total + x, 0);
console.log(`${out.length} texts, ${sum} answers, ${fromTests} of them of the tests of Monaco, ${stale} texts opened again:`, JSON.stringify(counts));
