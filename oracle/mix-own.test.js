// Whole sessions of editing: typing, moving, selecting, deleting, the clipboard, compositions, undo and the actions about
// lines, words and comments, mixed by chance, in a language with colours, pairs, comments and rules of indentation, or in
// plain text. `cursor.mjs` runs them in Monaco as if they were its own tests. They assert nothing: Monaco decides, and the
// steps say what it did. They avoid the rows of `docs/DIVERGENCES.md`, which have tests of their own.
import { DisposableStore } from '/out/vs/base/common/lifecycle.js';
import { Selection } from '/out/vs/editor/common/core/selection.js';
import { InputMode } from '/out/vs/editor/common/inputMode.js';
import { EncodedTokenizationResult, TokenizationRegistry } from '/out/vs/editor/common/languages.js';
import { IndentAction } from '/out/vs/editor/common/languages/languageConfiguration.js';
import { ILanguageService } from '/out/vs/editor/common/languages/language.js';
import { ILanguageConfigurationService } from '/out/vs/editor/common/languages/languageConfigurationRegistry.js';
import { createCodeEditorServices, instantiateTestCodeEditor } from '/out/vs/editor/test/browser/testCodeEditor.js';
import { instantiateTextModel } from '/out/vs/editor/test/common/testTextModel.js';
import { javascriptIndentationRules } from '/out/vs/editor/test/common/modes/supports/indentationRules.js';
import { javascriptOnEnterRules } from '/out/vs/editor/test/common/modes/supports/onEnterRules.js';
import { CoreEditingCommands, CoreNavigationCommands } from '/out/vs/editor/browser/coreCommands.js';
import { SingleModelEditStackData } from '/out/vs/editor/common/model/editStack.js';
import { IUndoRedoService } from '/out/vs/platform/undoRedo/common/undoRedo.js';
import { EditorExtensionsRegistry } from '/out/vs/editor/browser/editorExtensions.js';
import '/out/vs/editor/contrib/wordOperations/browser/wordOperations.js';
import '/out/vs/editor/contrib/wordPartOperations/browser/wordPartOperations.js';
import '/out/vs/editor/contrib/linesOperations/browser/linesOperations.js';
import '/out/vs/editor/contrib/caretOperations/browser/caretOperations.js';
import '/out/vs/editor/contrib/comment/browser/comment.js';
import '/out/vs/editor/contrib/lineSelection/browser/lineSelection.js';
import '/out/vs/editor/contrib/multicursor/browser/multicursor.js';

// `own:mix-own?PART/PARTS/SEED/EACH/MORE/INSIDE`, as `snippet-own.test.js`.
const [part, parts, seed = 0, each = 60, isMore = 0, isInside = 0] = (new URL(import.meta.url).search.slice(1) || '0/1').split('/').map(Number);

const chance = seed => {
	let state = seed;
	return limit => {
		state = (Math.imul(state, 1103515245) + 12345) >>> 0;
		return (state >>> 8) % limit;
	};
};
const of = (next, list) => list[next(list.length)];

const pairs = {
	brackets: [['{', '}'], ['[', ']'], ['(', ')']],
	comments: { lineComment: '//', blockComment: ['/*', '*/'] },
	autoClosingPairs: [
		{ open: '{', close: '}' }, { open: '[', close: ']' }, { open: '(', close: ')' },
		{ open: '\'', close: '\'', notIn: ['string', 'comment'] }, { open: '"', close: '"', notIn: ['string'] },
		{ open: '`', close: '`', notIn: ['string', 'comment'] }, { open: '/**', close: ' */', notIn: ['string'] },
	],
	surroundingPairs: [
		{ open: '{', close: '}' }, { open: '[', close: ']' }, { open: '(', close: ')' }, { open: '\'', close: '\'' }, { open: '"', close: '"' },
	],
};

