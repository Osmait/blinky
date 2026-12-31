// Whole sessions of completion made by chance, run in Monaco by `cursor.mjs` as if they were its own tests: typing, asking
// for proposals, answering late, accepting, undo. They assert nothing: Monaco decides, and each step says what is seen after
// it. `own:completion-own?PART/PARTS/SEED/HOW_MANY` has other sessions.
//
// The core has neither a widget nor providers, so what is written here is what both have: the state of the suggestions, the
// ones that are seen, the focused one, what is asked of each provider, the text and the selections.
import { DisposableStore } from '/out/vs/base/common/lifecycle.js';
import { mock } from '/out/vs/base/test/common/mock.js';
import { URI } from '/out/vs/base/common/uri.js';
import { Range } from '/out/vs/editor/common/core/range.js';
import { Selection } from '/out/vs/editor/common/core/selection.js';
import { EditOperation } from '/out/vs/editor/common/core/editOperation.js';
import { EncodedTokenizationResult, TokenizationRegistry } from '/out/vs/editor/common/languages.js';
import { ILanguageService } from '/out/vs/editor/common/languages/language.js';
import { ILanguageConfigurationService } from '/out/vs/editor/common/languages/languageConfigurationRegistry.js';
import { NullState } from '/out/vs/editor/common/languages/nullTokenize.js';
import { ILanguageFeaturesService } from '/out/vs/editor/common/services/languageFeatures.js';
import { CoreEditingCommands, CoreNavigationCommands } from '/out/vs/editor/browser/coreCommands.js';
import { SnippetController2 } from '/out/vs/editor/contrib/snippet/browser/snippetController2.js';
import { SuggestController } from '/out/vs/editor/contrib/suggest/browser/suggestController.js';
import { ISuggestMemoryService, SuggestMemoryService } from '/out/vs/editor/contrib/suggest/browser/suggestMemory.js';
import { createCodeEditorServices, instantiateTestCodeEditor } from '/out/vs/editor/test/browser/testCodeEditor.js';
import { instantiateTextModel } from '/out/vs/editor/test/common/testTextModel.js';
import { IMenuService } from '/out/vs/platform/actions/common/actions.js';
import { ICommandService } from '/out/vs/platform/commands/common/commands.js';
import { IConfigurationService } from '/out/vs/platform/configuration/common/configuration.js';
import { TestConfigurationService } from '/out/vs/platform/configuration/test/common/testConfigurationService.js';
import { IContextKeyService } from '/out/vs/platform/contextkey/common/contextkey.js';
import { SyncDescriptor } from '/out/vs/platform/instantiation/common/descriptors.js';
import { ServiceCollection } from '/out/vs/platform/instantiation/common/serviceCollection.js';
import { ILabelService } from '/out/vs/platform/label/common/label.js';
import { InMemoryStorageService, IStorageService } from '/out/vs/platform/storage/common/storage.js';
import { IUndoRedoService } from '/out/vs/platform/undoRedo/common/undoRedo.js';
import { IWorkspaceContextService } from '/out/vs/platform/workspace/common/workspace.js';

const chance = seed => {
	let state = seed;
	return limit => {
		state = (Math.imul(state, 1103515245) + 12345) >>> 0;
		return (state >>> 8) % limit;
	};
};

const words = ['foo', 'fo', 'bar', 'fooBar', 'x', '12', '.', ':', ' ', '  ', '(', 'é', '😀', 'a.b', '$', '"', '#', 'o'];
const typed = ['f', 'o', 'b', 'a', 'r', '.', ':', ' ', 'fo', 'B', '1', 'é', '😀', '(', '\n', 'x', '"', '#', '-'];
const labels = ['foo', 'fooBar', 'foobar', 'bar', 'barFoo', 'for', 'form', 'fob', 'o', 'oof', 'x', 'xéo', 'éa', 'a', 'Bar', 'FOO', 'b_foo', '.foo', 'foo.bar', '1foo'];
const inserts = ['foo', 'foobar', 'bar', 'x', 'a$b', 'c}\\d', 'one\n  two', 'one\n\ttwo\nthree', '', 'é😀', 'foo()', 'for ', '$1', 'fo'];
const snippets = ['foo($1)$0', '${1:a} ${2:b}', '$1', 'x${1|one,two,three|}y$0', '<$TM_SELECTED_TEXT>', '${TM_SELECTED_TEXT:none}', 'if $1\n\t$0', '${2:two}${1:one}', 'plain', '$CLIPBOARD'];
const inserted = ['z', '\n', '', 'im\n', 'é', '  '];

