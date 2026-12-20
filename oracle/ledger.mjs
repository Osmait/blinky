// Writes `parity/ledger.json`: every test, feature and option of Monaco, in which phase it is, and its state.
//
// Usage: node oracle/ledger.mjs VSCODE [--check]
//
// The tests about text take their state from what was recorded and played. The phase of everything else is the
// one of its folder. `tools/ledger/` checks the result in CI, where there is no Monaco.
import fs from 'node:fs';
import path from 'node:path';

const vscode = path.resolve(process.argv[2]);
const here = path.dirname(import.meta.dirname);
const source = path.join(vscode, 'src/vs');

// ---------------------------------------------------------------------------------------------- Phases

// The first one that matches. `app` is work of the app: painting, the browser, windows.
const folders = [
	[/^editor\/test\/common\/model\/editStack/, '1', 'own', 'How Monaco saves its undo. Ours is another structure, and the sessions compare what it does'],
	[/^editor\/test\/common\/core\/(characterClassifier|stringBuilder|testLineToken)/, '1', 'own', 'An inner piece of Monaco for JavaScript'],
	[/^editor\/test\/common\/(viewModel\/prefixSumComputer)/, '1', 'own', 'The sums are in the tree'],
	[/^editor\/test\/common\/core\/(range|textEdit|stringEdit|textLength|positionOffset|lineRange)/, '2b'],
	[/^editor\/test\/common\/core\/cursorColumns/, '2b'],
	[/^editor\/test\/common\/core\/lineTokens/, '2a'],
	[/^editor\/test\/common\/core/, '2b'],
	[/^platform\/undoRedo/, '5b'],
	[/^base\/test\/common\/(filters|fuzzyScorer)/, '5b'],
	[/^base\/test\/common\/diff/, '5a'],
	[/^editor\/test\/common\/model\/(intervalTree|modelDecorations|modelInjectedText|annotations)/, '3'],
	[/^editor\/test\/common\/model/, '4'],
	[/^editor\/test\/common\/(modes|languages)/, '2a'],
	[/^editor\/test\/common\/(diff|controller)|^editor\/test\/node\/diffing/, name => name.includes('controller') ? '2b' : '5a'],
	[/^editor\/test\/common\/services\/(semantic|findSection|unicode)/, '4'],
	[/^editor\/test\/common\/services/, 'app'],
	[/^editor\/test\/common\/(view|viewLayout|viewModel)/, '3'],
	[/^editor\/test\/browser\/(commands|controller)/, '2b'],
	[/^editor\/test\/browser\/(config|viewModel)/, '3'],
	[/^editor\/(test\/browser|standalone)/, 'app'],
];
const features = { // The table of section 6 of PLAN.md.
	'2b': ['anchorSelect', 'caretOperations', 'clipboard', 'comment', 'cursorUndo', 'dnd', 'editorState', 'inPlaceReplace',
		'indentation', 'insertFinalNewLine', 'lineSelection', 'linesOperations', 'linkedEditing', 'multicursor', 'snippet',
		'unusualLineTerminators', 'wordOperations', 'wordPartOperations'],
	'3': ['longLinesHelper'],
	'4': ['bracketMatching', 'colorPicker', 'folding', 'links', 'sectionHeaders', 'semanticTokens', 'smartSelect',
		'stickyScroll', 'tokenization', 'unicodeHighlighter', 'wordHighlighter'],
	'5a': ['find'],
	'5b': ['codeAction', 'codelens', 'documentSymbols', 'format', 'gotoError', 'gotoSymbol', 'inlayHints', 'inlineCompletions',
		'parameterHints', 'rename', 'suggest'],
};
const phaseOfFeature = name => Object.keys(features).find(phase => features[phase].includes(name)) ?? 'app';

