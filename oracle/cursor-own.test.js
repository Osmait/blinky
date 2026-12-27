// Cases that the tests of Monaco leave out, run in Monaco by `cursor.mjs` as if they were its own, so that what they do
// is recorded like the rest. They assert nothing: Monaco decides, and the steps say what it did.
import { DisposableStore } from '/out/vs/base/common/lifecycle.js';
import { Selection } from '/out/vs/editor/common/core/selection.js';
import { InputMode } from '/out/vs/editor/common/inputMode.js';
import { ILanguageService } from '/out/vs/editor/common/languages/language.js';
import { ILanguageConfigurationService } from '/out/vs/editor/common/languages/languageConfigurationRegistry.js';
import { createCodeEditorServices, instantiateTestCodeEditor } from '/out/vs/editor/test/browser/testCodeEditor.js';
import { instantiateTextModel } from '/out/vs/editor/test/common/testTextModel.js';
import {
	CursorWordAccessibilityLeft, CursorWordAccessibilityRight, CursorWordLeft, DeleteInsideWord,
} from '/out/vs/editor/contrib/wordOperations/browser/wordOperations.js';
import { DeleteWordPartLeft } from '/out/vs/editor/contrib/wordPartOperations/browser/wordPartOperations.js';
import {
	CamelCaseAction, KebabCaseAction, LowerCaseAction, PascalCaseAction, SnakeCaseAction, TitleCaseAction,
	TrimTrailingWhitespaceAction, UpperCaseAction,
} from '/out/vs/editor/contrib/linesOperations/browser/linesOperations.js';
import { EditorExtensionsRegistry } from '/out/vs/editor/browser/editorExtensions.js';
import '/out/vs/editor/contrib/comment/browser/comment.js';
import { AutoIndentOnPaste } from '/out/vs/editor/contrib/indentation/browser/indentation.js';
import { Range } from '/out/vs/editor/common/core/range.js';
import { javascriptIndentationRules } from '/out/vs/editor/test/common/modes/supports/indentationRules.js';
import { CoreEditingCommands, CoreNavigationCommands } from '/out/vs/editor/browser/coreCommands.js';
import { CursorRedo, CursorUndo, CursorUndoRedoController } from '/out/vs/editor/contrib/cursorUndo/browser/cursorUndo.js';
import {
	AddSelectionToNextFindMatchAction, AddSelectionToPreviousFindMatchAction, MoveSelectionToNextFindMatchAction,
	MoveSelectionToPreviousFindMatchAction, MultiCursorSelectionController, SelectHighlightsAction,
} from '/out/vs/editor/contrib/multicursor/browser/multicursor.js';
import { CommonFindController } from '/out/vs/editor/contrib/find/browser/findController.js';
import { ServiceCollection } from '/out/vs/platform/instantiation/common/serviceCollection.js';
import { IStorageService, InMemoryStorageService } from '/out/vs/platform/storage/common/storage.js';

const pairs = {
	brackets: [['(', ')'], ['[', ']'], ['{', '}']],
	autoClosingPairs: [
		{ open: '(', close: ')' }, { open: '[', close: ']' }, { open: '{', close: '}' },
		{ open: '\'', close: '\'', notIn: ['string', 'comment'] }, { open: '"', close: '"', notIn: ['string'] },
	],
	surroundingPairs: [{ open: '(', close: ')' }, { open: '\'', close: '\'' }, { open: '"', close: '"' }],
};

// An editor on a text in a language with pairs, with its options.
function using(text, options, run) {
	const disposables = new DisposableStore();
	const services = createCodeEditorServices(disposables);
	services.invokeFunction(accessor => {
		disposables.add(accessor.get(ILanguageService).registerLanguage({ id: 'ownPairs' }));
		disposables.add(accessor.get(ILanguageConfigurationService).register('ownPairs', pairs));
	});
	const model = disposables.add(instantiateTextModel(services, text, 'ownPairs'));
	const editor = disposables.add(instantiateTestCodeEditor(services, model, options));
	try { run(editor.getViewModel(), editor, services); }
	finally {
		InputMode.setInputMode('insert');
		disposables.dispose();
	}
}

