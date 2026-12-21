// Sessions of snippets by chance, run in Monaco by `cursor.mjs` as if they were its own tests. They assert nothing:
// Monaco decides, and the steps say what it did.
import { DisposableStore } from '/out/vs/base/common/lifecycle.js';
import { Selection } from '/out/vs/editor/common/core/selection.js';
import { Range } from '/out/vs/editor/common/core/range.js';
import { ILanguageService } from '/out/vs/editor/common/languages/language.js';
import { ILanguageConfigurationService } from '/out/vs/editor/common/languages/languageConfigurationRegistry.js';
import { createCodeEditorServices, instantiateTestCodeEditor } from '/out/vs/editor/test/browser/testCodeEditor.js';
import { instantiateTextModel } from '/out/vs/editor/test/common/testTextModel.js';
import { CoreEditingCommands, CoreNavigationCommands } from '/out/vs/editor/browser/coreCommands.js';
import { SnippetController2 } from '/out/vs/editor/contrib/snippet/browser/snippetController2.js';
import { SnippetSession } from '/out/vs/editor/contrib/snippet/browser/snippetSession.js';
import { ServiceCollection } from '/out/vs/platform/instantiation/common/serviceCollection.js';
import { IUndoRedoService } from '/out/vs/platform/undoRedo/common/undoRedo.js';
import { ILabelService } from '/out/vs/platform/label/common/label.js';
import { IWorkspaceContextService } from '/out/vs/platform/workspace/common/workspace.js';

const rules = {
	comments: { lineComment: '//', blockComment: ['/*', '*/'] },
	brackets: [['(', ')'], ['[', ']'], ['{', '}']],
	autoClosingPairs: [{ open: '(', close: ')' }, { open: '[', close: ']' }, { open: '{', close: '}' }, { open: '"', close: '"' }],
	surroundingPairs: [{ open: '(', close: ')' }, { open: '"', close: '"' }],
};

const chance = seed => {
	let state = seed;
	return limit => {
		state = (Math.imul(state, 1103515245) + 12345) >>> 0;
		return (state >>> 8) % limit;
	};
};

const plain = ['a', 'foo', ' ', '(', ')', '"', '{}', '"é"', '\n', '\n\t', '\n    ', '\r\n  ', '\t', ', ', ';', 'x)', '(y)'];
const variables = ['TM_SELECTED_TEXT', 'SELECTION', 'TM_CURRENT_LINE', 'TM_CURRENT_WORD', 'TM_LINE_INDEX', 'TM_LINE_NUMBER',
	'CURSOR_INDEX', 'CURSOR_NUMBER', 'CLIPBOARD', 'LINE_COMMENT', 'UNKNOWN'];
const sameLength = ['TM_LINE_INDEX', 'TM_LINE_NUMBER', 'CURSOR_INDEX', 'CURSOR_NUMBER', 'LINE_COMMENT', 'UNKNOWN'];
const transforms = ['(.*)/${1:/upcase}/', 'o/0/g', '^(\\w)(.*)$/$2\n\t$1/', 'x+/-/g', '(a)|(b)/${1:+A}${2:-none}/', 'z/${1:?yes:no}/i', '\\s/\r\n/g'];

// A template. `docs/budgets/snippets.md` has what Monaco does wrong, which is left out here:
//
// - A place inside of a place has a larger number: Monaco clones without end some that are inside of themselves, and
//   `snippets.mjs` has the ones that end.
// - With more than one cursor, no variable has places in its default: a cursor could have them and another one not.
// - In edits, the variables are the ones that have the same length everywhere: when Monaco reads an edit, it gives new
//   values to the copies that are in the edits before it, whose text it made already.
// - The numbers of an edit start at `base`, so that no edit gives a text to a place of the edit before it. It may use
//   the ones that already have one, `known`.
function templateOf(next, given = {}, level = 0, least = 0) {
	const { isAlone = true, base = 0, known = [] } = given;
	const parts = Array.from({ length: 1 + next(level === 0 ? 6 : 3) }, () => {
		const kind = next(20), number = Math.max(next(4), least);
		const name = number === 0 && base === 0 ? 0 : base + number;
		if (kind < 5) { return plain[next(plain.length)]; }
		if (base > 0 && kind < 7) { return '$' + (known.length > 0 ? known[next(known.length)] : 0); }
		if (kind < 9) { return '$' + name; }
		if (kind < 14 && level < 3) { return '${' + name + ':' + templateOf(next, given, level + 1, number + 1) + '}'; }
		if (kind === 14) { return '${' + (base + number + 1) + '|one,two,o\\,ne|}'; }
		if (kind < 17) { return '${' + name + '/' + transforms[next(transforms.length)] + '}'; }
		const variable = (base > 0 ? sameLength : variables)[next(base > 0 ? sameLength.length : variables.length)];
		if (next(3) !== 0) { return '$' + variable; }
		return '${' + variable + ':' + (isAlone ? templateOf(next, given, 3, least) : plain[next(plain.length)]) + '}';
	});
	return parts.join('');
}

