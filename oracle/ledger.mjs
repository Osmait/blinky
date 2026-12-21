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
	[/^editor\/test\/common\/core\/lineTokens/, '2a', 'own', 'The tokens of a line are a plain list here'],
	[/^editor\/test\/common\/core/, '2b'],
	[/^platform\/undoRedo/, '5b'],
	[/^base\/test\/common\/(filters|fuzzyScorer)/, '5b'],
	[/^base\/test\/common\/diff/, '5a'],
	[/^editor\/test\/common\/model\/(intervalTree|modelDecorations|modelInjectedText|annotations)/, '3'],
	[/^editor\/test\/common\/model/, '4'],
	[/^editor\/test\/common\/modes\/supports\/(onEnter|characterPair)/, '2a', 'ported'],
	[/^editor\/test\/common\/modes\/supports\/tokenization|^editor\/test\/common\/modes\/textToHtml/, 'app'], // Themes, and HTML.
	[/^editor\/test\/common\/modes\/languageSelector/, '5c'],
	[/^editor\/test\/common\/(modes\/linkComputer|languages\/defaultDocumentColors)/, '4'],
	[/^editor\/test\/common\/(modes|languages)/, '2b'], // What typing asks of a language.
	[/^editor\/standalone\/test\/browser\/monarch/, '2a', 'ported'],
	[/^editor\/test\/common\/(diff|controller)|^editor\/test\/node\/diffing/, name => name.includes('controller') ? '2b' : '5a'],
	[/^editor\/test\/common\/services\/(semantic|findSection|unicode)/, '4'],
	[/^editor\/test\/common\/services/, 'app'],
	[/^editor\/test\/common\/(view|viewLayout|viewModel)/, '3'],
	// The textarea, the clipboard and the mouse of the browser turn keys into commands, which is work of the app (D21).
	[/^editor\/test\/browser\/controller\/(textAreaState|textAreaInput|clipboardUtils|mouseTarget|nativeEditContextUtils)/, 'app'],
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
	for (const [name, , , isRegex] of test.steps) {
		if (name.startsWith('find_') && isRegex) { phases.push('5a'); }
	}
	if (phases.length > 0) { return [phases.sort((a, b) => order.indexOf(b) - order.indexOf(a))[0], 'pending', undefined]; }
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

// What `tests/parity/cursor_replay.c` did with each recorded test of cursors: `played`, or why it did not play it. It
// checks that this file is what it plays.
const cursorStates = new Map();
for (const line of fs.readFileSync(path.join(here, 'parity/recorded/cursor-states.tsv'), 'utf8').trim().split('\n')) {
	const [base, title, state] = line.split('\t');
	if (base.startsWith('own:')) { continue; }
	if (!cursorStates.has(base)) { cursorStates.set(base, []); }
	cursorStates.get(base).push({ title, state });
}
// What waits for the view of phase 3: wrapping, folds and the lines that are seen.
const viewReasons = /^(cursorMove to viewPort\w+|editor option (wordWrap|wrappingIndent)|skip setHiddenAreas)$/;

// A recorded test has the title of its suites before its name. Undefined if it was not recorded.
function stateOfCursor(file, name, isTemplate) {
	const recorded = cursorStates.get(path.basename(file, '.ts'));
	// A name of a template literal: each `${...}` is any text.
	const pattern = isTemplate && name.includes('${')
		? new RegExp(`(^| )${name.split(/\$\{[^}]*\}/).map(part => part.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')).join('.*')}$`)
		: undefined;
	const mine = recorded?.filter(({ title }) => title === name || title.endsWith(` ${name}`) || pattern?.test(title)) ?? [];
	if (mine.length === 0) { return undefined; }
	const reasons = mine.map(({ state }) => state).filter(state => state !== 'played');
	if (reasons.length === 0) { return ['2b', 'ported', undefined]; }
	if (reasons.includes('editor option wordSegmenterLocales')) {
		return ['2b', 'different', 'Words of languages without spaces: docs/DIVERGENCES.md'];
	}
	if (reasons.every(reason => viewReasons.test(reason))) { return ['3', 'pending', undefined]; }
	if (reasons.every(reason => reason.endsWith('(5a)'))) { return ['5a', 'pending', undefined]; }
	return ['2b', 'pending', undefined];
}

// Tests that ask classes of Monaco directly, which the recorder cannot play: written by hand here.
const byHand = {
	'editor/contrib/linkedEditing/test/browser/linkedEditing.test.ts': 'By hand in tests/edit/links_test.c',
	'editor/contrib/indentation/test/browser/indentationLineProcessor.test.ts': 'By hand in tests/edit/indent_test.c',
	// `snippets.mjs` records every template that these ones parse. The six that parse none are by hand.
	'editor/contrib/snippet/test/browser/snippetParser.test.ts': 'snippet_replay, and by hand in tests/edit/snippet_*_test.c',
	// The workspace and the name of a file inside it come from the app, which gives them ready.
	'editor/contrib/snippet/test/browser/snippetVariables.test.ts':
		'snippet_variables_replay, and by hand in tests/edit/snippet_variables_test.c and path_name_test.c',
};