// The state of a line is what it starts inside of: nothing, `/*` or a template.
class State {
	constructor(inside) { this.inside = inside; }
	clone() { return this; }
	equals(other) { return other instanceof State && other.inside === this.inside; }
}
const lexemes = [ // The kind of each: 1 is a comment, 2 a string and 3 a regular expression.
	[/^\/\/.*/, 1], [/^\/\*/, 1, '*/'], [/^`/, 2, '`'], [/^'(?:[^'\\]|\\.)*(?:'|$)/, 2], [/^"(?:[^"\\]|\\.)*(?:"|$)/, 2],
	[/^\/(?:[^/\\* ]|\\.)+\//, 3], [/^[^/'"`]+/, 0], [/^./u, 0],
];
function kindsOf(line, inside) {
	const tokens = [];
	const add = (length, kind) => {
		const last = tokens.at(-1);
		if (last?.kind === kind) { last.length += length; } else { tokens.push({ length, kind }); }
		line = line.slice(length);
	};
	while (line.length > 0) {
		if (inside !== '') {
			const end = line.indexOf(inside);
			const kind = inside === '`' ? 2 : 1;
			if (end === -1) { add(line.length, kind); } else { add(end + inside.length, kind); inside = ''; }
			continue;
		}
		const [pattern, kind, opens] = lexemes.find(([one]) => one.test(line));
		add(line.match(pattern)[0].length, kind);
		inside = opens ?? '';
	}
	return [tokens, inside];
}

// A language with others inside, as HTML with its scripts: what goes between `<<` and `>>` is of `ownMix`, in one line or in
// many. Each one has rules of Enter and brackets that the other one does not have.
const outerPairs = {
	brackets: [['{', '}'], ['<', '>']],
	comments: { blockComment: ['<!--', '-->'] },
	autoClosingPairs: [{ open: '{', close: '}' }, { open: '(', close: ')' }, { open: '"', close: '"', notIn: ['string'] }],
	surroundingPairs: [{ open: '<', close: '>' }, { open: '"', close: '"' }],
	onEnterRules: [
		{ beforeText: /<\w+>$/, afterText: /^<\/\w+>/, action: { indentAction: IndentAction.IndentOutdent } },
		{ beforeText: /<\w+>$/, action: { indentAction: IndentAction.Indent } },
		{ beforeText: /^\s*- /, action: { indentAction: IndentAction.None, appendText: '- ' } },
		{ beforeText: /^\s*\+/, previousLineText: /^\s*\+/, action: { indentAction: IndentAction.None, appendText: '+ ' } },
		{ beforeText: /\($/, afterText: /^$/, action: { indentAction: IndentAction.Outdent } },
	],
};
const outerIndentation = {
	increaseIndentPattern: /(<\w+>|\{)$/,
	decreaseIndentPattern: /^\s*(<\/\w+>|\}|\))/,
	indentNextLinePattern: /^\s*- .*:$/,
};
class OuterState {
	constructor(isInner, inside) { this.isInner = isInner; this.inside = inside; }
	clone() { return this; }
	equals(other) { return other instanceof OuterState && other.isInner === this.isInner && other.inside === this.inside; }
}
const outerLexemes = [[/^<!--.*?(?:-->|$)/, 1], [/^"[^"]*(?:"|$)/, 2], [/^[^<"]+/, 0], [/^./u, 0]];
function outerKindsOf(line, { isInner, inside }) {
	const tokens = [];
	while (line.length > 0) {
		const end = line.indexOf(isInner ? '>>' : '<<');
		const part = end === -1 ? line : line.slice(0, end);
		if (isInner) {
			const [found, after] = kindsOf(part, inside);
			tokens.push(...found.map(one => ({ ...one, isInner })));
			inside = after;
		} else {
			for (let rest = part; rest.length > 0;) {
				const [pattern, kind] = outerLexemes.find(([one]) => one.test(rest));
				const length = rest.match(pattern)[0].length;
				tokens.push({ length, kind, isInner });
				rest = rest.slice(length);
			}
		}
		if (end === -1) { break; }
		tokens.push({ length: 2, kind: 0, isInner: false });
		line = line.slice(end + 2);
		isInner = !isInner;
		inside = '';
	}
	return [tokens, new OuterState(isInner, inside)];
}

function colourOuter(services, disposables, hasIndentation) {
	services.invokeFunction(accessor => {
		const languages = accessor.get(ILanguageService);
		disposables.add(languages.registerLanguage({ id: 'ownOuter' }));
		disposables.add(accessor.get(ILanguageConfigurationService).register('ownOuter',
			hasIndentation ? { ...outerPairs, indentationRules: outerIndentation } : outerPairs));
		const [outer, inner] = ['ownOuter', 'ownMix'].map(id => languages.languageIdCodec.encodeLanguageId(id));
		disposables.add(TokenizationRegistry.register('ownOuter', {
			getInitialState: () => new OuterState(false, ''),
			tokenize: undefined,
			tokenizeEncoded(line, hasEOL, state) {
				const [tokens, after] = outerKindsOf(line, state);
				const result = new Uint32Array(2 * tokens.length);
				let start = 0;
				for (const [index, { length, kind, isInner }] of tokens.entries()) {
					result[2 * index] = start;
					result[2 * index + 1] = (isInner ? inner : outer) | (kind << 8) | (kind === 0 ? 1024 : 0);
					start += length;
				}
				return new EncodedTokenizationResult(result, [], after);
			},
		}));
	});
}

function colour(services, disposables, hasIndentation) {
	services.invokeFunction(accessor => {
		const languages = accessor.get(ILanguageService);
		if (isInside === 2) { return; } // Nobody knows the one inside: its tokens are of the null language.
		disposables.add(languages.registerLanguage({ id: 'ownMix' }));
		disposables.add(accessor.get(ILanguageConfigurationService).register('ownMix', {
			...pairs, ...(hasIndentation ? { indentationRules: javascriptIndentationRules } : {}), onEnterRules: javascriptOnEnterRules,
		}));
		const language = languages.languageIdCodec.encodeLanguageId('ownMix');
		disposables.add(TokenizationRegistry.register('ownMix', {
			getInitialState: () => new State(''),
			tokenize: undefined,
			tokenizeEncoded(line, hasEOL, state) {
				const [tokens, inside] = kindsOf(line, state.inside);
				const result = new Uint32Array(2 * tokens.length);
				let start = 0;
				for (const [index, { length, kind }] of tokens.entries()) {
					result[2 * index] = start;
					result[2 * index + 1] = language | (kind << 8) | (kind === 0 ? 1024 : 0);
					start += length;
				}
				return new EncodedTokenizationResult(result, [], new State(inside));
			},
		}));
	});
}

// ----------------------------------------------------------------------------------------------- Texts

const codes = ['function f() {', '}', 'if (a)', 'x;', '', 'a = [', '];', 'g(', ');', 'fooBar', '/*', ' * c', ' */', '// {', 'y = () =>',
	'z = \'s\'', '} else {', 'w = { k: 1 }', 'for (;;) {', '})', '/** d */', '`t', 'case 1:', 'é 😀 ñ', 'a_b cD', '"q"', '/r\\/e/'];
const blanks = ['', '', ' ', '  ', '    ', '\t', '\t ', ' \t', '\t\t'];
const typed = ['a', 'b', 'x', ' ', ' ', '\n', '\n', '(', ')', '[', ']', '{', '}', '\'', '"', '`', '/', '*', ';', '.', '=', 'é', '😀', '1',
	'if (', '/**', '//', 'ab', ' {\n', '\t'];
const pasted = ['x', 'one\ntwo', 'line\n', '\n', ' {\n\ty\n}', 'é😀', '  a\n b\n\tc', '(', 'a\nb\nc'];

// With one language inside of another, also these, as many times as the others.
const outerCodes = ['<a>', '</a>', '<a></a>', '- one', '+ two', '{', '(', '<<', '<<', '>>', '>>', '<<{', '} >>', '<a><<f({', '})>></a>', 'x << /** >> y',
	'<< /**', ' */ >>', '- << [ >>', '>> <<', '<!-- { -->', '"{"', '<<`t', '<<a = "(">>'];
const outerTyped = ['<<', '>>', '<a>', '</a>', '- ', '+ ', '<', '\n', '\n', '\n', '\n', '\n'];
if (isInside) { codes.push(...outerCodes); typed.push(...outerTyped); }

const codeOf = (next, most) => Array.from({ length: 1 + next(most) }, () => of(next, blanks) + of(next, codes));

// Between letters, never inside one.
function spotOf(model, next) {
	const line = 1 + next(model.getLineCount());
	const letters = [...model.getLineContent(line)];
	const at = next(3) === 0 ? letters.length : next(letters.length + 1);
	return [line, 1 + letters.slice(0, at).join('').length];
}

// ----------------------------------------------------------------------------------------------- Steps

const editorActions = ['copyLinesUpAction', 'copyLinesDownAction', 'duplicateSelection', 'moveLinesUpAction', 'moveLinesDownAction',
	'deleteLines', 'indentLines', 'outdentLines', 'insertLineBefore', 'insertLineAfter', 'joinLines', 'commentLine', 'addCommentLine',
	'removeCommentLine', 'blockComment', 'insertCursorAbove', 'insertCursorBelow', 'transformToUppercase', 'transformToLowercase',
	'removeDuplicateLines', 'reverseLines'].map(id => `editor.action.${id}`).concat(['deleteAllLeft', 'deleteAllRight', 'expandLineSelection']);
// With a fifth number, also these, many times: the sessions that were recorded before do not have them.
const moreActions = ['insertCursorAtEndOfEachLineSelected', 'addCursorsToBottom', 'addCursorsToTop', 'focusNextCursor', 'focusPreviousCursor']
	.map(id => `editor.action.${id}`).concat(['lineBreakInsert']).flatMap(id => [id, id, id]);
const words = ['cursorWordStartLeft', 'cursorWordEndLeft', 'cursorWordLeft', 'cursorWordStartRight', 'cursorWordEndRight',
	'cursorWordRight', 'cursorWordPartLeft', 'cursorWordPartRight'].flatMap(id => [id, `${id}Select`])
	.concat(['deleteWordStartLeft', 'deleteWordEndLeft', 'deleteWordLeft', 'deleteWordStartRight', 'deleteWordEndRight', 'deleteWordRight',
		'deleteWordPartLeft', 'deleteWordPartRight', 'deleteInsideWord']);
const moves = ['CursorLeft', 'CursorRight', 'CursorUp', 'CursorDown', 'CursorHome', 'CursorEnd', 'CursorLineStart', 'CursorLineEnd',
	'CursorTop', 'CursorBottom'].flatMap(name => [name, name, `${name}Select`])
	.concat(['SelectAll', 'CancelSelection', 'RemoveSecondaryCursors', 'CursorColumnSelectLeft', 'CursorColumnSelectRight',
		'CursorColumnSelectUp', 'CursorColumnSelectDown']);
function actionOf(id) {
	const action = [...EditorExtensionsRegistry.getEditorActions()].find(one => one.id === id);
	if (!action) { throw new Error(`Monaco has no ${id}`); }
	return action;
}
const missing = moves.find(name => !CoreNavigationCommands[name]);
if (missing) { throw new Error(`Monaco has no ${missing}`); }

// As the background tokenizer of Monaco leaves the text a moment later. A line that it has not reached has no rules of its
// language there, and here it has: `docs/DIVERGENCES.md`.
const colourAll = editor => {
	const model = editor.getModel();
	if (model.getLanguageId().startsWith('own')) { model.tokenization.forceTokenization(model.getLineCount()); }
};

// A command that changes no text is one more undo in Monaco, and it forgets the redo and the whitespace
// that Enter left: another row there. A session ends with one. Monaco keeps a group that ended as bytes.
const hasEmptyUndo = (editor, services) => services.get(IUndoRedoService).getElements(editor.getModel().uri).past
	.some(({ _data: data }) => (data instanceof ArrayBuffer ? SingleModelEditStackData.deserialize(data) : data)
		.changes.every(change => change.oldText === change.newText));

// Such a command still trims in Monaco the blank line that Enter left. With nothing else done, the same row is what it shows:
// the session is not recorded.
const trimmed = model => {
	const lines = model.getLinesContent();
	for (const line of model._trimAutoWhitespaceLines ?? []) {
		if (/^\s*$/.test(lines[line - 1] ?? '')) { lines[line - 1] = ''; }
	}
	return lines.join('\n');
};

const steps = {
	type(editor, next) {
		// A letter in each step: the recorder knows which tokens a step read until it changes the text.
		for (let count = 1 + next(4); count > 0; count--) {
			for (const text of of(next, typed)) {
				colourAll(editor);
				editor.trigger('keyboard', 'type', { text });
			}
		}
	},
	select(editor, next) {
		const model = editor.getModel();
		editor.setSelections(Array.from({ length: 1 + (next(3) === 0 ? next(4) : 0) }, () => {
			const start = spotOf(model, next);
			return new Selection(...start, ...(next(2) === 0 ? start : spotOf(model, next)));
		}));
	},
	move(editor, next) {
		const command = CoreNavigationCommands[of(next, moves)];
		for (let count = 1 + next(3); count > 0; count--) { editor.runCommand(command, {}); }
	},
	erase(editor, next) {
		const command = next(3) === 0 ? CoreEditingCommands.DeleteRight : CoreEditingCommands.DeleteLeft;
		for (let count = 1 + next(4); count > 0; count--) { command.runEditorCommand(null, editor, null); }
	},
	tab(editor, next) { (next(3) === 0 ? CoreEditingCommands.Outdent : CoreEditingCommands.Tab).runEditorCommand(null, editor, null); },
	word(editor, next, services) {
		const id = of(next, words);
		const command = EditorExtensionsRegistry.getEditorCommand(id);
		services.invokeFunction(accessor => command ? command.runEditorCommand(accessor, editor, null) : actionOf(id).run(accessor, editor, {}));
	},
	action(editor, next, services) {
		const id = of(next, isMore ? [...editorActions, ...moreActions] : editorActions);
		if (id === 'lineBreakInsert') { CoreEditingCommands.LineBreakInsert.runEditorCommand(null, editor, null); return; }
		const action = actionOf(id);
		// Monaco throws when the edits of its cursors overlap, and changes nothing.
		try { services.invokeFunction(accessor => action.run(accessor, editor, {})); }
		catch (error) { if (!String(error).includes('Overlapping ranges')) { throw error; } }
	},
	paste(editor, next) {
		const count = editor.getSelections().length;
		const isLine = next(5) === 0;
		const multicursorText = count > 1 && next(2) === 0 ? Array.from({ length: count }, () => of(next, pasted)) : null;
		const text = multicursorText ? multicursorText.join('\n') : of(next, pasted);
		editor.trigger('keyboard', 'paste', { text: isLine ? 'whole line\n' : text, pasteOnNewLine: isLine, multicursorText: isLine ? null : multicursorText });
	},
	cut(editor) { editor.trigger('keyboard', 'cut', null); },
	compose(editor, next) {
		const view = editor.getViewModel();
		view.startComposition();
		let before = 0;
		for (let count = 1 + next(3); count > 0; count--) {
			const text = of(next, ['a', '´', 'ñ', 'か', 'かん', '"', '(']);
			view.compositionType(text, before, 0, 0, 'keyboard');
			before = text.length;
		}
		view.endComposition('keyboard');
	},
	undo(editor, next) {
		for (let count = 1 + next(3); count > 0; count--) { CoreEditingCommands.Undo.runEditorCommand(null, editor, null); }
		if (next(3) === 0) { CoreEditingCommands.Redo.runEditorCommand(null, editor, null); }
	},
	redo(editor) { CoreEditingCommands.Redo.runEditorCommand(null, editor, null); },
};
// How often each one goes.
const often = Object.entries({ type: 9, select: 4, move: 5, erase: 3, tab: 2, word: 3, action: 5, paste: 2, cut: 1, compose: 1, undo: 2, redo: 1 })
	.flatMap(([name, times]) => Array(times).fill(name));

function session(next) {
	const disposables = new DisposableStore();
	const services = createCodeEditorServices(disposables);
	try {
		const isCode = isInside || next(4) !== 0;
		if (isCode) { colour(services, disposables, !isInside || next(4) !== 0); }
		if (isInside) { colourOuter(services, disposables, next(2) === 0); }
		const tabSize = of(next, [2, 4, 4, 8]);
		const model = disposables.add(instantiateTextModel(services, codeOf(next, 7).join('\n'), isInside ? 'ownOuter' : isCode ? 'ownMix' : undefined, {
			insertSpaces: next(3) !== 0, tabSize, indentSize: next(4) === 0 ? of(next, [2, 4]) : tabSize, detectIndentation: false,
			trimAutoWhitespace: next(4) !== 0,
		}));
		const options = { autoIndent: of(next, ['full', 'full', 'full', 'advanced', 'brackets', 'keep', 'none']) };
		if (next(4) === 0) { options.autoClosingBrackets = options.autoClosingQuotes = of(next, ['always', 'beforeWhitespace', 'never']); }
		if (next(5) === 0) { options.autoSurround = of(next, ['quotes', 'brackets', 'never']); }
		if (next(5) === 0) { options.stickyTabStops = true; }
		if (next(5) === 0) { options.useTabStops = false; }
		if (next(5) === 0) { options.multiCursorPaste = 'full'; }
		const editor = disposables.add(instantiateTestCodeEditor(services, model, options));
		for (let count = 6 + next(12); count > 0; count--) {
			colourAll(editor);
			const name = of(next, often);
			const before = model.getLinesContent().join('\n'), wanted = trimmed(model);
			steps[name](editor, next, services);
			if (wanted !== before && model.getLinesContent().join('\n') === wanted) { throw new Error('It only trimmed'); }
			if (hasEmptyUndo(editor, services)) { break; }
		}
	} finally {
		InputMode.setInputMode('insert');
		disposables.dispose();
	}
}

suite(isInside === 2 ? 'Blinky: mix with an unknown language inside' : isInside ? 'Blinky: mix with a language inside' : isMore ? 'Blinky: more mix' : 'Blinky: mix', () => {
	for (let index = 0; index < each; index++) {
		if (index % parts === part) { test(`mix ${index}`, () => session(chance(seed + 500009 + index * 7919))); }
	}
});