// The tokens of a language with strings of one line and comments up to the end of it.
const kinds = line => {
	const starts = [];
	let kind = 0;
	for (let at = 0; at < line.length; at++) {
		if (kind === 1) { break; }
		if (line[at] === '#' && kind === 0) { starts.push([at, 1]); kind = 1; }
		else if (line[at] === '"') {
			if (kind === 0) { starts.push([at, 2]); kind = 2; } else { starts.push([at + 1, 0]); kind = 0; }
		}
	}
	return starts[0]?.[0] === 0 ? starts : [[0, 0], ...starts];
};

const pause = async () => { for (let round = 0; round < 60; round++) { await Promise.resolve(); } };

const pick = (next, all) => all[next(all.length)];

function optionsOf(next) {
	const of = () => pick(next, ['on', 'on', 'on', 'off', 'inline', 'offWhenInlineCompletions']);
	const isUsual = next(3) === 0;
	return {
		quickSuggestions: isUsual ? { other: 'on', comments: 'off', strings: 'off' } : next(3) === 0 ? { other: 'on', comments: 'on', strings: 'on' } : { other: of(), comments: of(), strings: of() },
		suggestOnTriggerCharacters: next(8) !== 0,
		snippetSuggestions: pick(next, ['inline', 'inline', 'top', 'bottom', 'none']),
		acceptSuggestionOnEnter: pick(next, ['on', 'smart', 'smart', 'off']),
		acceptSuggestionOnCommitCharacter: next(6) !== 0,
		tabCompletion: 'on',
		suggest: {
			insertMode: pick(next, ['insert', 'replace']),
			filterGraceful: next(4) !== 0,
			matchOnWordStartOnly: next(3) !== 0,
			selectionMode: pick(next, ['always', 'always', 'never', 'whenTriggerCharacter', 'whenQuickSuggestion']),
			reopenOnDelete: next(2) === 0,
			snippetsPreventQuickSuggestions: next(4) === 0,
			showDeprecated: next(4) !== 0,
			showWords: next(5) !== 0,
			showSnippets: next(8) !== 0,
		},
	};
}

// A place that is not in the middle of a letter.
const placeAt = (model, lineNumber, column) => model.validatePosition({ lineNumber, column });
const flat = range => [range.startLineNumber - 1, range.startColumn - 1, range.endLineNumber - 1, range.endColumn - 1];