function compose(view, ...types) {
	view.startComposition();
	for (const [text, before, after, moved] of types) { view.compositionType(text, before, after, moved, 'keyboard'); }
	view.endComposition('keyboard');
}

suite('Blinky: composition', () => {

	test('a closing character that a composition writes goes over the one the editor closed', () => {
		using('x', {}, view => {
			view.setSelections('test', [new Selection(1, 2, 1, 2)]);
			view.type('(', 'keyboard');
			compose(view, [')', 0, 0, 0]);
		});
	});

	test('a closing character goes over any, with autoClosingOvertype always', () => {
		using('a)', { autoClosingOvertype: 'always' }, view => {
			view.setSelections('test', [new Selection(1, 2, 1, 2)]);
			compose(view, [')', 0, 0, 0]);
		});
	});

	test('an open bracket that a composition writes closes its pair', () => {
		using('a b', {}, view => {
			view.setSelections('test', [new Selection(1, 2, 1, 2), new Selection(1, 4, 1, 4)]);
			compose(view, ['(', 0, 0, 0]);
		});
	});

	test('a quote that a composition writes over a selection surrounds it, at two cursors', () => {
		using('one two', {}, view => {
			view.setSelections('test', [new Selection(1, 1, 1, 4), new Selection(1, 5, 1, 8)]);
			compose(view, ['\'', 0, 0, 0]);
		});
	});

	test('the cursor ends where positionDelta says, inside the text and past it', () => {
		using('abcd\n😀x', {}, view => {
			view.setSelections('test', [new Selection(1, 3, 1, 3)]);
			view.startComposition();
			view.compositionType('xy', 0, 0, -1, 'keyboard');
			view.compositionType('xyz', 1, 0, -4, 'keyboard');
			view.compositionType('', 0, 0, 2, 'keyboard');
			view.compositionType('', 0, 0, -9, 'keyboard');
			view.endComposition('keyboard');
			view.setSelections('test', [new Selection(2, 4, 1, 4)]);
			view.setSelections('test', [new Selection(2, 4, 2, 4)]);
			compose(view, ['q', 0, 0, -2], ['', 0, 0, 1]);
		});
	});

	test('a composition that only moves goes from the cursor of each selection, and selects nothing', () => {
		using('abcdefghij\n😀klm', {}, view => {
			const several = () => view.setSelections('test', [new Selection(1, 1, 1, 4), new Selection(1, 6, 1, 6),
				new Selection(1, 10, 1, 8), new Selection(2, 1, 2, 4)]);
			for (const moved of [1, -1, 2, -9]) {
				several();
				compose(view, ['', 0, 0, moved]);
			}
			several();
			compose(view, ['x', 0, 0, 0]);
		});
	});

	test('the units before and after that a composition takes stop at the ends of the line', () => {
		using('ab\ncd😀e', {}, view => {
			view.setSelections('test', [new Selection(2, 3, 2, 3)]);
			compose(view, ['x', 5, 0, 0], ['y', 0, 1, 0], ['z', 0, 9, 0]);
		});
	});

	test('in overtype, what a composition writes takes the place of what follows, and only there', () => {
		using('aa\nabcdef', {}, view => {
			InputMode.setInputMode('overtype');
			view.setSelections('test', [new Selection(1, 2, 1, 2)]);
			compose(view, ['a', 0, 0, 0]);
			view.setSelections('test', [new Selection(2, 2, 2, 2)]);
			compose(view, ['xy', 0, 0, 0]);
			view.setSelections('test', [new Selection(2, 2, 2, 2)]);
			view.startComposition();
			view.type('k', 'keyboard');
			view.type('\n', 'keyboard');
			view.endComposition('keyboard');
		});
	});

	test('a composition from a selection over two lines, or not from the keyboard, has no interceptors', () => {
		using('ab\n', {}, view => {
			view.setSelections('test', [new Selection(1, 3, 2, 1)]);
			view.startComposition();
			view.type('(', 'keyboard');
			view.endComposition('keyboard');
			view.setSelections('test', [new Selection(1, 4, 1, 4)]);
			view.startComposition();
			view.compositionType('(', 0, 0, 0, 'keyboard');
			view.endComposition();
		});
	});
});

