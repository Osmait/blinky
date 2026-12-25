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
	[/^editor\/test\/browser\/view\/viewController/, '4'], // What a double click selects.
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
	getLineFirstNonWhitespaceColumn: '2b', getLineLastNonWhitespaceColumn: '2b',
};
const inner = ['_getInverseEditRanges', '_toSingleEditOperation', 'equal', 'getNearestChunk', 'getPieceContent', 'createSnapshot',
	'compressConsecutiveTextChanges', '_writeStringSize', '_writeString', 'read', '_hasListeners'];
const numbers = ['validatePosition', 'validateRange', 'getValueInRange', '_validateRangeRelaxedNoAllocations'];
const order = ['1', '2a', '2b', '3', '4', '5a', '5b', '5c', '6', '7', '8', '9'];

function stateOfText(test) {
	if (test.different?.includes('SearchData') && test.file.includes('pieceTree')) {
		return ['5a', 'own', 'It searches inside of a structure of Monaco. Here any search goes over pieces: find_replay, find_fuzz'];
	}
	if (test.different?.includes('SearchData') || test.different?.includes('parseSearchRequest')) {
		return ['5a', 'own', 'It looks at an object of JavaScript. Here compiling a pattern decides the same: find_test'];
	}
	if (test.different?.startsWith('not recorded')) {
		return ['1', 'different', 'Nobody hears about a change in the middle of it, so nobody can make another one there'];
	}
	if (test.different) { return ['1', 'different', 'Inside there is only \\n: docs/DIVERGENCES.md']; }
	const skips = test.steps.filter(([name]) => name === 'skip').map(([, what]) => what);
	const phases = skips.filter(what => later[what]).map(what => later[what]);
	let searches = false;
	for (const [name, , , isRegex] of test.steps) {
		if ((name.startsWith('find_') && isRegex) || name === 'multiline') { searches = true; }
	}
	if (phases.length > 0) { return [phases.sort((a, b) => order.indexOf(b) - order.indexOf(a))[0], 'pending', undefined]; }
	const unknown = skips.find(what => !inner.includes(what) && !numbers.includes(what) && what !== 'a place inside a letter');
	if (unknown) { throw new Error(`nobody said what to do with ${unknown}`); }
	if (skips.includes('a place inside a letter')) { return ['1', 'different', 'Half a letter is not a place: docs/DIVERGENCES.md']; }
	if (skips.some(what => numbers.includes(what))) { return ['1', 'different', 'A place is a whole number here, and C has no NaN']; }
	const played = test.steps.filter(([name]) => !['skip', 'open', 'is', 'text'].includes(name)).length;
	if (played === 0) { return ['1', 'own', 'It looks inside of a structure of Monaco that does not exist here']; }
	return [searches ? '5a' : '1', 'ported', undefined];
}

// ----------------------------------------------------------------------------------------------- Tests