class Session {
	constructor(next, disposables) {
		Object.assign(this, { next, disposables, calls: [], pending: [], items: new Map(), resolving: new Map(), steps: [], ids: 0, did: [] });
		this.options = optionsOf(next);
		this.selection = pick(next, ['first', 'recentlyUsed', 'recentlyUsed', 'recentlyUsedByPrefix']);
		this.isLate = next(3) === 0;
		const own = this;
		const commands = {
			onWillExecuteCommand: () => ({ dispose() { } }), onDidExecuteCommand: () => ({ dispose() { } }),
			executeCommand(id) {
				own.did.push(id);
				if (id === 'jumpToNextSnippetPlaceholder' && own.snippet.isInSnippet() && own.snippet._hasNextTabstop.get()) { own.snippet.next(); }
				return Promise.resolve();
			},
		};
		const none = { onDidChange: () => ({ dispose() { } }), dispose() { }, getActions: () => [] };
		const services = createCodeEditorServices(disposables, new ServiceCollection(
			[ILabelService, {}], [IWorkspaceContextService, { getWorkspace: () => ({ id: 'own', folders: [] }) }],
			[IStorageService, disposables.add(new InMemoryStorageService())],
			[IConfigurationService, new TestConfigurationService({ editor: { suggestSelection: this.selection } })],
			[ISuggestMemoryService, new SyncDescriptor(SuggestMemoryService)],
			[ICommandService, commands],
			[IMenuService, new class extends mock(IMenuService) { createMenu() { return none; } }],
		));
		this.text = Array.from({ length: 1 + next(4) }, () => pick(next, ['', '', '  ', '\t']) +
			Array.from({ length: next(5) }, () => pick(next, words)).join('')).join('\n');
		services.invokeFunction(accessor => {
			const languages = accessor.get(ILanguageService);
			disposables.add(languages.registerLanguage({ id: 'ownCompletion' }));
			disposables.add(accessor.get(ILanguageConfigurationService).register('ownCompletion', {}));
			const id = languages.languageIdCodec.encodeLanguageId('ownCompletion');
			disposables.add(TokenizationRegistry.register('ownCompletion', {
				getInitialState: () => NullState,
				tokenizeEncoded: (line, _hasEOL, state) =>
					new EncodedTokenizationResult(new Uint32Array(kinds(line).flatMap(([at, kind]) => [at, id | kind << 8])), [], state),
			}));
			this.features = accessor.get(ILanguageFeaturesService);
			this.undos = accessor.get(IUndoRedoService);
			this.keys = accessor.get(IContextKeyService);
		});
		this.model = disposables.add(instantiateTextModel(services, this.text, 'ownCompletion', undefined, URI.parse('own:/completion')));
		if (next(5) === 0) { this.model.setEOL(1); this.isPair = true; }
		this.editor = disposables.add(instantiateTestCodeEditor(services, this.model, { ...this.options, hasTextFocus: true }));
		// When a line gets other tokens, Monaco tells where the cursors are in the middle of telling that the text changed, and
		// quick suggestions do not come back. It depends on what had tokens before, so here the events wait for their turn.
		const events = this.editor._getViewModel()._eventDispatcher, { _emitOutgoingEvents: emit } = events, { tokenization } = this.model;
		let isWaiting = false;
		events._emitOutgoingEvents = () => { if (!isWaiting) { emit.call(events); } };
		for (const name of ['tokenizeIfCheap', 'forceTokenization']) {
			const old = tokenization[name];
			tokenization[name] = line => { const was = isWaiting; isWaiting = true; try { old.call(tokenization, line); } finally { isWaiting = was; } };
		}
		// Redo of edits of the app brings back no selections in Monaco: the cursors stay where the text leaves them. It is so
		// here too (`tests/api/editor_edit_model.c`): the session may go on when these are recorded again.
		const { _applyRedo: redo } = this.model;
		this.model._applyRedo = (changes, ending, version, selections) => {
			this.end('redo of edits of the app', !selections?.length);
			redo.call(this.model, changes, ending, version, selections);
		};
		this.editor.hasWidgetFocus = () => true;
		// `atEndOfWord` looks at once, and a line without tokens yet has a word cut in two (`_findLanguageBoundaries`).
		disposables.add(this.editor.onDidChangeCursorSelection(() => { tokenization.forceTokenization(this.model.getLineCount()); this.looked = this.model.getVersionId(); }));
		// Monaco asks first the one that came last, and that is the order of the ones that are kept.
		[[2, []], [1, [':', '😀']], [0, ['.']]].forEach(([source, triggerCharacters]) => disposables.add(this.features.completionProvider.register({ language: 'ownCompletion' }, {
			_debugDisplayName: 'own', triggerCharacters,
			provideCompletionItems: (model, position, context, token) => new Promise(resolve => {
				this.calls.push({ token, call: [source, context.triggerKind, context.triggerCharacter ?? ''] });
				this.pending.push({ source, position, token, resolve });
			}),
			...(this.isLate ? { resolveCompletionItem: item => new Promise(resolve => { this.resolving.set(item, resolve); }) } : {}),
		})));
		this.snippet = disposables.add(this.editor.registerAndInstantiateContribution(SnippetController2.ID, SnippetController2));
		this.controller = disposables.add(this.editor.registerAndInstantiateContribution(SuggestController.ID, SuggestController));
		// In the order that the controller makes them.
		this.widget = this.controller.widget.value;
		this.controller._overtypingCapturer.value;
		this.controller._alternatives.value;
		const timer = this.controller.model._triggerQuickSuggest;
		timer.dispose();
		this.controller.model._triggerQuickSuggest = this.timer = {
			cancel() { this.run = undefined; }, cancelAndSet(run) { this.run = run; }, dispose() { this.run = undefined; },
		};
		// When what came is not enough and it asks again at once, Monaco shows the list that there was before. The core has only
		// the last one, so that is the one that is shown here too.
		const suggest = this.controller.model, { _onNewContext: look, trigger: ask } = suggest;
		let isAsking = false;
		suggest.trigger = options => {
			this.end('a request inside of another', isAsking);
			const was = isAsking;
			isAsking = true;
			try { ask.call(suggest, options); } finally { isAsking = was; }
		};
		suggest._onNewContext = (context, hasChanged) => {
			const isNew = hasChanged === undefined && suggest._completionModel && suggest._completionModel !== this.known;
			this.known = suggest._completionModel;
			// And the ones to put instead of what was accepted go with their list.
			if (isNew) { this.controller._alternatives.value.reset(); }
			if (isNew && this.widget._state >= 3) {
				suggest._onDidSuggest.fire({ completionModel: suggest._completionModel, triggerOptions: context.triggerOptions, isFrozen: false });
			}
			look.call(suggest, context, hasChanged);
		};
		// Several letters at once change the text several times, and Monaco looks at a list where nothing matches after each one.
		const { _refilterCompletionItems: refilter } = suggest;
		suggest._refilterCompletionItems = hasChanged => {
			this.end('several letters', hasChanged && this.refilters++ > 0 && suggest._completionModel?.items.length === 0);
			refilter.call(suggest, hasChanged);
		};
		const { _insertSuggestion: insert } = this.controller;
		this.controller._insertSuggestion = (event, flags) => {
			// Another one that waits for its other edits: Monaco starts another undo at the first letter for each one.
			this.hasListener ||= this.accepted !== undefined && this.resolving.has(this.accepted.completion);
			if (event?.item) { this.did.push(`accept ${event.item.completion.id ?? -1}`); this.accepted = event.item; this.look(event.item, flags); }
			const isInstead = (flags & 3) === 3 && this.isInstead;
			if (!isInstead) { this.origin = this.model.getValue(); this.undone = 0; this.hasEdits = false; }
			this.edit(() => insert.call(this.controller, event, flags));
			// One that writes nothing leaves the cursor where the one before did.
			this.hasStop = isInstead && this.origin === this.model.getValue();
		};
	}