// A command of `wordOperations.ts`, as its tests run it.
function word(services, editor, command, times = 1) {
	for (let i = 0; i < times; i++) {
		services.invokeFunction(accessor => command.runEditorCommand ? command.runEditorCommand(accessor, editor, null) : command.run(accessor, editor, null));
	}
}

suite('Blinky: words', () => {

	test('a separator of one unit before a word is passed over, one of two units is not', () => {
		using('foo\u2192bar foo\u{1F600}bar', { wordSeparators: '\u2192\u{1F600}' }, (view, editor, services) => {
			view.setSelections('test', [new Selection(1, 17, 1, 17)]);
			word(services, editor, new CursorWordLeft(), 6);
		});
	});

	test('the moves for accessibility take the usual separators', () => {
		using('foo.bar baz(qux)', { wordSeparators: '' }, (view, editor, services) => {
			view.setSelections('test', [new Selection(1, 1, 1, 1)]);
			word(services, editor, new CursorWordAccessibilityRight(), 4);
			word(services, editor, new CursorWordAccessibilityLeft(), 4);
		});
	});

	test('deleteInsideWord between blanks deletes them all', () => {
		using('  a\n b  c ', {}, (view, editor, services) => {
			view.setSelections('test', [new Selection(1, 2, 1, 2)]);
			word(services, editor, new DeleteInsideWord());
			view.setSelections('test', [new Selection(2, 4, 2, 4)]);
			word(services, editor, new DeleteInsideWord());
			view.setSelections('test', [new Selection(2, 4, 2, 4)]);
			word(services, editor, new DeleteInsideWord());
		});
	});

	test('deleteWordPartLeft at the start of the text', () => {
		using('ab', {}, (view, editor, services) => {
			view.setSelections('test', [new Selection(1, 1, 1, 1)]);
			try { word(services, editor, new DeleteWordPartLeft()); } catch { /* What Monaco does is recorded. */ }
		});
	});
});

// Texts made by chance with letters whose case is not plain: `ß` is two in upper case, `İ` two in lower case, the sigma
// is final or not by the letters around it, `ǅ` is a title, `𐐨` is outside the BMP, and `ʰ`, `ͅ` and `ⓐ` have a case
// and are also skipped around a sigma. They are old enough to be the same in every version of Unicode.
const casePieces = ['a', 'b', 'Z', 'Q', 'x', 'Y', '_', '-', ' ', '\t', '.', '\'', '9', '1', 'ß', 'Σ', 'σ', 'İ', 'ǅ', '𐐨', '𐐀',
	'é', 'É', '\n', 'ﬃ', 'ʰ', '\u0345', 'ⓐ', '·', 'ab', 'Ab', 'AB', 'aB'];
const caseActions = [UpperCaseAction, LowerCaseAction, TitleCaseAction, SnakeCaseAction, CamelCaseAction, PascalCaseAction,
	KebabCaseAction];

function caseTexts(count, seed) {
	let state = seed;
	const next = limit => {
		state = (Math.imul(state, 1103515245) + 12345) >>> 0;
		return (state >>> 8) % limit;
	};
	return Array.from({ length: count }, () => {
		let text = '';
		for (let size = next(16); size > 0; size--) { text += casePieces[next(casePieces.length)]; }
		return [text, next(1000)];
	});
}

suite('Blinky: case', () => {
	for (const [index, [text, place]] of caseTexts(60, 7).entries()) {
		test(`case ${index}`, () => {
			for (const Action of caseActions) {
				using(text, {}, (view, editor) => {
					const model = editor.getModel();
					const last = model.getLineCount();
					editor.setSelection(new Selection(1, 1, last, model.getLineMaxColumn(last)));
					new Action().run(null, editor);
					// An empty selection takes the word around it. It is between two letters, never inside one.
					const line = 1 + place % last;
					const letters = [...model.getLineContent(line)];
					const column = 1 + letters.slice(0, place % (letters.length + 1)).join('').length;
					editor.setSelection(new Selection(line, column, line, column));
					new Action().run(null, editor);
				});
			}
		});
	}
});

