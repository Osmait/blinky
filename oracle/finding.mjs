// Writes `parity/recorded/finding.jsonl`: what the box of find of Monaco does in random sessions, with its real editor and its
// `FindModelBoundToEditorModel`.
//
// Usage: node oracle/finding.mjs VSCODE OUTPUT COUNT [FIRST_SEED]
//
// Each line is a session: its `text`, its `limit` of matches, whether the cursor moves while somebody writes in the box
// (`moves`), and its `steps`. Places are bytes of the text. A step is `do`, its name and what it needs, and what there is after
// it (only the text with `only_text`): `text` if it is another one, the `cursors` (from where each one selects, and where it is), `at` and `count`, which are
// the number of the match that the box shows and how many there are, the `matches`, the `current` one, the `scopes`, and
// `start`, where the next search while somebody writes starts: its byte, and 1 if it is after the end of its line. What is not
// there is as in the step before.
//
// The tests of Monaco about it, `findModel.test.ts`, come first, with their `name`. They run with their own checks.
//
// The limit of Monaco is 19,999, and here each session has its own. Over it, Monaco replaces all with other rules: the pattern
// goes over the whole text and not line by line, and whole words do not count. `docs/DIVERGENCES.md` has it, and here it
// always replaces as with less matches. Monaco searches again 100 ms after an edit, and here `settle` says when.
//
// Over the limit, and to replace one match, Monaco looks for it in a text that it cuts at the cursor, and there a word starts
// or ends. So it replaces a part of a word that it does not show. Here the letters at the other side of the cursor count too.
//
// It also looks for it from the first of the parts where it searches, in all the text, and may go out of all of them. Here each
// part is a model of Monaco with only that text, and it goes from one to the next. An empty match where two parts touch is
// one, and one at the start of a part is not skipped when the cursor is before it.
//
// From a match with no letters Monaco goes on in the next line if the pattern has a `^` or a `$` anywhere, and skips the
// others of that line, or comes back to the same one. Here it goes one letter further. And over the limit, or to replace one,
// it cuts the text at the cursor, where `$` and `\b` are then found, and `aa` in the end of `aaa`. Here it takes one of the
// matches that the box shows.
//
// Without `loop` it looks at the number that the box shows, which is not the one of the cursor after it moves, and it goes
// around if there are as many matches as the limit. Here it looks at the cursor, and only more than the limit are over it.
import fs from 'node:fs';
import { registerHooks } from 'node:module';
import './page.mjs';
import { monaco, random as seeded } from './lib.mjs';

// Changes some code of Monaco, which has to be there once.
function corrected(loaded, name, changes) {
	let source = Buffer.from(loaded.source).toString();
	for (const [from, to] of changes) {
		const parts = source.split(from);
		if (parts.length !== 2) { throw new Error(`${name} is not as it was`); }
		source = parts.join(to);
	}
	return { ...loaded, source };
}

