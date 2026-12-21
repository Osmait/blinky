// The commands about lines, and texts with any kind of line break, over texts and selections made by chance. `cursor.mjs`
// runs them in Monaco as if they were its own tests. They assert nothing: Monaco decides, and the steps say what it did.
import { DisposableStore } from '/out/vs/base/common/lifecycle.js';
import { Selection } from '/out/vs/editor/common/core/selection.js';
import { createCodeEditorServices, instantiateTestCodeEditor } from '/out/vs/editor/test/browser/testCodeEditor.js';
import { instantiateTextModel } from '/out/vs/editor/test/common/testTextModel.js';
import { EditorExtensionsRegistry } from '/out/vs/editor/browser/editorExtensions.js';
import '/out/vs/editor/contrib/linesOperations/browser/linesOperations.js';
import '/out/vs/editor/contrib/caretOperations/browser/caretOperations.js';

const ids = ['copyLinesUpAction', 'copyLinesDownAction', 'duplicateSelection', 'moveLinesUpAction', 'moveLinesDownAction',
	'sortLinesAscending', 'sortLinesDescending', 'removeDuplicateLines', 'reverseLines', 'deleteLines', 'indentLines', 'outdentLines',
	'insertLineBefore', 'insertLineAfter', 'joinLines', 'transpose', 'moveCarretLeftAction', 'moveCarretRightAction',
	'transformToUppercase', 'transformToTitlecase', 'transformToSnakecase'].map(id => `editor.action.${id}`)
	.concat(['deleteAllLeft', 'deleteAllRight']);

const chance = seed => {
	let state = seed;
	return limit => {
		state = (Math.imul(state, 1103515245) + 12345) >>> 0;
		return (state >>> 8) % limit;
	};
};

const pieces = ['a', 'é', '😀', ' ', '  ', '\t', ' \t ', 'b c', 'Foo', '\u00a0', '\u3000', 'z'];
// Letters outside the BMP are moved whole here, and lines are sorted with the compare of the app. With `\r\n`, places
// inside of what is replaced move, and the two halves of a line break are transposed: `docs/DIVERGENCES.md`.
const plain = ['a', 'b', ' ', '  ', '\t', 'b c', 'abc', '12', '3'];

const breaks = ['\r', '\n', '\r\n', 'a\r', '\ra', '\r\r', 'a\r\nb', '\n\r', ' \r', 'b\r\n\r'];

function textOf(next, pieces, ends) {
	return Array.from({ length: 1 + next(6) }, () => Array.from({ length: next(5) }, () => pieces[next(pieces.length)]).join(''))
		.join(ends[next(ends.length)]);
}

// Between letters, never inside one, and often at the end of its line.
function spotOf(model, next) {
	const line = 1 + next(model.getLineCount());
	const letters = [...model.getLineContent(line)];
	const at = next(3) === 0 ? letters.length : next(letters.length + 1);
	return [line, 1 + letters.slice(0, at).join('').length];
}

function select(editor, next) {
	const model = editor.getModel();
	editor.setSelections(Array.from({ length: 1 + next(3) }, () => {
		const start = spotOf(model, next);
		return new Selection(...start, ...(next(3) === 0 ? start : spotOf(model, next)));
	}));
}

function using(next, pieces, ends, run) {
	const disposables = new DisposableStore();
	const services = createCodeEditorServices(disposables);
	const model = disposables.add(instantiateTextModel(services, textOf(next, pieces, ends), undefined, { insertSpaces: next(2) === 0, tabSize: 2 + next(3) }));
	const editor = disposables.add(instantiateTestCodeEditor(services, model, {}));
	try { run(editor, services); } finally { disposables.dispose(); }
}

// `own:lines-own?PART/PARTS/SEED`, as `snippet-own.test.js`.
const [part, parts, seed = 0] = (new URL(import.meta.url).search.slice(1) || '0/1').split('/').map(Number);
const each = (seed === 0 ? 12 : 60);

suite('Blinky: lines', () => {
	const actions = new Map([...EditorExtensionsRegistry.getEditorActions()].map(action => [action.id, action]));
	for (const [kind, id] of ids.entries()) {
		for (let index = 0; index < each; index++) {
			if (index % parts !== part) { continue; }
			test(`${id} ${index}`, () => {
				const next = chance(seed + kind * 100003 + index * 7919);
				const isPlain = /sort|transpose|Carret/.test(id);
				using(next, isPlain ? plain : pieces, ['\n'], (editor, services) => {
					for (let count = 1 + next(3); count > 0; count--) {
						select(editor, next);
						const before = editor.getModel().getValue();
						// Monaco throws when the edits of its cursors overlap, and changes nothing.
						try { services.invokeFunction(accessor => actions.get(id).run(accessor, editor, {})); } catch { continue; }
						// A command that changes nothing is no undo here.
						if (next(4) === 0 && editor.getModel().getValue() !== before) { editor.getModel().undo(); }
					}
				});
			});
		}
	}

	for (let index = 0; index < 5 * each; index++) {
		if (index % parts !== part) { continue; }
		test(`breaks ${index}`, () => {
			const next = chance(seed + 9000011 + index * 7919);
			using(next, pieces, ['\n', '\r\n'], editor => {
				for (let count = 1 + next(4); count > 0; count--) {
					select(editor, next);
					const before = editor.getModel().getValue();
					const text = breaks[next(breaks.length)], source = ['keyboard', 'test'][next(2)];
					if (next(3) === 0) { editor.trigger(source, 'paste', { text, pasteOnNewLine: next(4) === 0, multicursorText: null }); }
					else { editor.trigger(source, 'type', { text }); }
					// A command that changes nothing is no undo here, so what comes next is not in one group with it.
					if (editor.getModel().getValue() === before) { return; }
					if (next(4) === 0) { editor.getModel().undo(); }
				}
			});
		});
	}
});