function optionsOf(next, model) {
	const options = {};
	if (next(5) === 0) { options.overwriteBefore = next(4); }
	if (next(5) === 0) { options.overwriteAfter = next(4); }
	if (next(6) === 0) { options.adjustWhitespace = false; }
	if (next(5) === 0) { options.undoStopBefore = false; }
	if (next(5) === 0) { options.undoStopAfter = false; }
	if (next(3) === 0) { options.clipboardText = ['clip', 'one\ntwo', 'a\nb\nc'][next(3)].replace(/\n/g, model.getEOL()); }
	return next(3) === 0 ? undefined : options;
}

// Monaco does not adjust the line breaks inside of the places of an edit. With `\r\n`, the places inside of a text that is
// replaced count two for each line break in Monaco. So a template has only the breaks of the text, and none if they are
// `\r\n`.
const flat = (model, template) => model.getEOL() === '\n' ? template.replace(/\r\n/g, '\n') : template.replace(/\r?\n/g, ' ');

const alone = ({ editor }) => ({ isAlone: editor.getSelections().length === 1 });

const words = ['foo', 'o', '(a)', ' ', '\t', '"b"', 'é', '😀', '    ', 'zzz', '{', '}', '_'];

function using(next, run, own = {}) {
	const disposables = new DisposableStore();
	const folder = { getWorkspace: () => ({ id: 'own', folders: [] }) };
	const services = createCodeEditorServices(disposables, new ServiceCollection([ILabelService, {}], [IWorkspaceContextService, folder]));
	services.invokeFunction(accessor => {
		disposables.add(accessor.get(ILanguageService).registerLanguage({ id: 'ownSnippets' }));
		disposables.add(accessor.get(ILanguageConfigurationService).register('ownSnippets', own.rules ?? rules));
	});
	const text = own.text ?? Array.from({ length: 1 + next(5) }, () =>
		Array.from({ length: next(5) }, () => words[next(words.length)]).join('')).join('\n');
	const model = disposables.add(instantiateTextModel(services, text, 'ownSnippets', { insertSpaces: next(2) === 0, tabSize: 2 + next(3) }));
	const editor = disposables.add(instantiateTestCodeEditor(services, model, {}));
	try {
		if (next(4) === 0) { model.setEOL(1); }
		const world = { model, editor, disposables, undos: services.invokeFunction(accessor => accessor.get(IUndoRedoService)), service: services.invokeFunction(accessor => accessor.get(ILanguageConfigurationService)) };
		watch(world);
		run(world);
	} finally { disposables.dispose(); }
}

// What a person may do besides the snippet.
function other(world, next) {
	const { model, editor } = world;
	const kind = next(16);
	const place = () => model.validatePosition({ lineNumber: 1 + next(8), column: 1 + next(14) });
	if (kind < 6) { editor.trigger('keyboard', 'type', { text: ['x', '(', ')', '"', 'ab', '\n', 'o'][next(7)] }); }
	else if (kind < 9) {
		editor.setSelections(Array.from({ length: 1 + next(3) }, () => {
			const start = place(), end = next(2) === 0 ? start : place();
			return new Selection(start.lineNumber, start.column, end.lineNumber, end.column);
		}));
	}
	else if (kind < 11) { editor.runCommand(CoreEditingCommands.DeleteLeft, null); }
	else if (kind === 11) { editor.runCommand(CoreNavigationCommands.CursorRight, {}); }
	else if (kind === 12) { editor.runCommand(CoreNavigationCommands.CursorLeftSelect, {}); }
	else if (!world.isBroken) {
		if (world.isMixed) { world.leave(); editor.setPosition({ lineNumber: 1, column: 1 }); world.isOver = true; }
		if (kind < 15) { model.undo(); } else { model.redo(); }
	}
}