registerHooks({
	load(url, context, next) {
		const loaded = next(url, context);
		if (url.endsWith('common/model/textModel.js')) {
			// Only to the matches of all the text, one after the other.
			return corrected(loaded, 'textModel.js', [[
				'findPreviousMatch(searchString, rawSearchStart, isRegex, matchCase, wordSeparators, captureMatches) {',
				'findPreviousMatch(searchString, rawSearchStart, isRegex, matchCase, wordSeparators, captureMatches) {\n'
				+ 'const all = this.findMatches(searchString, false, isRegex, matchCase, wordSeparators, captureMatches, 1e9), '
				+ 'from = this.validatePosition(rawSearchStart); return all.findLast(({ range }) => !from.isBefore(range.getEndPosition())) '
				+ '?? all.at(-1) ?? null;'], [
				'findNextMatch(searchString, rawSearchStart, isRegex, matchCase, wordSeparators, captureMatches) {',
				'findNextMatch(searchString, rawSearchStart, isRegex, matchCase, wordSeparators, captureMatches) {\n'
				+ 'const all = this.findMatches(searchString, false, isRegex, matchCase, wordSeparators, captureMatches, 1e9), '
				+ 'from = this.validatePosition(rawSearchStart); return all.find(({ range }) => !range.getStartPosition().isBefore(from)) '
				+ '?? all[0] ?? null;']]);
		}
		if (url.endsWith('common/model/textModelSearch.js')) {
			return corrected(loaded, 'textModelSearch.js', [
				['isValidMatch(this._wordSeparators, text, textLength, matchStartIndex, matchLength)',
					'isValidMatch(this._wordSeparators, this.whole ?? text, (this.whole ?? text).length, matchStartIndex, matchLength)'],
				['const r = this._findLastMatchInLine(searcher, text, startLineNumber, captureMatches);',
					'searcher.whole = model.getLineContent(startLineNumber);\n'
					+ 'const r = this._findLastMatchInLine(searcher, text, startLineNumber, captureMatches);\nsearcher.whole = undefined;'],
				['const matches = this._doFindMatchesMultiline(model, new Range(1, 1, searchStart.lineNumber, searchStart.column), searcher, '
					+ 'captureMatches, 10 * LIMIT_FIND_COUNT);',
					'searcher.whole = model.getValue(1);\nconst matches = this._doFindMatchesMultiline(model, new Range(1, 1, '
					+ 'searchStart.lineNumber, searchStart.column), searcher, captureMatches, 10 * LIMIT_FIND_COUNT);\nsearcher.whole = undefined;'],
			]);
		}
		if (!url.endsWith('contrib/find/browser/findModel.js')) { return loaded; }
		const source = Buffer.from(loaded.source).toString(), limit = 'const MATCHES_LIMIT = 19999;';
		const isOver = 'if (this._decorations.getCount() < MATCHES_LIMIT) {';
		if (source.split(isOver).length !== 3) { throw new Error('findModel.js is not as it was'); }
		const name = 'class FindModelBoundToEditorModel {', parts = source.split(name);
		if (!source.includes(limit) || parts.length !== 2) { throw new Error('findModel.js is not as it was'); }
		return { ...loaded, source: parts.join('class Whole {').replaceAll(isOver, 'if (!this.isCut) {').replace(limit,
			'let MATCHES_LIMIT = 19999; export const limitSet = limit => { MATCHES_LIMIT = limit; };') + `
				let before = null;
				export const beforeSet = set => { before = set; };
				class FindModelBoundToEditorModel extends Whole {
					constructor(editor, state) {
						const after = before?.(editor, state);
						super(editor, state);
						after?.(this);
					}
				}` };
	},
});

const [vscode, output, count, firstSeed = '1'] = process.argv.slice(2);
const { withTestCodeEditor } = await monaco(vscode, 'test/browser/testCodeEditor.js');
const { FindModelBoundToEditorModel, limitSet, beforeSet } = await monaco(vscode, 'contrib/find/browser/findModel.js');
const { createTextModel } = await monaco(vscode, 'test/common/testTextModel.js');
const { FindReplaceState } = await monaco(vscode, 'contrib/find/browser/findState.js');
const { CoreNavigationCommands } = await monaco(vscode, 'browser/coreCommands.js');
const { EditorOption } = await monaco(vscode, 'common/config/editorOptions.js');
const { Position } = await monaco(vscode, 'common/core/position.js');
const { Range } = await monaco(vscode, 'common/core/range.js');
const { Selection } = await monaco(vscode, 'common/core/selection.js');

FindModelBoundToEditorModel.prototype._largeReplaceAll = function () { this._regularReplaceAll(null); };

// One letter further, or one before, and never half of it.
FindModelBoundToEditorModel.prototype._nextSearchPosition = function ({ lineNumber, column }) {
	const model = this._editor.getModel(), left = model.getLineContent(lineNumber).slice(column - 1);
	if (left !== '') { return new Position(lineNumber, column + String.fromCodePoint(left.codePointAt(0)).length); }
	return new Position(lineNumber === model.getLineCount() ? 1 : lineNumber + 1, 1);
};
FindModelBoundToEditorModel.prototype._prevSearchPosition = function ({ lineNumber, column }) {
	const model = this._editor.getModel(), before = [...model.getLineContent(lineNumber).slice(0, column - 1)];
	if (before.length > 0) { return new Position(lineNumber, column - before.at(-1).length); }
	const line = lineNumber === 1 ? model.getLineCount() : lineNumber - 1;
	return new Position(line, model.getLineMaxColumn(line));
};