	// Edits that change nothing are one more undo in Monaco, and trim the blanks that Enter left (`docs/DIVERGENCES.md`).
	edit(run) {
		const { model } = this, before = model.getValue(), { _trimAutoWhitespaceLines: lines } = model;
		run();
		if (before !== model.getValue()) { return; }
		this.hasIdle = this.hasStop = true;
		this.end('blanks trimmed by nothing', !!lines && lines !== model._trimAutoWhitespaceLines);
	}

	// One edit that changes nothing says too which blanks that Enter left are trimmed: it keeps the ones of its line.
	lookAtBlanks(edits) {
		const { model } = this, isNothing = ({ range, text }) => model.getValueInRange(range) === text;
		this.end('blanks trimmed by nothing', !!model._trimAutoWhitespaceLines && edits.some(isNothing));
	}

	// The offset of the place after the cursor, that says how much is written over.
	suffix() {
		const { _marker: marker } = this.controller._lineSuffix.value ?? {};
		return marker ? this.model.getOffsetAt(this.model.getDecorationRange(marker).getStartPosition()) : undefined;
	}

	// The accepted ones that are not as in the core (`docs/DIVERGENCES.md`): the session ends before them.
	look(item, flags) {
		const { model, editor, controller } = this, suffix = this.suffix();
		// A letter may accept there the one that was selected in a list before, and in the core only the one that is now.
		this.end('letter accepts another', flags === 2 && controller.widget.value.getFocusedItem()?.item !== item);
		// And the other edits that a letter brings make Monaco forget what was typed over.
		const { additionalTextEdits: edits = [], insertText } = item.completion;
		this.lookAtBlanks(edits);
		this.end('typed over forgotten', flags === 2 && edits.length > 0 && insertText.includes('$TM_') + insertText.includes('${TM_') > 0 && controller._overtypingCapturer.value._lastOvertyped.length > 0);
		// When nothing matches, Monaco orders its list again and still shows the one that there was.
		const { _list: list, _completionModel: shown, _state: state } = controller.widget.value;
		this.end('frozen in another order', state === 4 && shown.items.some((one, index) => index >= list.length || list.element(index) !== one));
		// Undo in Monaco joins the edits of a group, and the place after the cursor does not go back to where it was.
		if ((flags & 1) !== 0 && (flags & 2) !== 0 && this.isInstead) { this.end('place after the cursor', suffix !== this.before); } else { this.before = suffix; }
		// With several cursors whose texts touch, the primary one changes.
		const { overwriteBefore, overwriteAfter } = controller.getOverwriteInfo(item, (flags & 8) !== 0);
		const reach = (one, before, after) => model.validateRange(new Range(one.positionLineNumber, one.positionColumn - before, one.positionLineNumber, one.positionColumn + after));
		const all = editor.getSelections().map((one, _index, [first]) => {
			// Only the ones with the same text as the primary one are written over (`createEditsAndSnippetsFromSelections`).
			const isSame = (before, after) => model.getValueInRange(reach(first, before, after)) === model.getValueInRange(reach(one, before, after));
			const before = overwriteBefore > 0 && isSame(overwriteBefore, 0), after = overwriteAfter > 0 && isSame(0, overwriteAfter);
			const start = before ? reach(one, overwriteBefore, 0) : one, end = after ? reach(one, 0, overwriteAfter) : one;
			return [model.getOffsetAt(start.getStartPosition()), model.getOffsetAt(end.getEndPosition())];
		});
		all.sort((a, b) => a[0] - b[0] || a[1] - b[1]);
		this.end('texts that touch', all.some((one, index) => index > 0 && one[0] === all[index - 1][1]));
		// And if they are one over another its text does not go in, but its other edits do, and the list goes away.
		this.end('texts one over another', all.some((one, index) => index > 0 && one[0] < all[index - 1][1]));
		// Or its other edits may put them side by side.
		const others = edits.map(({ range }) => Range.lift(range)).map(range => [model.getOffsetAt(range.getStartPosition()), model.getOffsetAt(range.getEndPosition())]);
		this.end('texts that touch', all.length > 1 && others.some(([start, end]) => all.some(one => start <= one[1] && one[0] <= end)));
	}