// What a test about text asks for and phase 1 does not have.
const later = {
	rawContentChangedEvent: '3', mightContainRTL: '3', mightContainNonBasicASCII: '3', getWordAtPosition: '2b', 'language register': '2b',
	'language configure': '2b', 'language undefined': '2b', getOptions: '2b', updateOptions: '2b', normalizeIndentation: '2b',
	getLineFirstNonWhitespaceColumn: '2b', getLineLastNonWhitespaceColumn: '2b', isMultilineRegexSource: '5a',
};
const inner = ['_getInverseEditRanges', '_toSingleEditOperation', 'equal', 'getNearestChunk', 'getPieceContent', 'createSnapshot',
	'compressConsecutiveTextChanges', '_writeStringSize', '_writeString', 'read', '_hasListeners'];
const numbers = ['validatePosition', 'validateRange', 'getValueInRange', '_validateRangeRelaxedNoAllocations'];
const order = ['1', '2a', '2b', '3', '4', '5a', '5b', '5c', '6', '7', '8', '9'];

function stateOfText(test) {
	if (test.different?.includes('SearchData') || test.different?.includes('parseSearchRequest')) {
		return ['5a', 'pending', undefined];
	}
	if (test.different?.startsWith('not recorded')) {
		return ['1', 'different', 'Nobody hears about a change in the middle of it, so nobody can make another one there'];
	}
	if (test.different) { return ['1', 'different', 'Inside there is only \\n: docs/DIVERGENCES.md']; }
	const skips = test.steps.filter(([name]) => name === 'skip').map(([, what]) => what);
	const phases = skips.filter(what => later[what]).map(what => later[what]);
	let waits = false;
	for (const [name, , pattern, isRegex, matchCase] of test.steps) {
		if (!name.startsWith('find_')) { continue; }
		if (isRegex) { phases.push('5a'); } else if (!matchCase && /[a-z\u0080-\uffff]/i.test(pattern)) { waits = true; }
	}
	if (phases.length > 0) { return [phases.sort((a, b) => order.indexOf(b) - order.indexOf(a))[0], 'pending', undefined]; }
	if (waits) { return ['1', 'pending', 'It searches without looking at the case']; }
	const unknown = skips.find(what => !inner.includes(what) && !numbers.includes(what) && what !== 'a place inside a letter');
	if (unknown) { throw new Error(`nobody said what to do with ${unknown}`); }
	if (skips.includes('a place inside a letter')) { return ['1', 'different', 'Half a letter is not a place: docs/DIVERGENCES.md']; }
	if (skips.some(what => numbers.includes(what))) { return ['1', 'different', 'A place is a whole number here, and C has no NaN']; }
	const played = test.steps.filter(([name]) => !['skip', 'open', 'is', 'text'].includes(name)).length;
	if (played === 0) { return ['1', 'own', 'It looks inside of a structure of Monaco that does not exist here']; }
	return ['1', 'ported', undefined];
}

// ----------------------------------------------------------------------------------------------- Tests

const groups = new Map();
function add(file, name, [phase, state, why]) {
	const key = JSON.stringify([file, phase, state, why]);
	if (!groups.has(key)) { groups.set(key, { file, phase, state, why, names: [] }); }
	groups.get(key).names.push(name);
}

const recorded = fs.readFileSync(path.join(here, 'parity/recorded/text.jsonl'), 'utf8').trim().split('\n').map(x => JSON.parse(x));
const played = new Set();
for (const test of recorded) {
	const file = `editor/test/common/model/${test.file}.ts`;
	played.add(file);
	add(file, test.title, stateOfText(test));
}