// Two parts that touch have both the place between them, and what is empty there is one match.
const allMatches = FindModelBoundToEditorModel.prototype._findMatches;
FindModelBoundToEditorModel.prototype._findMatches = function (scopes, captures, most) {
	const all = allMatches.call(this, scopes, captures, most);
	return all.filter(({ range }, at) => at === 0 || !range.isEmpty() || !range.equalsRange(all[at - 1].range));
};

// The first match from a place in one part, or the last one before it, without going around.
function partMatch(model, { start, text }, place, isBack, state, separators) {
	const part = createTextModel(text), asked = [state.isRegex, state.matchCase, state.wholeWord ? separators : null, true];
	try {
		const from = part.validatePosition(part.getPositionAt(place - start));
		const match = isBack ? part.findPreviousMatch(state.searchString, from, ...asked) : part.findNextMatch(state.searchString, from, ...asked);
		if (!match) { return null; }
		const { range } = match;
		if (isBack ? from.isBefore(range.getEndPosition()) : range.getStartPosition().isBefore(from)) { return null; }
		const place1 = model.getPositionAt(start + part.getOffsetAt(range.getStartPosition()));
		const place2 = model.getPositionAt(start + part.getOffsetAt(range.getEndPosition()));
		return { range: Range.fromPositions(place1, place2), matches: match.matches };
	} finally { part.dispose(); }
}

// The parts where it searches: two that have a piece in common are one.
function partsOf(find) {
	const parts = [];
	for (const scope of find._decorations.getFindScopes().sort(Range.compareRangesUsingStarts)) {
		const last = parts.at(-1);
		if (last && Range.areIntersecting(last, scope)) { parts[parts.length - 1] = last.plusRange(scope); } else { parts.push(scope); }
	}
	return parts;
}

function partsMatch(find, position, isBack, isForced) {
	const { _state: state, _editor: editor } = find, model = editor.getModel(), parts = partsOf(find);
	const texts = parts.map(range => ({
		start: model.getOffsetAt(range.getStartPosition()), end: model.getOffsetAt(range.getEndPosition()), text: model.getValueInRange(range) }));
	const separators = editor.getOption(EditorOption.wordSeparators);
	const asked = model.getOffsetAt(position);
	let place = asked;
	let first = isBack ? texts.findLastIndex(({ start }) => start <= place) : texts.findIndex(({ end }) => end >= place);
	if (first < 0) {
		first = isBack ? texts.length - 1 : 0;
		place = isBack ? texts[first].end : texts[first].start;
	}
	place = isBack ? Math.min(place, texts[first].end) : Math.max(place, texts[first].start);
	for (let turn = 0; turn <= texts.length; turn++) {
		const part = texts[(first + (isBack ? 2 * texts.length - turn : turn)) % texts.length];
		const match = partMatch(model, part, turn === 0 ? place : isBack ? part.end : part.start, isBack, state, separators);
		if (!match) { continue; }
		// As in Monaco, a place after the end of its line is not the one of a match there.
		const isStuck = isForced && match.range.isEmpty() && model.getOffsetAt(match.range.getStartPosition()) === asked
			&& model.validatePosition(position).equals(position);
		if (!isStuck) { return match; }
		const other = isBack ? find._prevSearchPosition(model.getPositionAt(asked)) : find._nextSearchPosition(model.getPositionAt(asked));
		return partsMatch(find, other, isBack, false);
	}
	return null;
}