	proposal(position) {
		const { next, model } = this;
		const isSnippet = next(3) === 0, { word } = model.getWordUntilPosition(position);
		const label = next(5) < 3 && word ? (next(4) === 0 ? word.toUpperCase() : word) + pick(next, ['', 'o', 'oBar', 'b', 'f', 'xx']) : pick(next, labels);
		const given = { label, kind: pick(next, [0, 1, 4, 17, 18, 28, 28]), insertText: pick(next, isSnippet ? snippets : inserts), id: this.ids++ };
		if (isSnippet) { given.insertTextRules = 4; }
		if (next(8) === 0) { given.insertTextRules = (given.insertTextRules ?? 0) | 1; }
		if (next(4) === 0) { given.insertText = given.label; delete given.insertTextRules; }
		if (this.isPair) { given.insertText = given.insertText.replaceAll('\n', '\r\n'); }
		if (next(4) === 0) { given.filterText = pick(next, labels); }
		if (next(4) === 0) { given.sortText = pick(next, ['a', 'b', 'c', '']); }
		if (next(6) === 0) { given.preselect = true; }
		if (next(8) === 0) { given.tags = [1]; }
		if (next(3) === 0) { given.commitCharacters = pick(next, [['.', '('], ['x'], ['o', '-'], ['()']]); }
		if (next(12) === 0) { given.command = { id: 'editor.action.triggerSuggest', title: '' }; }
		const { startColumn: start, endColumn: end } = model.getWordAtPosition(position) ?? { startColumn: position.column, endColumn: position.column };
		if (next(2) === 0) {
			const from = next(2) === 0 ? start : placeAt(model, position.lineNumber, Math.max(1, position.column - next(4))).column;
			const to = placeAt(model, position.lineNumber, position.column + next(3)).column, further = placeAt(model, position.lineNumber, Math.max(to, end)).column;
			const line = position.lineNumber;
			given.range = next(2) === 0 ? new Range(line, from, line, to) : { insert: new Range(line, from, line, to), replace: new Range(line, from, line, further) };
		}
		if (!this.isLate && next(5) === 0) { given.additionalTextEdits = this.edits(1 + next(2)); }
		return given;
	}

	// Some edits that do not touch, from one line to a later one.
	edits(count) {
		const { next, model } = this;
		const edits = [];
		for (let line = 1 + next(2); edits.length < count && line <= model.getLineCount(); line += 1 + next(2)) {
			const column = 1 + next(8), start = placeAt(model, line, column);
			const end = next(2) === 0 ? start : placeAt(model, line, column + next(4));
			edits.push({ range: Range.fromPositions(start, end), text: pick(next, inserted) });
		}
		return edits;
	}