// Undo in Monaco joins the edits that touch, and all the ones of a group, into one: the places between them go to one of
// its ends. Here each edit goes back alone (`docs/DIVERGENCES.md`). So the snippet ends before an undo of such a
// group, and only the text after it is compared.
function watch(world) {
	const { model, undos } = world;
	// An edit that changes nothing opens a group in Monaco, or takes the selections of the one that is open.
	const push = model.pushEditOperations;
	model.pushEditOperations = function (...given) {
		const version = model.getVersionId();
		const answer = push.apply(model, given);
		if (model.getVersionId() === version) { world.isBroken = true; }
		return answer;
	};
	let groups = 0, end = -1; // Where the last edit ended, if it was one.
	world.disposables.add(model.onDidChangeContent(event => {
		const changes = [...event.changes].sort((a, b) => a.rangeOffset - b.rangeOffset);
		// Where the places inside of a text that is replaced go, with `\r\n`.
		if (model.getEOL() !== '\n' && changes.some(({ range, text }) => range.startLineNumber < range.endLineNumber ||
			(range.startColumn < range.endColumn && text.includes('\n')))) { world.isOver = true; }
		if (event.isUndoing || event.isRedoing) { return; }
		const past = undos.getElements(model.uri).past.length;
		const isTouching = changes.some((change, index) => index > 0 &&
			changes[index - 1].rangeOffset + changes[index - 1].rangeLength === change.rangeOffset);
		const isTyping = changes.length === 1 && changes[0].rangeLength === 0 && changes[0].rangeOffset === end;
		if (isTouching || (past === groups && !isTyping)) { world.isMixed = true; }
		groups = past;
		end = changes.length === 1 ? changes[0].rangeOffset + changes[0].text.length : -1;
	}));
}

