// The small commands: text that the mouse drags, the next value, the anchor of a selection, the line break at the end, the
// separators of Unicode, and the options of deleting and cutting, over texts and selections made by chance. `cursor.mjs` runs
// them in Monaco as if they were its own tests. They assert nothing: Monaco decides, and the steps say what it did.
import { DisposableStore } from '/out/vs/base/common/lifecycle.js';
import { Range } from '/out/vs/editor/common/core/range.js';
import { Selection } from '/out/vs/editor/common/core/selection.js';
import { getWordAtText, DEFAULT_WORD_REGEXP } from '/out/vs/editor/common/core/wordHelper.js';
import { BasicInplaceReplace } from '/out/vs/editor/common/languages/supports/inplaceReplaceSupport.js';
import { createCodeEditorServices, instantiateTestCodeEditor } from '/out/vs/editor/test/browser/testCodeEditor.js';
import { instantiateTextModel } from '/out/vs/editor/test/common/testTextModel.js';
import { DragAndDropController } from '/out/vs/editor/contrib/dnd/browser/dnd.js';
import { DragAndDropCommand } from '/out/vs/editor/contrib/dnd/browser/dragAndDropCommand.js';
import { InPlaceReplaceCommand } from '/out/vs/editor/contrib/inPlaceReplace/browser/inPlaceReplaceCommand.js';
import { InsertFinalNewLineAction } from '/out/vs/editor/contrib/insertFinalNewLine/browser/insertFinalNewLine.js';
import { SelectionAnchorController } from '/out/vs/editor/contrib/anchorSelect/browser/anchorSelect.js';
import { CoreEditingCommands } from '/out/vs/editor/browser/coreCommands.js';

const chance = seed => {
	let state = seed;
	return limit => {
		state = (Math.imul(state, 1103515245) + 12345) >>> 0;
		return (state >>> 8) % limit;
	};
};

// Between letters, never inside one.
function spotOf(model, next) {
	const line = 1 + next(model.getLineCount());
	const letters = [...model.getLineContent(line)];
	const at = next(3) === 0 ? letters.length : next(letters.length + 1);
	return [line, 1 + letters.slice(0, at).join('').length];
}

function select(editor, next, most) {
	const model = editor.getModel();
	editor.setSelections(Array.from({ length: 1 + next(most) }, () => {
		const start = spotOf(model, next);
		return new Selection(...start, ...(next(3) === 0 ? start : spotOf(model, next)));
	}));
}

// Commands with names of ours, which do what the controllers do with the mouse, or after a worker answers.
class Command {
	constructor(id, what) { this.id = id; this.what = what; }
	run(accessor, editor, args) { this.what(editor, args); }
}
__cursor.commandClass(Command.prototype, 'run');

// `_onEditorMouseDrag` at `from`, and then `_onEditorMouseDrop` at `to`.
const drop = new Command('blinky.drop', (editor, { from, to, isCopying }) => {
	const at = { lineNumber: from[0], column: from[1] }, target = { lineNumber: to[0], column: to[1] };
	const possible = editor.getSelections().filter(selection => selection.containsPosition(at));
	// Of an empty selection nothing is dragged: the view does not start it.
	if (possible.length !== 1 || possible[0].isEmpty()) { return; }
	const [dragged] = possible;
	const isEdge = dragged.getStartPosition().equals(target) || dragged.getEndPosition().equals(target);
	if (dragged.containsPosition(target) && !(isCopying && isEdge)) { return; }
	editor.pushUndoStop();
	editor.executeCommand(DragAndDropController.ID, new DragAndDropCommand(dragged, target, isCopying));
	editor.pushUndoStop();
});

// `_onEditorMouseDrop` without a drag.
const dropNothing = new Command('blinky.dropNothing', (editor, { to, isSelecting }) => {
	const target = { lineNumber: to[0], column: to[1] };
	if (isSelecting) {
		const { selectionStartLineNumber, selectionStartColumn } = editor.getSelection();
		editor.setSelections([new Selection(selectionStartLineNumber, selectionStartColumn, ...to)], 'mouse', 3);
		return;
	}
	editor.setSelections(editor.getSelections().map(selection =>
		selection.containsPosition(target) ? new Selection(...to, ...to) : selection), 'mouse', 3);
});