	saved(item) {
		const { model } = this;
		const range = item.range && flat(item.range.insert ?? item.range), replace = item.range && flat(item.range.replace ?? item.range);
		return {
			i: item.id, l: item.label, f: item.filterText, s: item.sortText, t: item.insertText, k: item.kind, r: range && [...range, replace[3]],
			n: item.insertTextRules, p: item.preselect, d: item.tags && true, c: item.commitCharacters?.map(letters => letters[0]).join(''),
			g: item.command && true, e: item.additionalTextEdits?.map(edit => [flat(edit.range), edit.text]),
		};
	}

	// One thing that a person or the app does. Answers how it is written, or nothing if it could not be done.
	async act(kind) {
		const { next, editor, model, controller, widget } = this;
		const key = (id, handler) => handler ? editor.trigger('keyboard', id, handler) : editor.runCommand(id, {});
		if (kind === 'type') { const text = pick(next, typed); key('type', { text }); this.hasListener = false; return [kind, text]; }
		if (kind === 'left') { editor.runCommand(CoreEditingCommands.DeleteLeft, null); return [kind]; }
		if (kind === 'right') { editor.runCommand(CoreEditingCommands.DeleteRight, null); return [kind]; }
		if (kind === 'move') {
			const way = next(8);
			key([CoreNavigationCommands.CursorLeft, CoreNavigationCommands.CursorRight, CoreNavigationCommands.CursorLeft, CoreNavigationCommands.CursorRight,
				CoreNavigationCommands.CursorUp, CoreNavigationCommands.CursorDown, CoreNavigationCommands.CursorEnd, CoreNavigationCommands.CursorLeftSelect][way]);
			return [kind, way];
		}
		if (kind === 'select') {
			const place = () => placeAt(model, 1 + next(model.getLineCount()), 1 + next(12));
			const all = Array.from({ length: next(3) === 0 ? 2 : 1 }, () => { const start = place(), end = next(3) === 0 ? place() : start; return new Selection(start.lineNumber, start.column, end.lineNumber, end.column); });
			editor.setSelections(all);
			return [kind, all.map(one => [one.selectionStartLineNumber - 1, one.selectionStartColumn - 1, one.positionLineNumber - 1, one.positionColumn - 1])];
		}
		if (kind === 'undo' || kind === 'redo') {
			if (this.hasIdle) { return undefined; }
			const isPossible = kind === 'undo' ? model.canUndo() : model.canRedo(), text = model.getValue();
			model[kind]();
			// Undo that leaves the text as it is moves no cursor there.
			this.end('undo of nothing', isPossible && text === model.getValue());
			return [kind];
		}
		if (kind === 'edits') {
			const edits = this.edits(1 + next(2));
			const before = model.getValue();
			this.lookAtBlanks(edits);
			this.edit(() => editor.executeEdits('app', edits.map(edit => EditOperation.replaceMove(edit.range, edit.text))));
			// And the cursors forget in Monaco the column that they want.
			this.end('edits of nothing', before === model.getValue());
			return [kind, edits.map(edit => [flat(edit.range), edit.text])];
		}
		if (kind === 'ask') { controller.triggerSuggest(); return [kind]; }
		if (kind === 'best') { if (widget._state !== 0) { return undefined; } controller.triggerSuggestAndAcceptBest({ fallback: 'tab' }); return [kind]; }
		if (kind === 'tick') { const { run } = this.timer; this.timer.run = undefined; run?.(); return run && [kind]; }
		if (kind === 'answer') {
			// It may ask when the suggestions are already gone, or in the middle of asking another thing. Monaco takes any answer
			// that comes, in the order that they come, and here only the one to the last request counts (`docs/DIVERGENCES.md`).
			const live = this.live();
			this.pending = [];
			const answers = live.map(({ source, position, resolve }) => {
				const suggestions = Array.from({ length: next(6) === 0 ? 0 : 1 + next(6) }, () => this.proposal(position));
				const incomplete = next(5) === 0;
				resolve({ suggestions, incomplete });
				return [source, incomplete, suggestions.map(item => this.saved(item))];
			});
			return live.length > 0 ? [kind, answers] : undefined;
		}
		const isSeen = widget._state === 3 || widget._state === 4;
		if (kind === 'next') { if (!isSeen) { return undefined; } const way = next(5); [() => widget.selectNext(), () => widget.selectNext(), () => widget.selectPrevious(), () => widget.selectFirst(), () => widget.selectLast()][way](); return [kind, way]; }
		if (kind === 'accept') {
			if (!widget.getFocusedItem()) { return undefined; }
			const way = next(3);
			if (way === 2) { widget._onDidSelect.fire(widget.getFocusedItem()); } else { controller.acceptSelectedSuggestion(way === 0, way === 1); }
			return [kind, way];
		}
		if (kind === 'other') {
			if (!this.keys.getContextKeyValue('hasOtherSuggestions')) { return undefined; }
			// After undo, Monaco puts another one only if there is something else to undo (`docs/DIVERGENCES.md`).
			if (!model.canUndo() || this.hasStop) { return undefined; }
			// The undo of Monaco takes back what the app wrote after it too. The core does not put another one then.
			this.end('another one after edits of the app', this.isEdited);
			const isNext = next(3) !== 0, { accepted } = this;
			// When another one takes its place, Monaco still writes the other edits of the ones after the first, and more than once
			// if it is accepted again. The core never does (`docs/DIVERGENCES.md`), so here they never come.
			if (accepted && this.resolving.delete(accepted.completion)) { accepted._resolveCache = undefined; this.hasListener = true; }
			this.isInstead = true;
			if (isNext) { controller.acceptNextSuggestion(); } else { controller.acceptPrevSuggestion(); }
			this.isInstead = false;
			return [kind, isNext];
		}
		if (kind === 'late') {
			const resolve = this.accepted && this.resolving.get(this.accepted.completion);
			if (!resolve || this.accepted.isResolved) { return undefined; }
			// Monaco joins the changes that an undo takes back, and here they are as many as there were.
			if (this.undone > 1) { return undefined; }
			this.resolving.delete(this.accepted.completion);
			// An empty command is one more undo in Monaco (`docs/DIVERGENCES.md`).
			let edits = next(4) === 0 ? undefined : this.edits(1 + next(2));
			if (edits?.length === 0) { edits = undefined; }
			// And an edit that changes nothing trims there the blanks that Enter left.
			this.end('late edits of nothing', edits?.every(edit => model.getValueInRange(edit.range) === edit.text));
			resolve(edits && { additionalTextEdits: edits });
			return [kind, edits?.map(edit => [flat(edit.range), edit.text]) ?? null];
		}
		if (kind === 'cancel') { controller.cancelSuggestWidget(); return [kind]; }
		if (kind === 'place') { if (!this.snippet.isInSnippet()) { return undefined; } const isNext = next(4) !== 0; if (isNext) { this.snippet.next(); } else { this.snippet.prev(); } return [kind, isNext]; }
		if (kind === 'leave') { this.snippet.cancel(true); return [kind]; }
		if (kind === 'compose') {
			const text = pick(next, ['é', 'o', '.', 'ñ', 'f']);
			// The one that was replaced still waits there for the first letter, to start another undo.
			this.end('composing after a late one', this.hasListener);
			key('compositionStart', {});
			key('compositionType', { text: '´', replacePrevCharCnt: 0, replaceNextCharCnt: 0, positionDelta: 0 });
			key('compositionType', { text, replacePrevCharCnt: 1, replaceNextCharCnt: 0, positionDelta: 0 });
			key('compositionEnd', {});
			return [kind, text];
		}
		throw new Error(kind);
	}