// Languages with marks of comments: of lines and blocks, of lines at the start and blocks, and of blocks alone.
const commentLanguages = {
	ownComments: { comments: { lineComment: '//', blockComment: ['/*', '*/'] } },
	ownNoIndent: { comments: { lineComment: { comment: '#', noIndent: true }, blockComment: ['<!--', '-->'] } },
	ownBlocks: { comments: { blockComment: ['<!--', '-->'] } },
};
const commentPieces = ['a', 'b c', 'é', '😀', ' ', '  ', '\t', '//', '// ', '/*', '*/', '/* x */', '#', '# ', '<!--', '-->',
	'<!-- y -->', 'A'];
const commentActions = ['editor.action.commentLine', 'editor.action.addCommentLine', 'editor.action.removeCommentLine',
	'editor.action.blockComment'];

function commentCases(count, seed) {
	let state = seed;
	const next = limit => {
		state = (Math.imul(state, 1103515245) + 12345) >>> 0;
		return (state >>> 8) % limit;
	};
	return Array.from({ length: count }, () => {
		const lines = Array.from({ length: 1 + next(5) }, () => {
			let line = ['', ' ', '  ', '    ', '\t', ' \t', '\t  '][next(7)];
			for (let size = next(4); size > 0; size--) { line += commentPieces[next(commentPieces.length)]; }
			return line;
		});
		const ends = Array.from({ length: 2 * (1 + next(3)) }, () => [1 + next(lines.length), next(1000)]);
		return {
			text: lines.join('\n'), ends, language: Object.keys(commentLanguages)[next(3)],
			comments: { insertSpace: next(4) !== 0, ignoreEmptyLines: next(4) !== 0 },
		};
	});
}

suite('Blinky: comments', () => {
	for (const [index, { text, ends, language, comments }] of commentCases(80, 11).entries()) {
		test(`comments ${index}`, () => {
			for (const id of commentActions) {
				const disposables = new DisposableStore();
				const services = createCodeEditorServices(disposables);
				services.invokeFunction(accessor => {
					disposables.add(accessor.get(ILanguageService).registerLanguage({ id: language }));
					disposables.add(accessor.get(ILanguageConfigurationService).register(language, commentLanguages[language]));
				});
				const model = disposables.add(instantiateTextModel(services, text, language));
				const editor = disposables.add(instantiateTestCodeEditor(services, model, { comments }));
				try {
					// Columns between letters, never inside one.
					const spot = ([line, place]) => {
						const letters = [...model.getLineContent(line)];
						return [line, 1 + letters.slice(0, place % (letters.length + 1)).join('').length];
					};
					const selections = [];
					for (let at = 0; at < ends.length; at += 2) {
						selections.push(new Selection(...spot(ends[at]), ...spot(ends[at + 1])));
					}
					editor.setSelections(selections);
					const action = EditorExtensionsRegistry.getEditorActions().find(each => each.id === id);
					services.invokeFunction(accessor => action.run(accessor, editor));
				} finally { disposables.dispose(); }
			}
		});
	}
});

// Steps made by chance: moves, selections of one or more cursors, the same selections again, typing and deleting, and
// cursorUndo and cursorRedo, often, so that their stacks grow and empty.
function cursorUndoCases(count, seed) {
	let state = seed;
	const next = limit => {
		state = (Math.imul(state, 1103515245) + 12345) >>> 0;
		return (state >>> 8) % limit;
	};
	return Array.from({ length: count }, () => {
		const lines = Array.from({ length: 1 + next(4) }, () => ['', 'ab', 'abc def', '\tx', 'é😀z'][next(5)]);
		const steps = Array.from({ length: 4 + next(40) }, () => {
			const kind = next(16);
			if (kind < 4) { return ['move', next(6)]; }
			if (kind < 6) {
				return ['select', Array.from({ length: 1 + next(3) }, () => [1 + next(5), 1 + next(5), 1 + next(5), 1 + next(5)])];
			}
			if (kind === 6) { return ['same']; }
			if (kind === 7) { return [next(2) === 0 ? 'type' : 'delete']; }
			return [kind < 12 ? 'undo' : 'redo'];
		});
		return { text: lines.join('\n'), steps };
	});
}

const cursorUndoMoves = ['CursorLeft', 'CursorRight', 'CursorUp', 'CursorDown', 'CursorEnd', 'CursorHomeSelect'];