function placeOf(file) {
	const feature = file.match(/^editor\/contrib\/(\w+)\//)?.[1];
	if (feature) { return placed(phaseOfFeature(feature)); }
	const found = folders.find(([pattern]) => pattern.test(file));
	if (!found) { throw new Error(`nobody said in which phase ${file} is`); }
	return placed(typeof found[1] === 'function' ? found[1](file) : found[1], found[2], found[3]);
}
const placed = (phase, state, why) => phase === 'app' ? ['-', 'app', undefined] : [phase, state ?? 'pending', why];

function* tests(folder) {
	for (const entry of fs.readdirSync(path.join(source, folder), { withFileTypes: true, recursive: true })) {
		if (entry.isFile() && entry.name.endsWith('.test.ts')) {
			yield path.relative(source, path.join(entry.parentPath, entry.name));
		}
	}
}
const files = [...tests('editor'), ...tests('platform/undoRedo'), 'base/test/common/filters.test.ts',
	'base/test/common/fuzzyScorer.test.ts', 'base/test/common/diff/diff.test.ts'].sort();
for (const file of files) {
	if (played.has(file)) { continue; }
	const text = fs.readFileSync(path.join(source, file), 'utf8');
	const place = placeOf(file);
	let made = 0;
	for (const [, name] of text.matchAll(/(?<![\w.])test(?:\.skip)?\(\s*(?:(?:'((?:[^'\\]|\\.)*)'|"((?:[^"\\]|\\.)*)"|`((?:[^`\\]|\\.)*)`)\s*,|(?=\w))/g)
		.map(m => [m, m[1] ?? m[2] ?? m[3]])) {
		if (name === undefined) { made++; } else { add(file, name, place); }
	}
	if (made > 0) { add(file, `(${made} more places that make tests with a name of their own)`, place); }
}

// -------------------------------------------------------------------------------- Features and options

const mine = [ // What phase 1 gives, with its tests here.
	['text buffer', 'src/text/document.h', 'document_test, edit_test, text_replay'],
	['line endings', 'src/text/source.h', 'source_test, edit_test, text_replay'],
	['positions and offsets', 'src/text/positions.h', 'positions_test, text_replay'],
	['undo and redo', 'src/text/edit.h', 'edit_test, text_replay'],
	['snapshots', 'src/text/snapshot.h', 'snapshot_test, text_replay'],
	['markers that follow the text', 'src/text/anchors.h', 'anchors_test, text_replay'],
	['search of a literal text', 'src/text/search.h', 'search_test, text_replay'],
	['graphemes', 'src/text/graphemes.h', 'grapheme_test, graphemes_test'],
].map(([name, where, checks]) => ({ name, phase: '1', state: name === 'graphemes' ? 'different' : 'ported', here: where, tests: checks,
	why: name === 'graphemes' ? 'UAX #29 whole: docs/DIVERGENCES.md' : undefined }));
const search = { name: 'search of a literal text without looking at the case', phase: '1', state: 'pending' };
const contrib = fs.readdirSync(path.join(source, 'editor/contrib')).sort().map(name => {
	const [phase, state] = placed(phaseOfFeature(name));
	return { name, phase, state };
});
const options = fs.readFileSync(path.join(source, 'editor/common/config/editorOptions.ts'), 'utf8')
	.match(/export const enum EditorOption \{([^}]*)\}/)[1].match(/\w+/g);

const ledger = {
	'//': 'Written by oracle/ledger.mjs. docs/PARITY.md says what each state means.',
	pin: 'efda38e70c05a91a89e6d8261990aa2463b935bd',
	closed: ['0'],
	features: [...mine, search, ...contrib],
	// The phase of each option is decided when phase 2a starts.
	options: options.map(name => ({ name, phase: '?', state: 'pending' })),
	tests: [...groups.values()],
};

// One row in each line, so that a change is easy to read.
const rows = list => list.map(row => `\t\t${JSON.stringify(row)}`).join(',\n');
const text = `{\n${Object.entries(ledger).map(([key, value]) => Array.isArray(value) && typeof value[0] === 'object'
	? `\t"${key}": [\n${rows(value)}\n\t]` : `\t"${key}": ${JSON.stringify(value)}`).join(',\n')}\n}\n`;
const output = path.join(here, 'parity/ledger.json');
if (process.argv[3] === '--check') {
	if (fs.readFileSync(output, 'utf8') !== text) { console.error('ledger: it is not what Monaco and the records say'); process.exit(1); }
} else { fs.writeFileSync(output, text); }
const count = {};
for (const { phase, state, names } of groups.values()) { count[`${phase} ${state}`] = (count[`${phase} ${state}`] ?? 0) + names.length; }
console.log(count, options.length, 'options', contrib.length, 'of contrib');