	// What is seen now.
	seen() {
		const { editor, model, controller, widget, calls, did } = this;
		const items = widget._state >= 3 ? controller.widget.value._completionModel.items : [];
		const now = {
			t: model.getValue(), s: editor.getSelections().map(one => [one.selectionStartLineNumber - 1, one.selectionStartColumn - 1, one.positionLineNumber - 1, one.positionColumn - 1]),
			m: controller.model.state, v: Math.max(widget._state, 1) - 1, i: widget._state >= 3 ? widget._list.getFocus()[0] ?? -1 : -1,
			l: items.map(item => item.completion.id ?? `=${item.completion.label}`), q: this.timer.run ? 1 : 0, c: this.asked(calls.splice(0)), d: did.splice(0),
			e: widget.getFocusedItem() ? +(this.keys.getContextKeyValue('suggestionMakesTextEdit') ?? true) : -1,
			o: +(this.keys.getContextKeyValue('hasOtherSuggestions') ?? false), // When the text changes and the cursor does not, Monaco does not look again.
			w: this.looked === model.getVersionId() ? +(this.keys.getContextKeyValue('atEndOfWord') ?? false) : -1,
		};
		return now;
	}

	// Only the last request counts, and the ones that it cancelled may ask after it.
	asked(calls) {
		const { state, _requestToken: last } = this.controller.model;
		return calls.filter(({ token }) => state !== 0 && token === last?.token).map(({ call }) => call);
	}