let limit = 19999;
const wholeNext = FindModelBoundToEditorModel.prototype._getNextMatch;
FindModelBoundToEditorModel.prototype._getNextMatch = function (after, captures, isForced) {
	if (this._decorations.getFindScopes() === null) { return wholeNext.call(this, after, captures, isForced); }
	return this._cannotFind() ? null : partsMatch(this, after, false, isForced);
};
const wholePrevious = FindModelBoundToEditorModel.prototype._moveToPrevMatch;
FindModelBoundToEditorModel.prototype._moveToPrevMatch = function (before) {
	const isWhole = this._decorations.getFindScopes() === null || !this.isCut;
	if (isWhole) { return wholePrevious.call(this, before); }
	const match = this._cannotFind() ? null : partsMatch(this, before, true, true);
	if (match) { this._setCurrentFindMatch(match.range); }
};

const research = FindModelBoundToEditorModel.prototype.research;
FindModelBoundToEditorModel.prototype.research = function (...args) {
	const isMoving = args[0];
	// The move of the search comes after it.
	research.call(this, false, ...args.slice(1));
	const scopes = this._decorations.getFindScopes() === null ? [null] : partsOf(this);
	this.isCut = scopes.some(scope => this._findMatches([scope], false, limit + 1).length > limit);
	if (isMoving && this._editor.getOption(EditorOption.find).cursorMoveOnType) {
		this._moveToNextMatch(this._decorations.getStartPosition());
	}
};

// Whether there is a match after a place, or before it, without going around.
function hasBeside(ranges, place, isBack) {
	const isPast = range => isBack ? range.getEndPosition().isBefore(place) : place.isBefore(range.getStartPosition());
	const isAt = range => (isBack ? range.getEndPosition() : range.getStartPosition()).equals(place);
	const first = ranges[isBack ? 'findLast' : 'find'](range => isPast(range) || isAt(range));
	return first !== undefined && (!(isAt(first) && first.isEmpty()) || ranges.some(isPast));
}
for (const [name, isBack] of [['_moveToNextMatch', false], ['_moveToPrevMatch', true]]) {
	const move = FindModelBoundToEditorModel.prototype[name];
	FindModelBoundToEditorModel.prototype[name] = function (place) {
		const ranges = this._decorations._decorations.map(id => this._editor.getModel().getDecorationRange(id));
		if (!this._state._loop && !this.isCut && ranges.length > 0 && !hasBeside(ranges, place, isBack)) {
			return this._setCurrentFindMatch(ranges.at(isBack ? 0 : -1));
		}
		// It may go. Its own tests ask the state the same, but not from here.
		this._state.canNavigateForward = this._state.canNavigateBack = () => true;
		try { move.call(this, place); } finally {
			delete this._state.canNavigateForward;
			delete this._state.canNavigateBack;
		}
	};
}

const WORDS = ['foo', 'Foo', 'FOO', 'bar', 'fooBar', 'a', 'aa', 'aaa', '1', 'ñ', '😀', '日本', 'foo-bar', ' ', '  ', '.', ''];
const PATTERNS = ['foo', 'fo+', 'a', 'a+', '\\w+', '^', '$', '^$', '\\b', 'a*', '(a)(a)?', '(f)oo|(b)ar', '\\n', 'a\\n', '\\s+', '^\\s*', '.', '.*',
	'(\\w)(\\w*)', '[', '(?=a)', '\\d', 'x*$', '\\n\\n', 'o\\nf', '(.)\\1', '^.', '.$', '😀', '[^a]', ''];
const REPLACES = ['', '', 'x', 'foo', 'a', 'aa', '$0', '$1', '$2-$1', '\\n', 'a\\nfoo', '$0\\n$0', '\\U$0', '\\u$1$2', 'Foo-Bar', 'foo\nfoo', '😀', '$$'];

const lineOf = random => Array.from({ length: random(5) }, () => WORDS[random(WORDS.length)]).join(random(2) ? ' ' : '');
const linesOf = (random, most) => Array.from({ length: 1 + random(most) }, () => lineOf(random)).join('\n');