function editsOf({ model }, next) {
	const edits = [], known = [];
	let line = 1, column = 1;
	for (let count = 1 + next(4); count > 0; count--) {
		const start = model.validatePosition({ lineNumber: line + next(2), column: column + next(5) });
		const end = next(2) === 0 ? start : model.validatePosition({ lineNumber: start.lineNumber + next(2), column: start.column + next(4) });
		const range = Range.fromPositions(start, end);
		const template = templateOf(next, { base: 10 * (edits.length + 1), known }, 1);
		const one = { range, template: flat(model, template) };
		for (const [, number] of one.template.matchAll(/\$\{(\d+)[:|]/g)) { known.push(number); }
		if (next(4) === 0) { one.keepWhitespace = next(2) === 0; }
		edits.push(one);
		line = range.endLineNumber;
		column = range.endColumn + 1;
	}
	const areApart = edits.every((edit, index) => index === 0 || !edit.range.equalsRange(edits[index - 1].range));
	return areApart && next(3) === 0 ? edits.reverse() : edits;
}

// The part that `cursor.mjs` asked for, of the ones that run at the same time, and another seed to look further:
// `own:snippet-own?0/6/9000000` has other sessions.
const [part, parts, seed = 0] = (new URL(import.meta.url).search.slice(1) || '0/1').split('/').map(Number);

// Does something, and answers whether the session can go on. An edit that changes nothing is one more undo in Monaco
// (`docs/DIVERGENCES.md`), and undo of the whole snippet shows in its controller only when the selection changes again.
function goes(world, run, controller, isInsert = false) {
	const { model, editor, undos } = world;
	// Monaco swaps the places of the snippets of two selections that touch and are not in the order of the text, and up to
	// three letters more may go at each side.
	const all = editor.getSelections();
	if (isInsert && all.some(one => all.some(other => one !== other && one.endLineNumber === other.startLineNumber &&
		one.endColumn <= other.startColumn && other.startColumn - one.endColumn <= 6))) { return true; }
	const groups = () => { const { past, future } = undos.getElements(model.uri); return `${past.length} ${future.length}`; };
	const before = groups(), text = model.getValue(), version = model.getVersionId();
	run();
	// The transforms that run while a snippet goes inside of another are kept in the undo before the snippet itself, which
	// then leaves another text (`docs/budgets/snippets.md`).
	if (isInsert && model.getVersionId() > version + 1) { world.isBroken = true; }
	if (groups() !== before && model.getValue() === text) { return false; }
	return !world.isOver && controller?._modelVersionId !== model.getAlternativeVersionId();
}

const controllerOf = world => {
	const controller = world.editor.registerAndInstantiateContribution(SnippetController2.ID, SnippetController2);
	world.disposables.add(controller);
	world.leave = () => controller.cancel();
	return controller;
};

function controllerRun(next) {
	using(next, world => {
		const controller = controllerOf(world);
		if (next(2) === 0) { other(world, () => 6 + next(3)); }
		if (!goes(world, () => controller.insert(flat(world.model, templateOf(next, alone(world))), optionsOf(next, world.model)))) { return; }
		for (let count = 4 + next(12); count > 0; count--) {
			const kind = next(20);
			const isGoing = goes(world, () => {
				if (kind < 3) { controller.insert(flat(world.model, templateOf(next, alone(world))), optionsOf(next, world.model)); }
				else if (kind === 3) { controller.apply(editsOf(world, next), optionsOf(next, world.model)); }
				else if (kind < 9) { controller.next(); }
				else if (kind < 12) { controller.prev(); }
				else if (kind === 12) { [() => controller.finish(), () => controller.cancel(true), () => controller.cancel()][next(3)](); }
				else { other(world, next); }
			}, controller, kind < 4);
			if (!isGoing) { return; }
		}
	});
}

// Sessions of other seeds that notice something that no other one does.
const kept = [[8000000, 434], [8300000, 401], [9600000, 341]];

const typing = (world, text) => world.editor.trigger('keyboard', 'type', { text });
const closers = open => ({ ...rules, autoClosingPairs: [{ open, close: ')' }, { open: '(', close: ')' }] });

// Small ones, each about one thing.
const small = {
	// With the controller, Monaco throws here.
	'a later transform makes the line of an earlier place shorter': world => {
		world.editor.setSelections([new Selection(1, 8, 1, 8), new Selection(1, 1, 1, 1)]);
		const session = world.disposables.add(new SnippetSession(world.editor, '${1:aaaa}${1/a+/b/}$0', undefined, world.service));
		session.insert();
		session.next();
		typing(world, 'x');
	},
	'an insertion without a text between two letters': world => {
		const controller = controllerOf(world);
		typing(world, 'a');
		controller.insert('', { undoStopBefore: false, undoStopAfter: false });
		typing(world, 'b');
		world.model.undo();
	},
	'an insertion without a text and with places between two letters': world => {
		const controller = controllerOf(world);
		typing(world, 'a');
		controller.insert('$1$0', { undoStopBefore: false, undoStopAfter: false });
		typing(world, 'b');
		world.model.undo();
	},
	'an edit far from the cursor of a line with only its indentation': world => {
		const controller = controllerOf(world);
		world.model.setValue('    foo');
		world.editor.setPosition({ lineNumber: 1, column: 8 });
		typing(world, '\n');
		world.editor.setSelections([new Selection(2, 5, 2, 5)]);
		controller.apply([{ range: new Range(1, 1, 1, 1), template: 'x$0' }]);
	},
	'an edit far from one of two cursors': world => {
		const controller = controllerOf(world);
		world.model.setValue('    foo');
		world.editor.setPosition({ lineNumber: 1, column: 8 });
		typing(world, '\n');
		world.editor.setSelections([new Selection(2, 5, 2, 5), new Selection(1, 1, 1, 1)]);
		controller.apply([{ range: new Range(1, 1, 1, 1), template: 'x$0' }]);
	},
	'an edit near the main cursor and far from the other': world => {
		const controller = controllerOf(world);
		world.model.setValue('    foo');
		world.editor.setPosition({ lineNumber: 1, column: 8 });
		typing(world, '\n');
		world.editor.setSelections([new Selection(1, 1, 1, 1), new Selection(2, 5, 2, 5)]);
		controller.apply([{ range: new Range(1, 1, 1, 1), template: 'x$0' }]);
	},
	'one pair closes with that letter': [world => {
		controllerOf(world).insert('f($1)$0');
		typing(world, ')');
	}, closers('[')],
	'two pairs close with the same letter': [world => {
		controllerOf(world).insert('f($1)$0');
		typing(world, ')');
	}, closers('<')],
};

suite('Blinky: snippets', () => {
	for (let index = 0; index < 600; index++) {
		if (index % parts !== part) { continue; }
		test(`controller ${index}`, () => controllerRun(chance(seed + 1000 + index * 7919)));
	}
	if (part === 0 && seed === 0) {
		for (const [other, index] of kept) {
			test(`controller ${index} of ${other}`, () => controllerRun(chance(other + 1000 + index * 7919)));
		}
		for (const [name, given] of Object.entries(small)) {
			const [run, own] = [given].flat();
			test(name, () => using(chance(1), run, { text: 'foo bar', rules: own }));
		}
	}

	// Without the controller nothing ends the session, so it goes on after the cursors left it.
	for (let index = 0; index < 300; index++) {
		if (index % parts !== part) { continue; }
		test(`session ${index}`, () => {
			const next = chance(seed + 5000 + index * 104729);
			using(next, world => {
				const usual = { overwriteBefore: 0, overwriteAfter: 0, adjustWhitespace: true, clipboardText: undefined };
				const isEdits = next(4) === 0;
				const session = world.disposables.add(new SnippetSession(world.editor, isEdits ? editsOf(world, next) : flat(world.model, templateOf(next, alone(world))),
					{ ...usual, ...optionsOf(next, world.model) }, world.service));
				world.leave = () => session.dispose();
				if (!goes(world, () => session.insert())) { return; }
				for (let count = 4 + next(10); count > 0; count--) {
					const kind = next(16);
					const isGoing = goes(world, () => {
					if (kind < 4 && session.hasPlaceholder) { session.merge(flat(world.model, templateOf(next, alone(world))), { ...usual, ...optionsOf(next, world.model) }); }
					else if (kind < 8) { session.next(); }
					else if (kind < 11) { session.prev(); }
					else { other(world, next); }
					}, undefined, kind < 4);
					if (!isGoing) { return; }
				}
			});
		});
	}
});