	// The session ends before a step that the core does in another way (`docs/DIVERGENCES.md`).
	end(reason, isSo) {
		if (isSo) { this.over ??= reason; }
	}

	live() {
		const { state, _requestToken: last } = this.controller.model;
		return this.pending.filter(({ token }) => state !== 0 && !token.isCancellationRequested && token === last?.token);
	}

	// By chance alone, the list is hardly ever seen: what waits is answered, and what is seen is used.
	likely() {
		const { next, timer, widget, snippet } = this;
		if (next(20) >= 11) { return undefined; }
		if (this.live().length > 0) { return pick(next, ['answer', 'answer', 'answer', 'type', 'left']); }
		if (timer.run) { return 'tick'; }
		if (widget._state >= 3) { return pick(next, ['next', 'accept', 'accept', 'type', 'type', 'left', 'move']); }
		if (this.accepted && this.resolving.has(this.accepted.completion) && next(3) === 0) { return pick(next, ['late', 'late', 'type']); }
		if (this.keys.getContextKeyValue('hasOtherSuggestions')) { return 'other'; }
		if (snippet.isInSnippet() && next(2) === 0) { return pick(next, ['place', 'type']); }
		return undefined;
	}

	async run(count) {
		const usual = { type: 34, left: 9, right: 1, move: 6, select: 4, undo: 3, redo: 1, edits: 1, ask: 6, best: 3, tick: 22, answer: 26, next: 10, accept: 14, other: 5, late: 6, cancel: 1, place: 4, compose: 2 };
		const all = Object.entries(usual).flatMap(([kind, weight]) => Array(weight).fill(kind));
		await pause();
		this.model.tokenization.forceTokenization(this.model.getLineCount());
		const first = this.seen();
		const waiting = [];
		for (let step = 0; step < count; step++) {
			let kind = waiting.shift() ?? this.likely() ?? pick(this.next, all);
			// Undo joins the places of a snippet in Monaco, and its session goes on over a text that is gone
			// (`docs/DIVERGENCES.md`), so the snippet ends before.
			if (['undo', 'redo', 'other'].includes(kind) && this.snippet.isInSnippet()) { waiting.push(kind); kind = 'leave'; }
			const before = this.model.getValue(), version = this.model.getVersionId();
			this.refilters = 0;
			const done = await this.act(kind);
			if (!done) { continue; }
			await pause();
			if ((version !== this.model.getVersionId() || kind === 'late') && before === this.model.getValue()) {
				this.hasIdle = true;
				this.hasStop ||= kind === 'late';
			}
			this.model.tokenization.forceTokenization(this.model.getLineCount());
			// The place after the cursor is never half a letter in the core (`docs/DIVERGENCES.md`).
			const { _marker: marker } = this.controller._lineSuffix.value ?? {}, place = marker && this.model.getDecorationRange(marker).getStartPosition();
			// Edits of the app after a proposal may be in its undo, which then takes back several changes.
			this.hasEdits ||= kind === 'edits';
			this.isEdited = kind === 'edits' || (this.isEdited && !['accept', 'best', 'type'].includes(kind));
			if (kind === 'undo' || kind === 'redo') { this.undone += this.hasEdits ? 2 : 1; }
			if (this.over) { break; }
			if (place && !this.model.validatePosition(place).equals(place)) { break; }
			this.steps.push([...done, this.seen()]);
			if (globalThis.__cursorTrouble) { break; }
		}
		return { text: this.text, isPair: this.isPair ?? false, isLate: this.isLate, options: { ...this.options, suggestSelection: this.selection }, over: this.over, first, steps: this.steps };
	}
}

const [part, parts, seed = 0, many = 300] = (new URL(import.meta.url).search.slice(1) || '0/1').split('/').map(Number);
let mine;
const { stop } = __cursor;
__cursor.stop = passed => { const { reasons } = stop(passed); const result = { reasons: reasons.filter(reason => mine === undefined || /test itself/.test(reason)), ...mine }; mine = undefined; return result; };

suite('Blinky: completion', () => {
	for (let index = 0; index < many; index++) {
		if (index % parts !== part) { continue; }
		test(`session ${index}`, async () => {
			const disposables = new DisposableStore();
			try { mine = await new Session(chance(seed + 1000 + index * 7919), disposables).run(40); } finally { disposables.dispose(); }
		});
	}
});