// One test that is not as the others of its file.
const byName = {
	'snippets, nested sessions': ['2b', 'different', 'An editor has one session: docs/DIVERGENCES.md'],
	'snippets, next does not throw when placeholder decorations are missing':
		['2b', 'own', 'Only the session removes the anchors of its places'],
};

function placeOf(file, name) {
	if (byName[name]) { return byName[name]; }
	if (byHand[file]) { return ['2b', 'ported', byHand[file]]; }
	// The pairs are from 2a, and typing decides with them.
	if (file.endsWith('supports/characterPair.test.ts') && name.startsWith('shouldAutoClosePair')) { return placed('2b'); }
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
// A test that Monaco left in a comment.
const isComment = (text, at) => /^\s*\/\//.test(text.slice(text.lastIndexOf('\n', at) + 1, at));
const files = [...tests('editor'), ...tests('platform/undoRedo'), 'base/test/common/filters.test.ts',
	'base/test/common/fuzzyScorer.test.ts', 'base/test/common/diff/diff.test.ts'].sort();
for (const file of files) {
	if (played.has(file)) { continue; }
	const text = fs.readFileSync(path.join(source, file), 'utf8');
	let made = 0;
	for (const [, name, isSkipped, isTemplate] of text.matchAll(/(?<![\w.])test(\.skip)?\(\s*(?:(?:'((?:[^'\\]|\\.)*)'|"((?:[^"\\]|\\.)*)"|`((?:[^`\\]|\\.)*)`)\s*,|(?=\w))/g)
		.map(m => [m, (m[2] ?? m[3] ?? m[4])?.replace(/\\(['"`\\])/g, '$1'), m[1] !== undefined || isComment(text, m.index), m[4] !== undefined])) {
		if (name === undefined) { made++; continue; }
		// Monaco does not run it either: a row of its own, neither ported nor pending (the owner, 2026-12-21).
		const [phase] = placeOf(file, name);
		add(file, name, isSkipped && phase !== '-' ? [phase, 'skipped', 'Monaco does not run it'] : stateOfCursor(file, name, isTemplate) ?? placeOf(file, name));
	}
	if (made > 0) { add(file, `(${made} more places that make tests with a name of their own)`, placeOf(file, '')); }
}

// -------------------------------------------------------------------------------- Features and options

const mine = [ // What is here and is not a folder of `contrib`, with its tests.
	['text buffer', 'src/text/document.h', 'document_test, edit_test, text_replay'],
	['line endings', 'src/text/source.h', 'source_test, edit_test, text_replay'],
	['positions and offsets', 'src/text/positions.h', 'positions_test, text_replay'],
	['undo and redo', 'src/text/edit.h', 'edit_test, text_replay'],
	['snapshots', 'src/text/snapshot.h', 'snapshot_test, text_replay'],
	['markers that follow the text', 'src/text/anchors.h', 'anchors_test, text_replay'],
	['search of a literal text', 'src/text/search.h', 'search_test, text_replay'],
	['graphemes', 'src/text/graphemes.h', 'grapheme_test, graphemes_test'],
	['regular expressions of the languages', 'src/rules/pattern_match.h', 'pattern_parse_test, pattern_match_test, pattern_fuzz', '2a'],
	['Monarch', 'src/rules/lexer_line.h', 'lexer_line_test, monarch_replay, hostile_test, lexer_fuzz', '2a'],
	['the languages of monaco-editor', 'grammars/', 'grammar_test, lexer_line_test', '2a'],
	['words, indentation, Enter and pairs of each language', 'src/rules/language.h', 'language_test', '2a'],
].map(([name, where, checks, phase = '1']) => ({ name, phase, state: name === 'graphemes' ? 'different' : 'ported', here: where, tests: checks,
	why: name === 'graphemes' ? 'UAX #29 whole: docs/DIVERGENCES.md' : undefined }));
// The folders of `contrib` and the options that are here, with where they are and what checks them.
const done = {
	anchorSelect: ['src/edit/mark.h', 'mark_test, cursor_replay'],
	caretOperations: ['src/edit/lines.h', 'lines_test, cursor_replay'],
	clipboard: ['src/edit/paste.h', 'paste_test, cursor_replay'],
	comment: ['src/edit/comments.h', 'comments_test, cursor_replay'],
	cursorUndo: ['src/edit/cursor_undo.h', 'cursor_undo_test, cursor_replay'],
	dnd: ['src/edit/drop.h', 'drop_test, cursor_replay'],
	inPlaceReplace: ['src/edit/value.h', 'value_test, next_value_test, cursor_replay'],
	indentation: ['src/edit/indentation.h', 'indentation_test, indent_test, cursor_replay'],
	insertFinalNewLine: ['src/edit/trim.h', 'trim_test, cursor_replay'],
	lineSelection: ['src/edit/moves.h', 'moves_test, cursor_replay'],
	linesOperations: ['src/edit/lines.h', 'lines_test, trim_test, cases_test, cursor_replay'],
	linkedEditing: ['src/edit/links.h', 'links_test'],
	multicursor: ['src/edit/occurrences.h', 'occurrences_test, cursor_replay'],
	snippet: ['src/edit/snippets.h', 'snippets_test, snippet_*_test, snippet_replay, cursor_replay'],
	unusualLineTerminators: ['src/edit/trim.h', 'breaks_test, trim_test, cursor_replay'],
	wordOperations: ['src/edit/words.h', 'words_test, cursor_replay'],
	wordPartOperations: ['src/edit/words.h', 'words_test, cursor_replay'],
};
const contrib = fs.readdirSync(path.join(source, 'editor/contrib')).sort().map(name => {
	const [phase, state] = placed(phaseOfFeature(name));
	if (!done[name]) { return { name, phase, state }; }
	return { name, phase, state: 'ported', here: done[name][0], tests: done[name][1] };
});
const options = fs.readFileSync(path.join(source, 'editor/common/config/editorOptions.ts'), 'utf8')
	.match(/export const enum EditorOption \{([^}]*)\}/)[1].replace(/\/\/.*/g, '').match(/\w+/g);
// What an option changes in the core. The others only change how the app paints, or when it asks.
const phaseOfOption = {
	'2b': ['autoClosingBrackets', 'autoClosingComments', 'autoClosingDelete', 'autoClosingOvertype', 'autoClosingQuotes', 'autoIndent',
		'autoIndentOnPaste', 'autoIndentOnPasteWithinString', 'autoSurround', 'columnSelection', 'comments',
		'dragAndDrop', 'emptySelectionClipboard', 'linkedEditing', 'multiCursorLimit', 'multiCursorMergeOverlapping', 'multiCursorPaste',
		'overtypeOnPaste', 'readOnly', 'selectedTextMatchMode', 'stickyTabStops', 'trimWhitespaceOnDelete', 'unusualLineTerminators',
		'useTabStops', 'wordSegmenterLocales', 'wordSeparators'],
	'3': ['accessibilityPageSize', 'allowVariableLineHeights', 'cursorSurroundingLines', 'cursorSurroundingLinesStyle',
		'effectiveFullwidthCharacterWidth', 'fullwidthCharacterWidth', 'lineHeight', 'lineNumbers', 'padding', 'renderControlCharacters',
		'renderFinalNewline', 'renderWhitespace', 'revealHorizontalRightPadding', 'scrollBeyondLastColumn', 'scrollBeyondLastLine',
		'stopRenderingLineAfter', 'wordBreak', 'wordWrap', 'wordWrapBreakAfterCharacters', 'wordWrapBreakBeforeCharacters', 'wordWrapColumn',
		'wordWrapOverride1', 'wordWrapOverride2', 'wrapOnEscapedLineFeeds', 'wrappingIndent', 'wrappingInfo', 'wrappingStrategy'],
	'4': ['bracketPairColorization', 'colorDecorators', 'colorDecoratorsLimit', 'defaultColorDecorators', 'doubleClickSelectsBlock', 'folding', 'foldingImportsByDefault',
		'foldingMaximumRegions', 'foldingStrategy', 'guides', 'links', 'matchBrackets', 'occurrencesHighlight', 'selectionHighlight',
		'selectionHighlightMaxLength', 'selectionHighlightMultiline', 'smartSelect', 'stickyScroll', 'unicodeHighlighting'],
	'5a': ['find'],
	'5b': ['acceptSuggestionOnCommitCharacter', 'acceptSuggestionOnEnter', 'codeLens', 'formatOnPaste', 'formatOnType', 'gotoLocation',
		'inlayHints', 'inlineSuggest', 'lightbulb', 'occurrencesHighlightFromAllProviders', 'parameterHints', 'quickSuggestions', 'renameOnType',
		'snippetSuggestions', 'suggest', 'suggestOnTriggerCharacters', 'suggestSelection', 'tabCompletion'],
};
// Every option of 2b is a setting of the editor, or something that the app decides to call.
const optionDifferent = { wordSegmenterLocales: 'Words of languages without spaces: docs/DIVERGENCES.md' };
const unknownOption = Object.values(phaseOfOption).flat().find(name => !options.includes(name));
if (unknownOption) { throw new Error(`Monaco has no option ${unknownOption}`); }

const ledger = {
	'//': 'Written by oracle/ledger.mjs. docs/PARITY.md says what each state means.',
	pin: 'efda38e70c05a91a89e6d8261990aa2463b935bd',
	closed: ['0', '2a'],
	features: [...mine, ...contrib],
	options: options.map(name => {
		const [phase, state] = placed(Object.keys(phaseOfOption).find(each => phaseOfOption[each].includes(name)) ?? 'app');
		if (optionDifferent[name]) { return { name, phase, state: 'different', why: optionDifferent[name] }; }
		if (phase !== '2b') { return { name, phase, state }; }
		return { name, phase, state: 'ported', here: 'include/blinky.h', tests: 'api_editor_test, cursor_replay' };
	}),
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