class Session {
	constructor(seed, editor, record, state, find) {
		this.random = seeded(seed + 0x5000000);
		this.record = record;
		this.editor = editor;
		this.model = editor.getModel();
		editor.updateOptions({ find: { cursorMoveOnType: record.moves }, autoClosingBrackets: 'never', autoIndent: 'none' });
		this.state = state ?? new FindReplaceState();
		this.find = find ?? new FindModelBoundToEditorModel(editor, this.state);
		this.known = { text: record.text };
		this.version = this.model.getVersionId();
		this.write('open', []);
	}

	// The middle of a letter of two units is its start.
	byteOf(position) {
		const { lineNumber, column } = this.model.validatePosition(position);
		return Buffer.byteLength(this.model.getValueInRange(new Range(1, 1, lineNumber, column)));
	}
	spanOf = range => [this.byteOf(range.getStartPosition()), this.byteOf(range.getEndPosition())];
	randomPosition() {
		const text = this.model.getValue();
		return this.model.validatePosition(this.model.getPositionAt(this.random(text.length + 1)));
	}
	randomSelection() {
		const start = this.randomPosition();
		if (this.random(3) === 0) { return Selection.fromPositions(start); }
		const matches = this.matches();
		if (matches.length > 0 && this.random(2)) {
			const { startLineNumber, startColumn, endLineNumber, endColumn } = matches[this.random(matches.length)];
			return new Selection(startLineNumber, startColumn, endLineNumber, endColumn);
		}
		return Selection.fromPositions(start, this.randomPosition());
	}
	matches() { return this.find._decorations._decorations.map(id => this.model.getDecorationRange(id)); }

	now() {
		const { model, state, find } = this, decorations = find._decorations;
		const start = decorations._startPosition, valid = model.validatePosition(start);
		// A search paints all of them the same again, and still has the number of the one that was marked.
		const id = decorations._decorations.find(id => model.getDecorationOptions(id)?.className === 'currentFindMatch');
		const highlighted = id === undefined ? null : model.getDecorationRange(id);
		return {
			text: model.getValue(),
			cursors: this.editor.getSelections().map(selection => [
				this.byteOf(new Position(selection.selectionStartLineNumber, selection.selectionStartColumn)),
				this.byteOf(new Position(selection.positionLineNumber, selection.positionColumn))]),
			at: state.matchesPosition,
			count: state.matchesCount,
			matches: this.matches().map(this.spanOf),
			current: highlighted && this.spanOf(highlighted),
			scopes: (decorations.getFindScopes() ?? []).map(this.spanOf),
			start: [this.byteOf(valid), valid.equals(start) ? 0 : 1],
		};
	}

	write(name, args) {
		const step = { do: [name, ...args] }, now = this.now();
		// An edit that leaves the text as it was is one more undo only in Monaco, so the session ends there.
		const version = this.model.getVersionId();
		this.isOver = version !== this.version && now.text === this.known.text;
		this.version = version;
		if (this.isOver && !name.startsWith('replace')) { return; }
		for (const key of Object.keys(now)) {
			if (JSON.stringify(now[key]) !== JSON.stringify(this.known[key])) { step[key] = now[key]; }
		}
		if (this.isOnlyText) { this.isOver = step.only_text = true; }
		this.known = now;
		this.record.steps.push(step);
		// An end of a scope or of a match may stay between the halves of a letter, and here it is before the letter: what
		// is typed there goes to the other side of it.
		const ends = [...this.find._decorations.getFindScopes() ?? [], ...this.matches()].flatMap(range => [range.getStartPosition(), range.getEndPosition()]);
		if (ends.some(end => !this.model.validatePosition(end).equals(end))) { this.isOver = true; }
	}

	writeChange(moves) {
		const { state } = this;
		this.write('change', [{ text: state.searchString, regex: state.isRegex, word: state.wholeWord, case: state.matchCase,
			keep: state.preserveCase, replace: state.replaceString, loop: state._loop }, moves]);
	}

