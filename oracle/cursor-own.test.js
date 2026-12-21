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