suite('Blinky: cursor undo', () => {
	for (const [index, { text, steps }] of cursorUndoCases(60, 13).entries()) {
		test(`cursor undo ${index}`, () => {
			using(text, {}, (view, editor) => {
				editor.registerAndInstantiateContribution(CursorUndoRedoController.ID, CursorUndoRedoController);
				const model = editor.getModel();
				// A place made valid by the model, as the app would give it.
				const valid = (line, column) => model.validatePosition({ lineNumber: line, column });
				for (const [kind, what] of steps) {
					if (kind === 'move') { editor.runCommand(CoreNavigationCommands[cursorUndoMoves[what]], {}); }
					if (kind === 'select') {
						editor.setSelections(what.map(([a, b, c, d]) => {
							const start = valid(a, b);
							const end = valid(c, d);
							return new Selection(start.lineNumber, start.column, end.lineNumber, end.column);
						}));
					}
					if (kind === 'same') { editor.setSelections(editor.getSelections()); }
					if (kind === 'type') { editor.trigger('test', 'type', { text: 'q' }); }
					if (kind === 'delete') { editor.runCommand(CoreEditingCommands.DeleteLeft, {}); }
					if (kind === 'undo') { new CursorUndo().run(null, editor, {}); }
					if (kind === 'redo') { new CursorRedo().run(null, editor, {}); }
				}
			});
		});
	}
});


// Lines with blanks at their ends, or only blanks, and cursors on them, some at their ends; for a save, the blanks
// before each cursor stay.
function trimCases(count, seed) {
	let state = seed;
	const next = limit => {
		state = (Math.imul(state, 1103515245) + 12345) >>> 0;
		return (state >>> 8) % limit;
	};
	const pieces = ['a', 'é', '😀', ' ', '  ', '\t', ' \t ', 'b c', '\u00a0', '\u3000'];
	return Array.from({ length: count }, () => {
		const lines = Array.from({ length: 1 + next(6) }, () => {
			let line = '';
			for (let size = next(5); size > 0; size--) { line += pieces[next(pieces.length)]; }
			return line;
		});
		const ends = Array.from({ length: 2 * (1 + next(4)) }, () => [1 + next(lines.length), next(1000)]);
		return { text: lines.join(['\n', '\r\n'][next(2)]), ends, isSave: next(2) === 0 };
	});
}

suite('Blinky: trim', () => {
	for (const [index, { text, ends, isSave }] of trimCases(80, 17).entries()) {
		test(`trim ${index}`, () => {
			using(text, {}, (view, editor, services) => {
				const model = editor.getModel();
				// Columns between letters, never inside one, or at the end of the line.
				const spot = ([line, place]) => {
					const letters = [...model.getLineContent(line)];
					const at = place % 3 === 0 ? letters.length : place % (letters.length + 1);
					return [line, 1 + letters.slice(0, at).join('').length];
				};
				const selections = [];
				for (let at = 0; at < ends.length; at += 2) {
					selections.push(new Selection(...spot(ends[at]), ...spot(ends[at + 1])));
				}
				editor.setSelections(selections);
				const action = new TrimTrailingWhitespaceAction();
				services.invokeFunction(accessor => action.run(accessor, editor, isSave ? { reason: 'auto-save' } : {}));
			});
		});
	}
});

// Lines of code with any indentation, as a paste leaves them, and the rules of JavaScript of the tests of Monaco; the
// indentation of the model is spaces or tabs of several sizes.
function reindentCases(count, seed) {
	let state = seed;
	const next = limit => {
		state = (Math.imul(state, 1103515245) + 12345) >>> 0;
		return (state >>> 8) % limit;
	};
	const codes = ['function f() {', '}', 'if (a)', 'x;', '', 'a = [', '];', 'g(', ');', 'b', '/*', ' * c', ' */', '// {',
		'y = () =>', 'z', '} else {', 'w = { k: 1 }', 'for (;;) {', '})'];
	const blanks = ['', '', ' ', '  ', '    ', '\t', '\t ', ' \t', '\t\t'];
	return Array.from({ length: count }, () => {
		const lines = Array.from({ length: 1 + next(9) }, () => blanks[next(blanks.length)] + codes[next(codes.length)]);
		const ends = Array.from({ length: 2 * (1 + next(3)) }, () => [1 + next(lines.length), next(3) === 0 ? 1 : 1000]);
		return {
			text: lines.join('\n'), ends, insertSpaces: next(2) === 0, tabSize: [2, 4, 8][next(3)], indentSize: [2, 4][next(2)],
			id: next(2) === 0 ? 'editor.action.reindentlines' : 'editor.action.reindentselectedlines',
		};
	});
}