	step() {
		const { random, editor, model, state, find } = this;
		const what = random(100);
		if (what < 22) {
			const regex = random(5) === 0 ? !state.isRegex : state.isRegex;
			const change = { isRegex: regex, wholeWord: random(8) === 0, matchCase: random(3) === 0, preserveCase: random(3) === 0 };
			if (random(3) > 0) { change.searchString = regex ? PATTERNS[random(PATTERNS.length)] : WORDS[random(WORDS.length)] + (random(9) ? '' : '\nfoo'); }
			if (random(2)) { change.replaceString = REPLACES[random(REPLACES.length)]; }
			if (random(6) === 0) { change.loop = random(2) === 0; }
			const moves = random(2) === 0;
			state.change(change, moves);
			return this.writeChange(moves);
		}
		if (what < 27) {
			const scopes = random(3) === 0 ? null : Array.from({ length: 1 + random(2) }, () => this.randomSelection())
				.sort(Range.compareRangesUsingStarts).filter((range, at, all) => at === 0 || !Range.areIntersectingOrTouching(all[at - 1], range))
				.map(range => new Range(range.startLineNumber, range.startColumn, range.endLineNumber, range.endColumn));
			const moves = random(2) === 0, spans = scopes?.map(this.spanOf) ?? null;
			state._searchScope = null;
			state.change({ searchScope: scopes }, moves);
			return this.write('scopes', [spans, moves]);
		}
		if (what < 42) { find.moveToNextMatch(); return this.write('next', []); }
		if (what < 52) { find.moveToPrevMatch(); return this.write('previous', []); }
		if (what < 55) { const at = random(6); find.moveToMatch(at); return this.write('go', [at]); }
		if (what < 67) { find.replace(); return this.write('replace', []); }
		// Monaco joins a thousand edits or more in one, and the cursor goes to another place.
		if (what < 71 && state.matchesCount >= 1000) { return; }
		if (what < 71) { find.replaceAll(); return this.write('replaceAll', []); }
		if (what < 74) {
			// It throws if an edit took all the matches away and nothing has searched since. Here nothing happens.
			try { find.selectAllMatches(); } catch (error) { if (error.message !== 'Invalid arguments') { throw error; } }
			return this.write('selectAll', []);
		}
		if (what < 80) {
			const selections = Array.from({ length: random(4) ? 1 : 2 }, () => this.randomSelection());
			editor.setSelections(selections);
			return this.write('select', [this.now().cursors]);
		}
		if (what < 84) {
			const position = this.randomPosition();
			CoreNavigationCommands.MoveTo.runCoreEditorCommand(editor._getViewModel(), { position, source: 'mouse' });
			return this.write('move', [this.byteOf(position)]);
		}
		if (what < 89) {
			const text = ['a', 'foo', '\n', ' '][random(4)];
			editor.trigger('keyboard', 'type', { text });
			return this.write('type', [text]);
		}
		if (what < 93) {
			// The places of a group whose edits touch go back in another way, so it searches again. The scopes would stay.
			if (find._decorations.getFindScopes() !== null) { return; }
			if (what < 92) { model.undo(); } else { model.redo(); }
			find._updateDecorationsScheduler.cancel();
			find.research(false);
			return this.write(what < 92 ? 'undo' : 'redo', []);
		}
		if (what < 96) {
			const { startLineNumber, startColumn, endLineNumber, endColumn } = this.randomSelection();
			const text = REPLACES[random(REPLACES.length)], range = new Range(startLineNumber, startColumn, endLineNumber, endColumn);
			const span = this.spanOf(range);
			// It changes nothing, and it is one more undo.
			if (span[0] === span[1] && text === '') { return; }
			editor.pushUndoStop();
			editor.executeEdits('test', [{ range, text }]);
			editor.pushUndoStop();
			return this.write('edit', [...span, text]);
		}
		this.settle();
	}
	settle() {
		this.find._updateDecorationsScheduler.cancel();
		this.find.research(false);
		this.write('settle', []);
	}
	dispose() { this.find.dispose(); this.state.dispose(); }
}

const lines = [];