// `InPlaceReplaceController.run`, with what `$navigateValueSet` of the worker does.
const wordOf = (editor, { lineNumber, column }) => getWordAtText(column, DEFAULT_WORD_REGEXP, editor.getModel().getLineContent(lineNumber), 0);
const value = new Command('blinky.value', (editor, { isNext }) => {
	const model = editor.getModel();
	let selection = editor.getSelection();
	if (selection.startLineNumber !== selection.endLineNumber) { return; }
	const line = selection.startLineNumber, text = model.getLineContent(line);
	const range = new Range(line, selection.startColumn, line, selection.isEmpty() ? selection.endColumn + 1 : selection.endColumn);
	const word = wordOf(editor, selection.getStartPosition());
	if (!word) { return; }
	const result = BasicInplaceReplace.INSTANCE.navigateValueSet(range, text.substring(range.startColumn - 1, range.endColumn - 1),
		new Range(line, word.startColumn, line, word.endColumn), word.word, isNext);
	if (!result?.range || !result.value) { return; }
	const more = result.value.length - (selection.endColumn - selection.startColumn);
	if (more > 1) { selection = new Selection(line, selection.startColumn, line, selection.endColumn + more - 1); }
	editor.pushUndoStop();
	editor.executeCommand('value', new InPlaceReplaceCommand(Range.lift(result.range), selection, result.value));
	editor.pushUndoStop();
});

// Where a `double` has every digit of the number, as here. The others are a row of `docs/DIVERGENCES.md`.
const isExact = (editor, { startLineNumber: line, startColumn: start, endColumn: end }) => {
	const text = editor.getModel().getLineContent(line);
	return [text.substring(start - 1, end === start ? end : end - 1), wordOf(editor, { lineNumber: line, column: start })?.word ?? '']
		.every(one => Number.isNaN(Number(one)) || (Number.isInteger(4 * Number(one)) && Math.abs(Number(one)) < 1e9));
};

const unusual = new Command('blinky.unusualBreaks', editor => { editor.getModel().removeUnusualLineTerminators(editor.getSelections()); });

const pieces = ['a', 'é', '😀', ' ', '  ', '\t', 'b c', 'Foo', '\u3000', 'z'];
const separated = [...pieces, '\u2028', '\u2029', '\u2028\u2029'];
// Halves and quarters are exact in a `double`, as whole numbers are.
const values = ['1', '0', '9', '12', '-1', '1.5', '0.25', '-0.5', '.75', '99', '007', 'true', 'false', 'True', 'Private', 'WriteOnly',
	'public', 'private', ' ', ' ', ',', 'x', '=', '1e3', '0x0', '10.0', '\u00a0', 'é', '😀'];

function textOf(next, pieces, ends) {
	return Array.from({ length: 1 + next(5) }, () => Array.from({ length: next(6) }, () => pieces[next(pieces.length)]).join(''))
		.join(ends[next(ends.length)]);
}

function using(next, pieces, options, run, ends = ['\n', '\n', '\r\n']) {
	const disposables = new DisposableStore();
	const services = createCodeEditorServices(disposables);
	const model = disposables.add(instantiateTextModel(services, textOf(next, pieces, ends)));
	const editor = disposables.add(instantiateTestCodeEditor(services, model, options));
	try { run(editor, services); } finally { disposables.dispose(); }
}

const undoAtTimes = (editor, next, before) => {
	// A command that changes nothing is no undo here.
	if (next(4) === 0 && editor.getModel().getValue() !== before) { editor.getModel().undo(); }
};