suite('Blinky: reindent', () => {
	for (const [index, { text, ends, insertSpaces, tabSize, indentSize, id }] of reindentCases(120, 19).entries()) {
		test(`reindent ${index}`, () => {
			const disposables = new DisposableStore();
			const services = createCodeEditorServices(disposables);
			services.invokeFunction(accessor => {
				disposables.add(accessor.get(ILanguageService).registerLanguage({ id: 'ownIndent' }));
				disposables.add(accessor.get(ILanguageConfigurationService).register('ownIndent', {
					brackets: [['{', '}'], ['[', ']'], ['(', ')']],
					comments: { lineComment: '//', blockComment: ['/*', '*/'] },
					indentationRules: javascriptIndentationRules,
				}));
			});
			const options = { insertSpaces, tabSize, indentSize, detectIndentation: false };
			const model = disposables.add(instantiateTextModel(services, text, 'ownIndent', options));
			const editor = disposables.add(instantiateTestCodeEditor(services, model, { autoIndent: 'full' }));
			try {
				const spot = ([line, column]) => [line, Math.min(column, model.getLineMaxColumn(line))];
				const selections = [];
				for (let at = 0; at < ends.length; at += 2) {
					selections.push(new Selection(...spot(ends[at]), ...spot(ends[at + 1])));
				}
				editor.setSelections(selections);
				const action = EditorExtensionsRegistry.getEditorActions().find(each => each.id === id);
				try {
					services.invokeFunction(accessor => action.run(accessor, editor));
				} catch (error) {
					// The edits of two selections that overlap: Monaco refuses them, and the step says that it threw.
					if (!String(error).includes('Overlapping ranges')) { throw error; }
				}
			} finally { disposables.dispose(); }
		});
	}
});

// A paste of a few lines of code with any indentation, at the start of a line, in its indentation or
// after its text, and then `trigger` of `AutoIndentOnPaste` on what it wrote, as `onDidPaste` does.
function pasteCases(count, seed) {
	let state = seed;
	const next = limit => {
		state = (Math.imul(state, 1103515245) + 12345) >>> 0;
		return (state >>> 8) % limit;
	};
	const codes = ['function f() {', '}', 'if (a)', 'x;', '', 'a = [', '];', 'g(', ');', 'b', '/*', ' * c', ' */', '// {',
		'y = () =>', 'z', '} else {', 'w = { k: 1 }', 'for (;;) {', '})'];
	const blanks = ['', '', ' ', '  ', '    ', '\t', '\t ', '\t\t'];
	const lines = count => Array.from({ length: count }, () => blanks[next(blanks.length)] + codes[next(codes.length)]);
	return Array.from({ length: count }, () => {
		const text = lines(1 + next(8));
		return {
			text: text.join('\n'), pasted: lines(1 + next(5)).join('\n') + (next(4) === 0 ? '\n' : ''),
			line: 1 + next(text.length), place: next(3), insertSpaces: next(2) === 0, tabSize: [2, 4, 8][next(3)],
			indentSize: [2, 4][next(2)], withinString: next(4) !== 0,
		};
	});
}