const groups = new Map();
function add(file, name, [phase, state, why]) {
	const key = JSON.stringify([file, phase, state, why]);
	if (!groups.has(key)) { groups.set(key, { file, phase, state, why, names: [] }); }
	groups.get(key).names.push(name);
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
// A recorded test has the title of its suites before its name. Undefined if it was not recorded.
function stateOfCursor(file, name, isTemplate) {
	const recorded = cursorStates.get(path.basename(file, '.ts'));
	// A name of a template literal: each `${...}` is any text.
	const pattern = isTemplate && name.includes('${')
		? new RegExp(`(^| )${name.split(/\$\{[^}]*\}/).map(part => part.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')).join('.*')}$`)
		: undefined;
	const mine = recorded?.filter(({ title }) => title === name || title.endsWith(` ${name}`) || pattern?.test(title)) ?? [];
	mine.forEach(test => { test.isNamed = true; });
	return stateOfPlayed(mine);
}

function stateOfPlayed(mine) {
	if (mine.length === 0) { return undefined; }
	const reasons = mine.map(({ state }) => state).filter(state => !state.startsWith('played'));
	// The ones with wrapping, folds, hints or a screen came with the view of phase 3.
	const isByRows = mine.some(({ state }) => state === 'played by rows');
	if (reasons.length === 0) { return [isByRows ? '3' : '2b', 'ported', undefined]; }
	if (reasons.includes('editor option wordSegmenterLocales')) {
		return ['2b', 'different', 'Words of languages without spaces: docs/DIVERGENCES.md'];
	}
	if (reasons.every(reason => reason.endsWith('(5a)'))) { return ['5a', 'pending', undefined]; }
	return ['2b', 'pending', undefined];
}

// Tests that ask classes of Monaco directly, which the recorder cannot play: written by hand here.
const byHand = {
	'editor/contrib/linkedEditing/test/browser/linkedEditing.test.ts': 'By hand in tests/edit/links_test.c',
	'editor/test/browser/commands/trimTrailingWhitespaceCommand.test.ts': 'By hand in tests/edit/trim_test.c',
	'editor/test/common/core/positionOffsetTransformer.test.ts': 'By hand in tests/text/positions_test.c',
	'editor/test/common/core/textLength.test.ts': 'By hand in tests/text/positions_test.c',
	'editor/test/common/controller/cursorAtomicMoveOperations.test.ts': 'By hand in tests/edit/moves_test.c',
	'editor/test/common/modes/supports/electricCharacter.test.ts': 'By hand in tests/edit/tokens_test.c',
	'editor/contrib/indentation/test/browser/indentationLineProcessor.test.ts': 'By hand in tests/edit/indent_test.c',
	// `snippets.mjs` records every template that these ones parse. The six that parse none are by hand.
	'editor/contrib/snippet/test/browser/snippetParser.test.ts': 'snippet_replay, and by hand in tests/edit/snippet_*_test.c',
	// The workspace and the name of a file inside it come from the app, which gives them ready.
	'editor/contrib/snippet/test/browser/snippetVariables.test.ts':
		'snippet_variables_replay, and by hand in tests/edit/snippet_variables_test.c and path_name_test.c',
};

// Tests that are not as the others of their file: the end of its path, a pattern for the names, and where they are.
const edits = 'Edits are a list with places here, and not a class: the document applies them and undo gives back the text';
const followed = 'No edit is joined to another one: everything follows each change of the document (D15)';
const state = 'The app compares the version of the document and the selections, which it can ask for, and the scroll is its own';
const listener = 'Nobody hears about a change in the middle of it, so nobody can make another one there';
const changes = 'Nobody hears about a change: the projection reads the edits of the document, and its model checks the rows after them';
const letters = 'Nobody keeps what letters a text may have: each row is read when it is cut';
const brackets = 'brackets_replay, with parity/recorded/brackets.jsonl';
const byName = [
	['editorState.test.ts', /./, '2b', 'own', state],
	['snippetSession.test.ts', /^snippets, nested sessions$/, '2b', 'different', 'An editor has one session: docs/DIVERGENCES.md'],
	['snippetSession.test.ts', /^snippets, next does not throw when placeholder decorations are missing$/, '2b', 'own',
		'Only the session removes the anchors of its places'],
	['model/textModel.test.ts', /[Ii]ndent/, '2b', 'ported',
		'guess_test, and by hand in tests/edit/indent_test.c and tests/api/editor_test.c'],
	['model/textModel.test.ts', /getLine(First|Last)NonWhitespaceColumn/, '2b', 'ported', 'By hand in tests/edit/moves_test.c'],
	['model/model.test.ts', / Words /, '2b', 'ported', 'By hand in tests/edit/word_at_test.c'],
	['controller/cursor.test.ts', /^issue #(46208|44805)/, '2b', 'ported', 'By hand in tests/edit/editor_test.c'],
	['controller/cursor.test.ts', /^issue #6862/, '2b', 'ported', 'By hand in tests/edit/indent_test.c'],
	['controller/cursor.test.ts', /^issue #(78975|315131)/, '2b', 'ported', 'By hand in tests/edit/snippets_test.c'],
	['controller/cursor.test.ts', /^(.*)issue #(3071|338693|205598)/, '2b', 'different', listener],
	['lineCommentCommand.test.ts', /^_(analyzeLines|normalizeInsertionPoint)$/, '2b', 'ported', 'By hand in tests/edit/comments_test.c'],
	['modes/languageConfiguration.test.ts', /notIn/, '2b', 'ported', 'By hand in tests/edit/tokens_test.c'],
	['modes/languageConfiguration.test.ts', /^language configurations priorities$/, '2b', 'own',
		'A language has one configuration here, the one of its grammar'],
	['supports/characterPair.test.ts', /^shouldAutoClosePair/, '2b', 'ported', 'By hand in tests/edit/tokens_test.c'],
	['supports/richEditBrackets.test.ts', /./, '2b', 'own', 'Brackets are found without regular expressions: brackets_test has a model of them'],
	['core/range.test.ts', /./, '2b', 'own', 'A range is two offsets here, and a selection two places'],
	['core/lineRange.test.ts', /./, '5a', 'own', 'Lines are two numbers, and a set of them has a bit for each line: diff_moves_test'],
	['find/test/browser/findModel.test.ts', /./, '5a', 'ported', 'finding_replay, with parity/recorded/finding.jsonl'],
	['find/test/browser/find.test.ts', /^large match sets/, '5a', 'own', 'All the matches have one look, however many there are: api_finding_test'],
	['find/test/browser/find.test.ts', /./, '5a', 'ported', 'By hand in tests/features/finding_seed_test.c'],
	// The box, the clipboard of the system and what is remembered from one day to another are of the app.
	['find/test/browser/findController.test.ts', /clipboard|closeOnResult|#41027|#151311|^(matchCase|wholeWord|toggling options is saved)$/, 'app'],
	['find/test/browser/findController.test.ts', /./, '5a', 'ported', 'By hand in tests/api/finding_test.c and tests/features/finding_seed_test.c'],
	['find/test/browser/replacePattern.test.ts', /./, '5a', 'ported', 'By hand in tests/features/replace_test.c, and replace_replay'],
	['diff/diffComputer.test.ts', /./, '5a', 'different',
		'The algorithm before the one of now. The owner left it out on December 22, 2026: docs/DIVERGENCES.md'],
	['base/test/common/diff/diff.test.ts', /predicate/, '5b', 'own', 'Nobody is called: a number of steps says when to stop'],
	['base/test/common/diff/diff.test.ts', /./, '5b', 'ported', 'letters_replay, with parity/recorded/letters.jsonl, and by hand in tests/features/letter_diff_test.c'],
	['outlineModel.test.ts', /updateMarker/, '5b', 'ported', 'By hand in tests/features/outline_test.c, which has a model'],
	['outlineModel.test.ts', /^OutlineModel#create/, 'app'], // The app asks its servers, and keeps what they say.
	// The app has its timers and asks its servers, and its own keys.
	['codeActionModel.test.ts', /./, 'app'],
	['codeActionKeybindingResolver.test.ts', /./, 'app'],
	['codeAction.test.ts', /forward requested scope/, 'app'],
	['codeAction.test.ts', /./, '5b', 'ported', 'By hand in tests/features/actions_test.c'],
	['referencesModel.test.ts', /./, '5b', 'ported', 'By hand in tests/features/references_test.c'],
	['parameterHintsModel.test.ts', /multiple providers/, 'app'], // The app asks its servers and chooses.
	['parameterHintsModel.test.ts', /./, '5b', 'ported', 'By hand in tests/features/signatures_test.c'],
	['undoRedoService.test.ts', /^(simple single|multi) resource/, '5b', 'ported', 'By hand in tests/api/document_test.c'],
	['undoRedoService.test.ts', /./, '5b', 'own', 'Each text has its own undo, and a tag says which edits of several texts go together'],
	['computeGhostText.test.ts', /./, '5b', 'ported', 'By hand in tests/features/ghost_text_test.c, and ghosts_replay'],
	['getSecondaryEdits.test.ts', /./, '5b', 'ported', 'By hand in tests/features/suggestion_accept_test.c, and suggestions_replay'],
	// When to ask, and whom.
	['inlineCompletions.test.ts', /telemetry|^Does not trigger|automatically|debounced|race|^Do not reuse cache|^Change hint/, 'app'],
	['inlineCompletions.test.ts', /^Additional Text Edits$|accepting undo/, '5b', 'ported', 'By hand in tests/api/suggestions_test.c'],
	['suggestWidgetModel.test.ts', /./, '5b', 'ported', 'By hand in tests/api/suggestions_test.c'],
	['renameSymbolProcessor.test.ts', /./, '5b', 'ported', 'By hand in tests/features/rename_guess_test.c'],
	['inlineEdits.test.ts', /Inline Edit$|^Inline Edit (Is|Stays)/, '5b', 'ported', 'By hand in tests/api/next_edit_test.c'],
	['inlineEditsDeletionView.test.ts', /./, '5b', 'ported', 'By hand in tests/api/next_edit_show_test.c'],
	['inlineCompletions/test/browser/layout.test.ts', /./, '5b', 'ported', 'By hand in tests/features/far_place_test.c, and places_replay'],
	['longDistanceWidgetPlacement.test.ts', /./, '5b', 'ported', 'By hand in tests/features/far_place_test.c, and places_replay'],
	['inlineCompletions/test/browser/scrollToReveal.test.ts', /./, '5b', 'ported', 'By hand in tests/features/far_place_test.c, and places_replay'],
	// The box of a rename, fonts, the DOM of ghost text, colours of the debug tool and telemetry.
	['inlineEdits.test.ts', /./, 'app'],
	['ghostTextView.test.ts', /./, 'app'],
	['inlineCompletions/test/browser/graph.test.ts', /./, 'app'],
	['editKind.test.ts', /./, 'app'],
	['suggestInlineCompletions.test.ts', /./, 'app'], // A source of suggestions, and the app has its sources.
	['inlineCompletions.test.ts', /./, '5b', 'ported', 'By hand in tests/features/suggestions_test.c'],
	['diffing/fixtures.test.ts', /-legacy$/, '5a', 'different',
		'The algorithm before the one of now. The owner left it out on December 22, 2026: docs/DIVERGENCES.md'],
	['diffing/fixtures.test.ts', /^(test|\$\{folder\}-advanced)$/, '5a', 'ported', 'diff_replay, with parity/recorded/diff.jsonl'],
	['diffing/fixtures.test.ts', /^all diff algorithms/, '5a', 'ported',
		'diff_replay checks every answer. The package @vscode/diff, which is the same algorithm again, is not here'],
	['diffing/fixtures.test.ts', /^@vscode/, '5a', 'own', 'They compare Monaco with the package @vscode/diff'],
	['diffing/defaultLinesDiffComputer.test.ts', /./, '5a', 'ported',
		'diff_replay, with parity/recorded/diff.jsonl, and by hand in tests/features/diff_*test.c'],
	['diffing/verifyLinesDiff.test.ts', /./, '5a', 'ported',
		'By hand in tests/features/diff_test.c: diff_check looks at every answer of the tests, and refuses the wrong ones'],
	['core/cursorColumns.test.ts', /^toStatusbarColumn$/, 'app'], // The column that the status bar shows.
	['core/cursorColumns.test.ts', /^(visibleColumnFromColumn|columnFromVisibleColumn)$/, '2b', 'ported', 'columns_test, with parity/recorded/columns.jsonl'],
	['controller/textAreaState.test.ts', /^(simple|multiline|page)$/, '3', 'ported', 'reader_page_test, with parity/recorded/reader.jsonl'],
	['viewModel/lineBreakData.test.ts', /./, '3', 'ported', 'line_rows_test, with parity/recorded/line-rows.jsonl'],
	['viewModel/monospaceLineBreaksComputer.test.ts', /./, '3', 'ported', 'wrapping_test, with parity/recorded/wrapping.jsonl'],
	['viewLayout/linesLayout.test.ts', /getLinesViewportData|getCentered|Padding/, '3', 'ported', 'scroll_test, with parity/recorded/scroll.jsonl'],
	['viewLayout/linesLayout.test.ts', /findInsertionIndex|changeWhitespaceAfterLineNumber/, '3', 'own', 'The zones are marks in a tree: heights_test and projection_test'],
	['viewLayout/linesLayout.test.ts', /./, '3', 'ported', 'vertical_test, with parity/recorded/layout.jsonl'],
	['viewLayout/lineHeights.test.ts', /^(default|can (?!remove)|handles overlapping|overlapping|accumulates)/, '3', 'ported', 'vertical_test, with parity/recorded/layout.jsonl'],
	['viewLayout/lineHeights.test.ts', /./, '3', 'own', 'The ranges are marks that follow the text, and nothing waits for a commit: projection_test'],
	['model/intervalTree.test.ts', /^force delta overflow$/, '3', 'own', 'The distances may wrap around, and nothing has to be made again'],
	['model/intervalTree.test.ts', /./, '3', 'ported', 'marks_test, with parity/recorded/marks.jsonl and a model'],
	['model/modelDecorations.test.ts', /^injected text class names/, '3', 'own', 'How it looks is a number of the app'],
	['model/modelDecorations.test.ts', /^injected text width/, '3', 'own', 'A width is a whole number of pixels: hints_test'],
	['model/modelDecorations.test.ts', /emit event/, '3', 'own', 'Nobody is called: the version of the decorations says that they changed'],
	['model/modelDecorations.test.ts', /changing EOL/, '3', 'own', 'The kind of line break is not in the places of the text'],
	['model/modelDecorations.test.ts', /after model dispose/, '3', 'own', 'A view lets go of its document before it ends, and an assertion checks it'],
	['model/modelDecorations.test.ts', /^(deltaDecorations|result respects)|#4317|^hover copy/, '3', 'own',
		'Each one is added, changed or removed with its number, and what it says is of the app'],
	['model/modelDecorations.test.ts', /./, '3', 'ported', 'decorations_test, with parity/recorded/decorations.jsonl'],
	['viewLayout/lineDecorations.test.ts', /./, '3', 'ported', 'row_pieces_test, with parity/recorded/rows.jsonl'],
	['viewLayout/viewLineRenderer.test.ts', /^(replaces spaces|escapes HTML markup)$/, '3', 'own', 'There is no HTML here'],
	['viewLayout/viewLineRenderer.test.ts', /^ws-(faux-indent|monospace)$/, '3', 'own', 'The indent of a row is a number of columns, and not text'],
	['viewLayout/viewLineRenderer.test.ts', /^(ws-|simple$|two-tokens$|two parts$|empty line$|uses part type$|unsorted-deco$)/, '3', 'ported', 'row_pieces_test, with parity/recorded/rows.jsonl'],
	['viewLayout/viewLineRenderer.test.ts', /^issue-(18616|19207|11485|32436|30133|37208|37401|118759|38935|136622|38123|91936|119416|116939|124038)$/, '3', 'ported', 'row_pieces_test, with parity/recorded/rows.jsonl'],
	['folding/test/browser/foldingRanges.test.ts', /^sanitizeAndMerge1$/, '4', 'different', 'No fold is lost for being out of order: docs/DIVERGENCES.md'],
	['viewLayout/viewLineRenderer.test.ts', /^issue-99589$/, '3', 'different', 'A blank between letters of right to left is shown: docs/DIVERGENCES.md'],
	['viewLayout/viewLineRenderer.test.ts', /^(issue-6885(-rtl)?|issue-21476|issue-20624|issue-33525-[12])$/, '3', 'own', 'Only HTML needs that a long piece is cut in parts'],
	['viewLayout/viewLineRenderer.test.ts', /^(replaces some bad characters|issue-95685)$/, '3', 'own', 'The app writes the letters, and chooses what it paints for each one'],
	['viewLayout/viewLineRenderer.test.ts', /^handles tabs$/, '3', 'ported', 'wrapping_test and line_walk_test: a tab is as wide as what is left to its stop'],
	['viewLayout/viewLineRenderer.test.ts', /^getColumnOfLinePartOffset/, '3', 'own', 'There are no parts of HTML: the place of a pixel comes from the widths'],
	['viewLayout/viewLineRenderer.test.ts', /^(overflow|typical|issue-)/, '3', 'ported', 'row_pieces_test, with parity/recorded/rows.jsonl'],
	['viewLayout/viewLineRenderer.test.ts', /./, '3', 'own', 'The app gives the width of each letter, and paints it where it wants in it'],
	['viewModel/modelLineProjection.test.ts', /^SplitLine$/, '3', 'ported', 'line_rows_test, with parity/recorded/line-rows.jsonl'],
	['viewModel/modelLineProjection.test.ts', /^Invalid line numbers$/, '3', 'own', 'To ask for a row that is not there is a mistake of who calls, and an assertion says it'],
	['viewModel/modelLineProjection.test.ts', /^issue #3662$/, '3', 'ported', 'By hand in tests/view/projection_test.c'],
	['viewModel/modelLineProjection.test.ts', /./, '3', 'ported', 'row_text_test, with parity/recorded/frames.jsonl'],
	['viewModel/viewModelImpl.test.ts', /getPlainTextToCopy/, '3', 'ported', 'By hand in tests/edit/paste_test.c'],
	['viewModel/viewModelImpl.test.ts', /^issue #22688/, '3', 'own', 'The app writes the clipboard, with the line break that it wants'],
	['viewModel/viewModelImpl.test.ts', /^view models react first/, '3', 'own', listener],
	['viewModel/viewModelImpl.test.ts', /^issue #193262/, '3', 'own', 'Places are bytes of a row, and nobody walks over the end of one with a number of columns'],
	['viewModel/viewModelImpl.test.ts', /./, '3', 'ported', 'By hand in tests/view/projection_test.c'],
	['model/annotations.test.ts', /./, '3', 'own', 'What belongs to a part of the text is a mark, which edits move: marks_test has a model'],
	['model/modelInjectedText.test.ts', /./, '3', 'own', changes],
	['model/model.test.ts', /eventing$/, '3', 'own', changes],
	['model/textModel.test.ts', /mightContainRTL|containsRTL|Non Basic ASCII/, '3', 'own', letters],
	['model/textModel.test.ts', /(one line text|multiline text)$/, '3', 'ported', 'By hand in tests/text/document_test.c'],
	['model/editableTextModel.test.ts', /mightContain/, '3', 'own', letters],
	['linesTextBuffer/linesTextBufferBuilder.test.ts', /RTL|ASCII/, '3', 'own', letters],
	['linesTextBuffer/linesTextBufferBuilder.test.ts', /./, '3', 'ported', 'By hand in tests/text/document_test.c'],
	['bracketPairColorizer/getBracketPairsInRange.test.ts', /./, '4', 'ported', brackets],
	['bracketPairColorizer/beforeEditPositionMapper.test.ts', /./, '4', 'own', 'The tree keeps distances between brackets, and an edit changes two of them: bracket_tree_test has a model'],
	['bracketPairColorizer/combineTextEditInfos.test.ts', /./, '4', 'own', 'Each edit goes to the tree when it is made: bracket_find_test makes them by chance'],
	['bracketPairColorizer/concat23Trees.test.ts', /./, '4', 'own', 'It is a B+ tree: bracket_tree_test has a model'],
	['bracketPairColorizer/length.test.ts', /./, '4', 'own', 'A length is a number of bytes'],
	['bracketPairColorizer/smallImmutableSet.test.ts', /./, '4', 'own', 'A set of kinds is one bit for each one: bracket_kinds_test'],
	['bracketPairColorizer/brackets.test.ts', /./, '4', 'own', 'Brackets are found without regular expressions: bracket_kinds_test, and brackets_test has a model'],
	['bracketPairColorizer/tokenizer.test.ts', /./, '4', 'own', 'Brackets are found without regular expressions: bracket_kinds_test, and brackets_test has a model'],
	['model/textModelWithTokens.test.ts', /^bracket|^issue #(95843|88075|11856)|editor#133/, '4', 'ported', brackets],
	['bracketMatching.test.ts', /./, '4', 'ported', brackets],
	// The app has the settings of the person, with their names and their old names, and measures its fonts and its window.
	['config/editorConfiguration.test.ts', /^wordWrap (?!compat)/, '3', 'ported', 'By hand in tests/view/wrap_column_test.c'],
	['config/editorConfiguration.test.ts', /./, 'app'],
	['config/editorLayoutProvider.test.ts', /./, 'app'],
	['config/fontMeasurements.test.ts', /./, 'app'],
	['viewModel/glyphLanesModel.test.ts', /./, '3', 'ported', 'By hand in tests/view/lanes_test.c'],
	['view/overviewZoneManager.test.ts', /./, '3', 'ported', 'By hand in tests/view/ruler_test.c'],
	['viewModel/viewModelDecorations.test.ts', /^scrolling reads/, '3', 'own', 'Nothing is kept between two searches: the marks are in a tree'],
	['viewModel/viewModelDecorations.test.ts', /./, '3', 'ported', 'row_marks_test and frame_test, with parity/recorded/frames.jsonl and a model'],
	['viewModel/inlineDecorations.test.ts', /cache/, '3', 'own', 'Where a decoration is in a row is computed each time'],
	['viewModel/inlineDecorations.test.ts', /without inlineClassName/, '3', 'own', 'Every hint has a look, and the app says what it is'],
	['viewModel/inlineDecorations.test.ts', /[Aa]ffectsLetterSpacing|affectsFont/, '3', 'own', 'A flag of the decoration, that its row has too: frame_test'],
	['viewModel/inlineDecorations.test.ts', /./, '3', 'ported', 'row_text_test, row_marks_test and frame_test, with parity/recorded/frames.jsonl'],
	['core/cursorColumns.test.ts', /more places/, '2b', 'ported', 'By hand in tests/edit/columns_test.c'],
	// What a person types in a list of the app to find a file or a symbol. The suggestions use `filters.ts`.
	['common/fuzzyScorer.test.ts', /./, 'app'],
	['common/filters.test.ts', /^matchesSubString/, '5b', 'ported', 'By hand in tests/features/suggestions_test.c: only the suggestions use it in the editor'],
	['common/filters.test.ts', /^(or|empty queries|matches|PrefixFilter|CamelCaseFilter|WordFilter)/, 'app'],
	['common/filters.test.ts', /./, '5b', 'ported', 'fuzzy_replay, with parity/recorded/fuzzy.jsonl, and by hand in tests/features/fuzzy_test.c'],
	['suggest/test/browser/completionModel.test.ts', /#153026/, '5b', 'ported', 'By hand in tests/features/completion_session_test.c'],
	['suggest/test/browser/completionModel.test.ts', /./, '5b', 'ported', 'completion_replay, with parity/recorded/completion.jsonl'],
	['suggest/test/browser/suggestMemory.test.ts', /./, '5b', 'ported', 'completion_replay, with parity/recorded/completion.jsonl, and by hand in tests/features/completion_picks_test.c'],
	['suggest/test/browser/wordDistance.test.ts', /./, '5b', 'ported', 'completion_near_replay, with parity/recorded/completion-near.jsonl'],
	['suggest/test/browser/suggest.test.ts', /#97650/, '5b', 'ported', 'By hand in tests/features/completion_list_test.c'],
	['suggest/test/browser/suggest.test.ts', /./, '5b', 'ported', 'By hand in tests/features/completion_session_test.c'],
	['suggest/test/browser/suggestModel.test.ts', /mid-wait/, '5b', 'own', 'Nobody waits inside of the core: the app calls it after the delay, and says whether there is ghost text'],
	['suggest/test/browser/suggestModel.test.ts', /shouldAutoTrigger/, '5b', 'ported', 'By hand in tests/features/completion_place_test.c'],
	['suggest/test/browser/suggestModel.test.ts', /#39893/, '5b', 'ported', 'By hand in tests/features/completion_accept_test.c'],
	['suggest/test/browser/suggestModel.test.ts', /./, '5b', 'ported', 'By hand in tests/features/completion_session_test.c'],
	['suggest/test/browser/suggestController.test.ts', /./, '5b', 'ported', 'By hand in tests/features/completion_accept_test.c'],
	['suggest/test/browser/suggestWidget.test.ts', /./, 'app'], // How wide it is, and its colours.
	['suggest/test/browser/suggestWidgetColors.test.ts', /./, 'app'],
	['core/textEdit.test.ts', /surrogate pairs? on the same line|^insertion of|^multiline replacement/, '2b', 'ported', 'By hand in tests/text/edit_test.c'],
	['core/textEdit.test.ts', /^(test \$|brute-force)/, '2b', 'ported', 'edit_test, where random edits are undone as in a simple model'],
	['core/textEdit.test.ts', /^preserves surrogate pairs/, '5b', 'ported', 'By hand in tests/features/suggestions_test.c'],
	['core/textEdit.test.ts', /./, '5b', 'own', followed],
	['core/stringEdit.test.ts', /[Rr]ebase|concurrent|^case/, '5b', 'own', followed],
	['core/stringEdit.test.ts', /./, '2b', 'own', edits],

	['anchorSelect.test.ts', /reveals the anchor/, '3', 'ported', 'By hand in tests/edit/reveals_test.c'],
	['multicursor.test.ts', /^a selection session does not survive replacing/, '2b', 'own', 'An editor has one document all its life'],
	['multicursor.test.ts', /^Find regex select-all|^Find-focused regex select all|^issue #5400/, '5a', 'ported', 'By hand in tests/api/finding_test.c'],
	['multicursor.test.ts', /highlight/i, '4', 'ported', 'By hand in tests/features/echoes_test.c'],
	['wordHighlighter.test.ts', /./, 'app'], // The app asks its servers and joins what they say: blk_echoes_give
	['colorPicker/test/browser/colorDetector.test.ts', /./, 'app'], // The app paints a colour beside its text: blk_scan_next says where
	['colorPicker/test/browser/colorPickerPointerMonitor.test.ts', /./, 'app'], // The picker is of the app
	['colorPicker/test/browser/defaultDocumentColorProvider.test.ts', /./, '4', 'ported', 'By hand in tests/language/tint_write_test.c'],
	['colorPicker/test/browser/hoverColorPicker.test.ts', /./, 'app'], // The picker is of the app
	['languages/defaultDocumentColorsComputer.test.ts', /./, '4', 'ported', 'By hand in tests/language/tints_test.c'],
	['modes/linkComputer.test.ts', /Null model/, '4', 'own', 'There is always a text'],
	['modes/linkComputer.test.ts', /./, '4', 'ported', 'By hand in tests/language/addresses_test.c'],
	['services/unicodeTextModelHighlighter.test.ts', /./, '4', 'ported', 'By hand in tests/language/lookalikes_test.c'],
	['smartSelect.test.ts', /./, '4', 'ported', 'By hand in tests/language/grow_ranges_test.c'],
	['view/viewController.test.ts', /./, '4', 'ported', 'By hand in tests/language/block_at_test.c'],
	['services/findSectionHeaders.test.ts', /./, '4', 'ported', 'By hand in tests/features/headings_test.c'],
	['stickyScroll.test.ts', /#350683/, 'app'], // The app asks its servers for the symbols
	['stickyScroll.test.ts', /./, '4', 'ported', 'By hand in tests/view/sticky_test.c'],

	['indentRangeProvider.test.ts', /^Markers with stateful flags$/, '4', 'own',
		'A pattern has no state here, and each language says whether its marks have capitals'],
	['services/semanticTokensProviderStyling.test.ts', /./, '4', 'ported', 'By hand in tests/language/server_tokens_test.c'],
	['services/semanticTokensDto.test.ts', /./, 'app'], // How two processes of VS Code send them.
	['semanticTokens/test/browser/documentSemanticTokens.test.ts', /#149412/, '4', 'ported', 'By hand in tests/language/server_tokens_test.c'],
	['semanticTokens/test/browser/documentSemanticTokens.test.ts', /#322571|without a previous result/, '4', 'own', 'The app asks again if a change is not of the answer before: server_tokens_test'],
	// The app decides when to ask, and whom. What it has to know for that comes with each answer.
	['semanticTokens/test/browser/documentSemanticTokens.test.ts', /^DocumentSemanticTokens should be fetched|#161573/, '5c', 'own',
		'An answer says if it is of an old text, and the app asks again: when_to_ask_for_colours_again of tests/lsp/question_test.c'],
	['semanticTokens/test/browser/documentSemanticTokens.test.ts', /provider with actual items/, 'app'],
	['semanticTokens/test/browser/getSemanticTokens.test.ts', /#136540/, '5c', 'own',
		'A request that fails is another event than an empty answer: when_to_ask_for_colours_again of tests/lsp/question_test.c'],
	['semanticTokens/test/browser/viewportSemanticTokens.test.ts', /./, 'app'],
	['modes/languageSelector.test.ts', /hasAccessToAllModels|selectLanguageIds/, 'app'], // Of the extensions of VS Code.
	['modes/languageSelector.test.ts', /./, '5c', 'ported', 'By hand in tests/lsp/selector_test.c'],
	['semanticTokens/test/browser/documentSemanticTokens.test.ts', /^theme|through a theme/, 'app'],
	['semanticTokens/test/browser/documentSemanticTokens.test.ts', /./, '5c'],
	['semanticTokens/test/browser/getSemanticTokens.test.ts', /./, '5c'],
	['semanticTokens/test/browser/viewportSemanticTokens.test.ts', /./, '5c'],
	['model/model.modes.test.ts', /^model /, '4', 'ported', 'By hand in tests/edit/colours_test.c'],
	['model/model.modes.test.ts', /./, '4', 'own', 'Its language keeps each line in the state, and a grammar cannot: colours_test has a comment instead'],
	['model/tokenStore.test.ts', /./, '4', 'own', 'A tree of Monaco for the colours of tree-sitter. Here they go in a view as the ones of a server: given_tokens_test'],
	['model/textModelTokens.test.ts', /./, '4', 'own', 'A list of ranges of Monaco. Here a number says up to where the colours are right: colours_test has a model'],
	['model/model.line.test.ts', /^getIndentLevel/, '4', 'ported', 'By hand in tests/language/indents_test.c'],
	['model/model.line.test.ts', /./, '4', 'own', 'No line keeps its tokens: they are made again from the state before it, so no edit moves them'],
	['model/textModelWithTokens.test.ts', /#122:/, '4', 'own', 'The tokens of a line are a plain list, and never empty. A text gets another language in api_document_colours_test'],
	['model/textModelWithTokens.test.ts', /#63822/, '4', 'own', 'Each token says its language: colours_test and monarch_replay'],
	['model/tokensStore.test.ts', /nullLanguage/, '4', 'own', 'The language of a word does not come from its semantic tokens'],
	['model/tokensStore.test.ts', /backward endOffsets/, '4', 'own', 'No token is over another one: given_tokens_test has a model'],
	['model/tokensStore.test.ts', /./, '4', 'ported', 'By hand in tests/language/given_tokens_test.c, and given_replay'],
	['folding/test/browser/indentRangeProvider.test.ts', /./, '4', 'ported', 'By hand in tests/language/fold_monaco_test.c'],
	['folding/test/browser/indentFold.test.ts', /./, '4', 'ported', 'By hand in tests/language/fold_monaco_test.c'],
	['folding/test/browser/syntaxFold.test.ts', /./, '4', 'ported', 'By hand in tests/language/fold_monaco_test.c'],
	['folding/test/browser/foldingRanges.test.ts', /./, '4', 'ported', 'By hand in tests/language/fold_monaco_test.c'],
	['folding/test/browser/foldingModel.test.ts', /./, '4', 'ported', 'By hand in tests/language/fold_monaco_test.c'],
	['folding/test/browser/hiddenRangeModel.test.ts', /./, '4', 'ported', 'By hand in tests/language/fold_monaco_test.c'],
	['model/textModelWithTokens.test.ts', /^(getLineIndentGuide |tweaks - |issue #(8425|8952|11892|12398|49173)\b)/, '4', 'ported',
		'By hand in tests/language/guides_monaco_test.c'],
];

function placeByName(file, name) {
	const mine = byName.find(([end, pattern]) => file.endsWith(end) && pattern.test(name));
	return mine && placed(...mine.slice(2));
}

function placeOf(file, name) {
	const mine = placeByName(file, name);
	if (mine) { return mine; }
	if (byHand[file]) { return ['2b', 'ported', byHand[file]]; }
	const feature = file.match(/^editor\/contrib\/(\w+)\//)?.[1];
	if (feature) { return placed(phaseOfFeature(feature)); }
	const found = folders.find(([pattern]) => pattern.test(file));
	if (!found) { throw new Error(`nobody said in which phase ${file} is`); }
	return placed(typeof found[1] === 'function' ? found[1](file) : found[1], found[2], found[3]);
}
const placed = (phase, state, why) => phase === 'app' ? ['-', 'app', undefined] : [phase, state ?? 'pending', why];

const recorded = fs.readFileSync(path.join(here, 'parity/recorded/text.jsonl'), 'utf8').trim().split('\n').map(x => JSON.parse(x));
const played = new Set();
for (const test of recorded) {
	const file = `editor/test/common/model/${test.file}.ts`;
	played.add(file);
	add(file, test.title, placeByName(file, test.title) ?? stateOfText(test));
}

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
	for (const [, name, isSkipped, isTemplate] of text.matchAll(/(?<![\w.]|function )test(\.skip)?\(\s*(?:(?:'((?:[^'\\]|\\.)*)'|"((?:[^"\\]|\\.)*)"|`((?:[^`\\]|\\.)*)`)\s*(?:,|(\+))|(?=\w))/g)
		.map(m => [m, (m[2] ?? m[3] ?? m[4])?.replace(/\\(['"`\\])/g, '$1').concat(m[5] ? '${...}' : ''), // `'case' + i`
			m[1] !== undefined || isComment(text, m.index), m[4] !== undefined || m[5] !== undefined])) {
		if (name === undefined) { made++; continue; }
		if (name.includes('${diffingAlgoName}')) { // Two algorithms in one name, and only one of them is here.
			for (const algorithm of ['legacy', 'advanced']) {
				const each = name.replace('${diffingAlgoName}', algorithm);
				add(file, each, placeByName(file, each));
			}
			continue;
		}
		// Monaco does not run it either: a row of its own, neither ported nor pending (the owner, 2026-12-21).
		const [phase] = placeOf(file, name);
		if (isSkipped && phase !== '-') { add(file, name, [phase, 'skipped', 'Monaco does not run it']); continue; }
		const played = stateOfCursor(file, name, isTemplate);
		add(file, name, played && played[1] !== 'pending' ? played : placeByName(file, name) ?? played ?? placeOf(file, name));
	}
	if (made > 0) {
		// They are the recorded ones that no name of the file explains.
		const name = `(${made} more places that make tests with a name of their own)`;
		const others = cursorStates.get(path.basename(file, '.ts'))?.filter(test => !test.isNamed) ?? [];
		add(file, name, stateOfPlayed(others) ?? placeOf(file, name));
	}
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
	['search with regular expressions', 'src/features/find.h', 'find_test, pattern_hint_test, find_replay, text_replay, find_fuzz', '5a'],
	['the box of find and replace', 'src/features/finding.h', 'finding_test, matches_test, replace_test, finding_replay, replace_replay, matches_fuzz', '5a'],
	['fuzzy filter', 'src/features/fuzzy.h', 'fuzzy_test, fuzzy_text_test, fuzzy_replay', '5b'],
	['difference of two texts', 'src/features/diff.h', 'diff_test, diff_*_test, diff_replay, diff_fuzz', '5a'],
].map(([name, where, checks, phase = '1']) => ({ name, phase, state: name === 'graphemes' ? 'different' : 'ported', here: where, tests: checks,
	why: name === 'graphemes' ? 'UAX #29 whole: docs/DIVERGENCES.md' : undefined }));
// The folders of `contrib` and the options that are here, with where they are and what checks them.
const done = {
	anchorSelect: ['src/edit/mark.h', 'mark_test, cursor_replay'],
	bracketMatching: ['src/language/bracket_match.h', 'bracket_match_test, brackets_replay'],
	caretOperations: ['src/edit/lines.h', 'lines_test, cursor_replay'],
	clipboard: ['src/edit/paste.h', 'paste_test, cursor_replay'],
	comment: ['src/edit/comments.h', 'comments_test, cursor_replay'],
	cursorUndo: ['src/edit/cursor_undo.h', 'cursor_undo_test, cursor_replay'],
	find: ['include/blinky.h', 'api_finding_test, finding_replay, replace_replay, find_replay'],
	folding: ['src/language/folds.h', 'fold*_test, folding_test, folds_replay'],
	colorPicker: ['src/language/tints.h', 'tints_test, tint_forms_test, tint_write_test, api_scan_test, written_replay'],
	links: ['src/language/addresses.h', 'addresses_test, api_scan_test, written_replay'],
	semanticTokens: ['src/language/server_tokens.h', 'server_tokens_test, given_tokens_test, given_replay, api_given_test'],
	sectionHeaders: ['src/features/headings.h', 'headings_test, api_headings_test, headings_replay'],
	smartSelect: ['src/language/grow.h', 'grow_ranges_test, grow_test, api_growing_test'],
	stickyScroll: ['src/view/sticky.h', 'sticky_test, api_sticky_test'],
	tokenization: ['include/blinky.h', 'api_document_colours_test'],
	unicodeHighlighter: ['src/language/lookalikes.h', 'lookalikes_test, api_scan_test, written_replay'],
	wordHighlighter: ['src/features/echoes.h', 'echoes_test, api_echoes_test'],
	dnd: ['src/edit/drop.h', 'drop_test, cursor_replay'],
	inPlaceReplace: ['src/edit/value.h', 'value_test, next_value_test, cursor_replay'],
	indentation: ['src/edit/indentation.h', 'indentation_test, indent_test, cursor_replay'],
	insertFinalNewLine: ['src/edit/trim.h', 'trim_test, cursor_replay'],
	lineSelection: ['src/edit/moves.h', 'moves_test, cursor_replay'],
	linesOperations: ['src/edit/lines.h', 'lines_test, trim_test, cases_test, cursor_replay'],
	linkedEditing: ['src/edit/links.h', 'links_test'],
	longLinesHelper: ['include/blinky.h', 'api_view_frame_test'],
	multicursor: ['src/edit/occurrences.h', 'occurrences_test, cursor_replay'],
	suggest: ['src/features/completion.h', 'completion_test, completion_*_test, completion_replay, completion_near_replay, completion_session_replay, completion_fuzz'],
	snippet: ['src/edit/snippets.h', 'snippets_test, snippet_*_test, snippet_replay, cursor_replay'],
	documentSymbols: ['src/features/outline.h', 'outline_test, api_outline_test'],
	gotoError: ['src/features/problems.h', 'problems_test, api_outline_test'],
	parameterHints: ['src/features/signatures.h', 'signatures_test, api_signatures_test'],
	inlineCompletions: ['src/features/suggestions.h', 'suggestions_test, suggestion_accept_test, ghost_text_test, next_edit_test, edit_look_test, edit_lines_test, edit_life_test, edit_boxes_test, far_place_test, rename_guess_test, api_suggestions_test, api_next_edit_test, api_next_edit_go_test, api_next_edit_show_test, suggestions_replay, ghosts_replay, looks_replay, places_replay'],
	codeAction: ['src/features/actions.h', 'actions_test, api_actions_test'],
	gotoSymbol: ['src/features/references.h', 'references_test, api_actions_test'],
	rename: ['include/blinky.h', 'api_hinting_test, api_document_test, links_test'],
	codelens: ['src/view/near.h', 'near_test, api_hinting_test'],
	inlayHints: ['src/features/hint_labels.h', 'hint_labels_test, hint_place_test, near_test, api_hinting_test'],
	format: ['src/features/formatting.h', 'formatting_test, api_formatting_test'],
	unusualLineTerminators: ['src/edit/trim.h', 'breaks_test, trim_test, cursor_replay'],
	wordOperations: ['src/edit/words.h', 'words_test, cursor_replay'],
	wordPartOperations: ['src/edit/words.h', 'words_test, cursor_replay'],
};
const contrib = fs.readdirSync(path.join(source, 'editor/contrib')).sort().map(name => {
	const [phase, state] = placed(phaseOfFeature(name));
	if (name === 'editorState') { return { name, phase, state: 'own', why: byName.find(([end]) => end.startsWith(name))[4] }; }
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
	'3': ['accessibilityPageSize', 'cursorSurroundingLines', 'cursorSurroundingLinesStyle',
		'effectiveFullwidthCharacterWidth', 'fullwidthCharacterWidth', 'lineHeight', 'padding', 'renderControlCharacters',
		'renderFinalNewline', 'renderWhitespace', 'revealHorizontalRightPadding', 'scrollBeyondLastColumn', 'scrollBeyondLastLine',
		'stopRenderingLineAfter', 'wordBreak', 'wordWrap', 'wordWrapBreakAfterCharacters', 'wordWrapBreakBeforeCharacters', 'wordWrapColumn',
		'wordWrapOverride1', 'wordWrapOverride2', 'wrapOnEscapedLineFeeds', 'wrappingIndent', 'wrappingInfo', 'wrappingStrategy'],
	'4': ['bracketPairColorization', 'colorDecorators', 'colorDecoratorsLimit', 'defaultColorDecorators', 'doubleClickSelectsBlock', 'folding', 'foldingImportsByDefault',
		'foldingMaximumRegions', 'foldingStrategy', 'guides', 'links', 'matchBrackets', 'occurrencesHighlight', 'selectionHighlight',
		'selectionHighlightMaxLength', 'selectionHighlightMultiline', 'smartSelect', 'stickyScroll', 'unfoldOnClickAfterEndOfLine', 'unicodeHighlighting'],
	'5a': ['find'],
	'5b': ['acceptSuggestionOnCommitCharacter', 'acceptSuggestionOnEnter', 'codeLens', 'formatOnPaste', 'formatOnType',
		'inlayHints', 'inlineSuggest', 'parameterHints', 'quickSuggestions', 'renameOnType',
		'snippetSuggestions', 'suggest', 'suggestOnTriggerCharacters', 'suggestSelection', 'tabCompletion'],
};
// Every option of 2b is a setting of the editor, or something that the app decides to call, and the ones of 3 are settings of the view.
// The app writes the numbers of the lines, and decides whether to add rows with their own height.
// The ones of phase 4 that are here.
const optionDone = Object.fromEntries(['folding', 'foldingImportsByDefault', 'foldingMaximumRegions', 'foldingStrategy',
	'unfoldOnClickAfterEndOfLine'].map(name => [name, ['src/language/folds.h', 'folds_test, folds_replay']]));
optionDone.find = ['include/blinky.h', 'api_finding_test, finding_seed_test, finding_replay'];
optionDone.bracketPairColorization = ['src/language/bracket_find.h', 'bracket_find_test, brackets_replay'];
optionDone.guides = ['src/view/row_guides.h', 'row_guides_test, guides_replay, api_view_guides_test'];
optionDone.matchBrackets = ['src/language/bracket_match.h', 'bracket_match_test, brackets_replay, api_view_brackets_test'];
for (const name of ['colorDecorators', 'colorDecoratorsLimit', 'defaultColorDecorators']) { optionDone[name] = ['src/language/tints.h', 'tints_test, api_scan_test']; }
for (const name of ['occurrencesHighlight', 'selectionHighlight', 'selectionHighlightMaxLength', 'selectionHighlightMultiline']) {
	optionDone[name] = ['src/features/echoes.h', 'echoes_test, api_echoes_test'];
}
for (const name of ['formatOnPaste', 'formatOnType']) { optionDone[name] = ['src/features/formatting.h', 'formatting_test, api_formatting_test']; }
optionDone.inlayHints = ['src/features/hint_labels.h', 'hint_labels_test, hint_place_test, near_test, api_hinting_test'];
optionDone.codeLens = ['src/view/near.h', 'near_test, api_hinting_test'];
optionDone.parameterHints = ['src/features/signatures.h', 'signatures_test, api_signatures_test'];
optionDone.renameOnType = ['src/edit/links.h', 'links_test'];
optionDone.inlineSuggest = ['src/features/suggestions.h', 'suggestions_test, api_suggestions_test, api_next_edit_test, api_next_edit_show_test, suggestions_replay'];
optionDone.links = ['src/language/addresses.h', 'addresses_test, api_scan_test'];
optionDone.doubleClickSelectsBlock = ['src/language/block_at.h', 'block_at_test'];
optionDone.smartSelect = ['src/language/grow.h', 'grow_test, api_growing_test'];
optionDone.stickyScroll = ['src/view/sticky.h', 'sticky_test, api_sticky_test'];
optionDone.unicodeHighlighting = ['src/language/lookalikes.h', 'lookalikes_test, api_scan_test'];
const optionDifferent = { wordSegmenterLocales: 'Words of languages without spaces: docs/DIVERGENCES.md' };
const optionsOfSuggest = ['acceptSuggestionOnCommitCharacter', 'acceptSuggestionOnEnter', 'quickSuggestions', 'snippetSuggestions', 'suggest',
	'suggestOnTriggerCharacters', 'suggestSelection', 'tabCompletion'];
const unknownOption = Object.values(phaseOfOption).flat().find(name => !options.includes(name));
if (unknownOption) { throw new Error(`Monaco has no option ${unknownOption}`); }

const ledger = {
	'//': 'Written by oracle/ledger.mjs. docs/PARITY.md says what each state means.',
	pin: 'efda38e70c05a91a89e6d8261990aa2463b935bd',
	closed: ['0', '1', '2a'],
	features: [...mine, ...contrib],
	options: options.map(name => {
		const [phase, state] = placed(Object.keys(phaseOfOption).find(each => phaseOfOption[each].includes(name)) ?? 'app');
		if (optionDifferent[name]) { return { name, phase, state: 'different', why: optionDifferent[name] }; }
		if (optionDone[name]) { return { name, phase, state: 'ported', here: optionDone[name][0], tests: optionDone[name][1] }; }
		if (phase === '3') {
			return { name, phase, state: 'ported', here: 'include/blinky.h', tests: name === 'accessibilityPageSize' ? 'reader_page_test, api_reader_test' : 'api_view_test, api_view_frame_test, wrap_column_test, scroll_test' };
		}
		if (optionsOfSuggest.includes(name)) {
			return { name, phase, state: 'ported', here: 'src/features/completion_session.h', tests: 'completion_session_test, completion_accept_test, completion_session_replay' };
		}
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