const kinds = {
	drop(next) {
		using(next, pieces, {}, editor => {
			const model = editor.getModel();
			for (let count = 1 + next(3); count > 0; count--) {
				select(editor, next, 3);
				const before = model.getValue();
				const selections = editor.getSelections(), one = selections[next(selections.length)];
				const from = next(8) === 0 ? spotOf(model, next) : [one.startLineNumber, one.startColumn];
				if (next(5) === 0) { dropNothing.run(null, editor, { to: from, isSelecting: next(3) === 0 }); }
				else { drop.run(null, editor, { from, to: spotOf(model, next), isCopying: next(2) === 0 }); }
				undoAtTimes(editor, next, before);
			}
		});
	},
	value(next) {
		using(next, values, {}, editor => {
			for (let count = 1 + next(3); count > 0; count--) {
				select(editor, next, 2);
				const { startLineNumber, startColumn } = editor.getSelection();
				if (next(3) !== 0) { editor.setSelection(new Selection(startLineNumber, startColumn, startLineNumber, startColumn)); }
				const before = editor.getModel().getValue();
				for (let again = 1 + next(3); again > 0 && isExact(editor, editor.getSelection()); again--) { value.run(null, editor, { isNext: next(2) === 0 }); }
				undoAtTimes(editor, next, before);
			}
		});
	},
	anchor(next) {
		using(next, pieces, {}, (editor, services) => {
			const controller = editor.registerAndInstantiateContribution(SelectionAnchorController.ID, SelectionAnchorController);
			for (let count = 2 + next(6); count > 0; count--) {
				select(editor, next, 2);
				const what = next(7);
				if (what < 2) { controller.setSelectionAnchor(); }
				else if (what === 2) { controller.goToSelectionAnchor(); }
				else if (what === 3) { controller.selectFromAnchorToCursor(); }
				else if (what === 4 && next(2) === 0) { controller.cancelSelectionAnchor(); }
				else {
					// Often just where the anchor is.
					if (next(2) === 0) { controller.goToSelectionAnchor(); }
					if (next(3) === 0) { CoreEditingCommands.DeleteLeft.runEditorCommand(null, editor, null); }
					else { editor.trigger('test', 'type', { text: ['x', 'é\n', '😀'][next(3)] }); }
				}
			}
			controller.goToSelectionAnchor();
			// With `\r\n`, and after undo of a group, places inside of what changed are other ones: `docs/DIVERGENCES.md`.
		}, ['\n']);
	},
	ends(next) {
		using(next, separated, {}, (editor, services) => {
			for (let count = 1 + next(3); count > 0; count--) {
				select(editor, next, 3);
				const before = editor.getModel().getValue();
				if (next(3) !== 0) { unusual.run(null, editor); }
				else { services.invokeFunction(accessor => new InsertFinalNewLineAction().run(accessor, editor)); }
				undoAtTimes(editor, next, before);
			}
		});
	},
	options(next) {
		using(next, pieces, { trimWhitespaceOnDelete: next(3) !== 0, emptySelectionClipboard: next(2) === 0 }, editor => {
			for (let count = 1 + next(4); count > 0; count--) {
				select(editor, next, 3);
				const before = editor.getModel().getValue();
				if (next(3) === 0) { editor.trigger('test', 'cut', null); }
				else { for (let again = 1 + next(2); again > 0; again--) { CoreEditingCommands.DeleteRight.runEditorCommand(null, editor, null); } }
				undoAtTimes(editor, next, before);
			}
		});
	},
};

// `own:small-own?PART/PARTS/SEED`, as `snippet-own.test.js`.
const [part, parts, seed = 0] = (new URL(import.meta.url).search.slice(1) || '0/1').split('/').map(Number);
const each = seed === 0 ? 40 : 400;

suite('Blinky: small', () => {
	for (const [kind, name] of Object.keys(kinds).entries()) {
		for (let index = 0; index < each; index++) {
			if (index % parts !== part) { continue; }
			test(`${name} ${index}`, () => kinds[name](chance(seed + kind * 100003 + index * 7919)));
		}
	}
});