suite('Blinky: indentation of a paste', () => {
	for (const [index, { text, pasted, line, place, insertSpaces, tabSize, indentSize, withinString }] of pasteCases(150, 23).entries()) {
		test(`paste ${index}`, () => {
			const disposables = new DisposableStore();
			const services = createCodeEditorServices(disposables);
			services.invokeFunction(accessor => {
				disposables.add(accessor.get(ILanguageService).registerLanguage({ id: 'ownPaste' }));
				disposables.add(accessor.get(ILanguageConfigurationService).register('ownPaste', {
					brackets: [['{', '}'], ['[', ']'], ['(', ')']],
					comments: { lineComment: '//', blockComment: ['/*', '*/'] },
					indentationRules: javascriptIndentationRules,
				}));
			});
			const options = { insertSpaces, tabSize, indentSize, detectIndentation: false };
			const model = disposables.add(instantiateTextModel(services, text, 'ownPaste', options));
			const editor = disposables.add(instantiateTestCodeEditor(services, model, {
				autoIndent: 'full', autoIndentOnPasteWithinString: withinString,
			}));
			try {
				const controller = editor.registerAndInstantiateContribution(AutoIndentOnPaste.ID, AutoIndentOnPaste);
				const columns = [1, model.getLineFirstNonWhitespaceColumn(line) || model.getLineMaxColumn(line), model.getLineMaxColumn(line)];
				editor.setSelections([new Selection(line, columns[place], line, columns[place])]);
				const start = editor.getSelection().getStartPosition();
				editor.getViewModel().paste(pasted, false, undefined, 'keyboard');
				const end = editor.getSelection().getStartPosition();
				controller.trigger(new Range(start.lineNumber, start.column, end.lineNumber, end.column));
			} finally { disposables.dispose(); }
		});
	}
});

// A paste from the keyboard with `autoIndentOnPaste`, as `_paste` of the editor runs it: the paste,
// and then `trigger` from `onDidPaste`. The contribution is made first, and the option comes after,
// since it listens to changes of the options. A line copied whole goes above, so the place where the cursor was may be
// past the end of the line that is there now, or at another letter of it.
const linePastes = pasteCases(150, 31).map(one => ({
	...one, isLine: true, text: one.text.replaceAll(/[xz]/g, 'é😀'), pasted: one.pasted.split('\n')[0].replaceAll(/[abc]/g, '😀é') + '\n',
}));
suite('Blinky: paste from the keyboard', () => {
	for (const [index, { text, pasted, line, place, insertSpaces, tabSize, indentSize, isLine = false }] of
		[...pasteCases(60, 29), ...linePastes].entries()) {
		test(`keyboard paste ${index}`, () => {
			const disposables = new DisposableStore();
			const services = createCodeEditorServices(disposables);
			services.invokeFunction(accessor => {
				disposables.add(accessor.get(ILanguageService).registerLanguage({ id: 'ownPaste' }));
				disposables.add(accessor.get(ILanguageConfigurationService).register('ownPaste', {
					brackets: [['{', '}'], ['[', ']'], ['(', ')']],
					comments: { lineComment: '//', blockComment: ['/*', '*/'] },
					indentationRules: javascriptIndentationRules,
				}));
			});
			const options = { insertSpaces, tabSize, indentSize, detectIndentation: false };
			const model = disposables.add(instantiateTextModel(services, text, 'ownPaste', options));
			const editor = disposables.add(instantiateTestCodeEditor(services, model, { autoIndent: 'full' }));
			try {
				editor.registerAndInstantiateContribution(AutoIndentOnPaste.ID, AutoIndentOnPaste);
				editor.updateOptions({ autoIndentOnPaste: true });
				const columns = [1, model.getLineFirstNonWhitespaceColumn(line) || model.getLineMaxColumn(line), model.getLineMaxColumn(line)];
				editor.setSelections([new Selection(line, columns[place], line, columns[place])]);
				editor.trigger('keyboard', 'paste', { text: pasted, pasteOnNewLine: isLine, multicursorText: null, mode: null });
				// Undo of the indentation, and then of the paste: two groups.
				model.undo();
				model.undo();
			} finally { disposables.dispose(); }
		});
	}
});