// What a test does with the box, the text and the cursors is written as in a session.
function follow(name, editor, state) {
	const { searchString, replaceString, isRegex, wholeWord, matchCase, preserveCase, loop, searchScope } = state;
	const first = { searchString, replaceString, isRegex, wholeWord, matchCase, preserveCase, loop };
	const model = editor.getModel(), record = { seed: 0, name, text: model.getValue(), limit: 19999, moves: true, steps: [] };
	if (record.text === '') { return undefined; }
	state.change({ searchString: '', searchScope: null }, false);
	// A session starts with the cursor at the start.
	const selections = editor.getSelections();
	editor.setPosition(new Position(1, 1));
	return find => {
		const session = new Session(0, editor, record, state, find);
		editor.setSelections(selections);
		let depth = 0;
		const watch = (from, method, write) => {
			const real = from[method].bind(from);
			from[method] = (...args) => {
				depth++;
				try { real(...args); } finally { depth--; }
				if (depth === 0 && !session.isOver) { write(...args); }
			};
		};
		watch(state, 'change', (change, moves) => {
			if ('searchScope' in change) { session.write('scopes', [change.searchScope?.map(session.spanOf) ?? null, moves]); }
			if (Object.keys(change).some(key => key !== 'searchScope')) { session.writeChange(moves); }
		});
		session.write('select', [session.now().cursors]);
		if (searchScope !== null) { state.change({ searchScope }, false); }
		state.change(first, false);
		watch(editor, 'setPosition', () => session.write('select', [session.now().cursors]));
		watch(editor, 'setSelection', () => session.write('select', [session.now().cursors]));
		watch(editor, 'trigger', (source, handler, { position }) => {
			if (handler !== CoreNavigationCommands.MoveTo.id) { throw new Error(handler); }
			session.write('move', [session.byteOf(position)]);
		});
		// Another text in the same model takes all the matches away. Here it is another document.
		watch(model, 'setValue', () => { session.isOver = true; });
		watch(find, 'moveToNextMatch', () => session.write('next', []));
		watch(find, 'moveToPrevMatch', () => session.write('previous', []));
		watch(find, 'replace', () => session.write('replace', []));
		watch(find, 'replaceAll', () => {
			// Then the cursor goes to another place: see `step`.
			session.isOnlyText = session.known.count >= 1000;
			session.write('replaceAll', []);
		});
		watch(find, 'selectAllMatches', () => session.write('selectAll', []));
		const dispose = find.dispose.bind(find);
		find.dispose = () => { session.isOver = true; dispose(); };
		records.push(record);
	};
}

const records = [], tests = [], setups = [], teardowns = [];
globalThis.suite = (name, body) => body();
globalThis.test = (name, body) => tests.push([name, body]);
globalThis.setup = body => setups.push(body);
globalThis.teardown = body => teardowns.push(body);
await monaco(vscode, 'contrib/find/test/browser/findModel.test.js');
for (const [name, body] of tests) {
	beforeSet((editor, state) => follow(name, editor, state));
	setups.forEach(setup => setup());
	body();
	teardowns.forEach(teardown => teardown.call({ currentTest: { state: 'passed' } }));
}
beforeSet(null);
// Each one runs twice, the second time with its text in several pieces.
lines.push(...new Set(records.map(record => JSON.stringify(record))));
console.log(`${tests.length} tests of Monaco, ${lines.length} recorded`);

const wanted = lines.length + Number(count);
for (let seed = Number(firstSeed); lines.length < wanted; seed++) {
	const random = seeded(seed);
	const record = { seed, text: linesOf(random, random(5) === 0 ? 40 : 9), limit: random(4) === 0 ? 1 + random(6) : 19999, moves: random(6) > 0, steps: [] };
	limitSet(limit = record.limit);
	withTestCodeEditor(record.text, {}, editor => {
		const session = new Session(seed, editor, record);
		try {
			for (let left = 10 + random(40); left > 0 && !session.isOver; left--) { session.step(); }
		} finally { session.dispose(); }
	});
	lines.push(JSON.stringify(record));
}
fs.writeFileSync(output, lines.join('\n') + '\n');
console.log(`${lines.length} sessions`);