// Texts of words in many cases, some whose lower case has another size or depends on what is around (the final sigma),
// with selections, find, the focus and the setting of matching, and the five commands of occurrences, by chance.
function occurrencesCases(count, seed) {
	let state = seed;
	const next = limit => {
		state = (Math.imul(state, 1103515245) + 12345) >>> 0;
		return (state >>> 8) % limit;
	};
	const words = ['foo', 'FOO', 'Foo', 'fooBar', 'ΣΑΣ', 'σας', 'σαΣ', 'İx', 'i̇x', 'ix', 'straße', 'STRASSE', 'ǅx', 'ǆx', 'a'];
	const gaps = [' ', ' ', '.', '\t', '', '-'];
	const modes = [undefined, 'findOptions', 'caseSensitive', 'caseInsensitive'];
	return Array.from({ length: count }, () => {
		const lines = Array.from({ length: 1 + next(6) }, () =>
			Array.from({ length: next(5) }, () => words[next(words.length)] + gaps[next(gaps.length)]).join(''));
		const steps = Array.from({ length: 3 + next(12) }, () => {
			const kind = next(24);
			if (kind >= 20) { return ['words', Array.from({ length: 2 + next(2) }, () => next(1000))]; }
			if (kind < 2) {
				const change = {};
				if (next(2) === 0) { change.matchCase = next(2) === 0; }
				if (next(2) === 0) { change.wholeWord = next(2) === 0; }
				if (next(3) === 0) { change.isRevealed = next(2) === 0; }
				if (next(3) === 0) { change.searchString = words[next(words.length)]; }
				return ['find', change];
			}
			if (kind < 5) {
				return ['select', Array.from({ length: 1 + next(3) }, () => [1 + next(6), 1 + next(12), 1 + next(6), 1 + next(12)])];
			}
			if (kind === 5) { return ['focus', next(3) !== 0]; }
			if (kind === 6) { return ['type']; }
			if (kind === 7) { return ['mode', modes[next(4)]]; }
			if (kind === 8) { return ['down']; }
			return ['action', next(5)];
		});
		return { text: lines.join('\n'), crlf: next(5) === 0, mode: modes[next(4)], focus: next(4) !== 0, steps };
	});
}

const occurrenceActions = [new AddSelectionToNextFindMatchAction(), new AddSelectionToPreviousFindMatchAction(),
	new MoveSelectionToNextFindMatchAction(), new MoveSelectionToPreviousFindMatchAction(), new SelectHighlightsAction()];

suite('Blinky: occurrences', () => {
	for (const [index, { text, crlf, mode, focus, steps }] of occurrencesCases(200, 31).entries()) {
		test(`occurrences ${index}`, () => {
			const disposables = new DisposableStore();
			const storage = disposables.add(new InMemoryStorageService());
			const services = createCodeEditorServices(disposables, new ServiceCollection([IStorageService, storage]));
			const model = disposables.add(instantiateTextModel(services, text, null, {}));
			const options = { hasTextFocus: focus };
			if (mode !== undefined) { options.selectedTextMatchMode = mode; }
			const editor = disposables.add(instantiateTestCodeEditor(services, model, options));
			try {
				if (crlf) { model.setEOL(1); }
				const find = editor.registerAndInstantiateContribution(CommonFindController.ID, CommonFindController);
				const controller = editor.registerAndInstantiateContribution(MultiCursorSelectionController.ID, MultiCursorSelectionController);
				disposables.add(controller);
				disposables.add(find);
				const valid = (line, column) => model.validatePosition({ lineNumber: line, column });
				for (const [kind, what] of steps) {
					if (kind === 'find') { find.getState().change(what, false); }
					if (kind === 'select') {
						editor.setSelections(what.map(([a, b, c, d]) => {
							const start = valid(a, b);
							const end = valid(c, d);
							return new Selection(start.lineNumber, start.column, end.lineNumber, end.column);
						}));
					}
					if (kind === 'focus') {
						editor.setHasTextFocus(what);
						editor.getViewModel().setHasFocus(what);
					}
					if (kind === 'type') { editor.trigger('test', 'type', { text: 'q' }); }
					if (kind === 'mode') { editor.updateOptions({ selectedTextMatchMode: what ?? 'findOptions' }); }
					if (kind === 'down') { editor.runCommand(CoreNavigationCommands.CursorDown, {}); }
					// Whole words, the n-th of all of them, so that their texts are compared.
					if (kind === 'words') {
						const all = [];
						for (let line = 1; line <= model.getLineCount(); line++) {
							for (const found of model.getLineContent(line).matchAll(/[^ .\t-]+/g)) {
								all.push(new Selection(line, found.index + 1, line, found.index + 1 + found[0].length));
							}
						}
						if (all.length > 0) { editor.setSelections(what.map(n => all[n % all.length])); }
					}
					if (kind === 'action') { occurrenceActions[what].run(null, editor); }
				}
			} finally { disposables.dispose(); }
		});
	}
});
