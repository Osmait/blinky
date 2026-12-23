// Writes `parity/recorded/folds.jsonl`: which lines the folds of Monaco hide in random sessions, with its real editor, its
// `FoldingController` and its actions, and where the guides of indentation are.
//
// Usage: node oracle/folds.mjs VSCODE DEFINITIONS OUTPUT COUNT [FIRST_SEED]
//
// Each line is a session: whether the `app` has ranges, its `language`
// (C#, Python, one without any rule, or plain text), `tab` and `indent`, its `text`, its `options` (`folding`, whether the
// ranges of the app count, `foldingImportsByDefault`, `unfoldOnClickAfterEndOfLine` and `foldingMaximumRegions`) and its
// `steps`. Lines count from zero, and places are bytes of the text. A step is `do`, its name and what it needs, and what
// there is after it:
// `ranges` if Monaco asked the app for them, `moves` each time that the folds set the selections, with what they asked and
// what there was then, `cursors` what is selected if something else moved it, `folds` as `0-3+ 5-9u`, and `hidden` lines. What
// is not there is as in the step before. In `folds`, `+` is folded, `u` made by hand, `r` recovered, and `c`, `i`, `g` and `o`
// what the app said that it is: a comment, imports, a region, or something else.
//
// Monaco waits after each change, and here it waits only until the step ends. A step that starts with an edit does not wait
// at all unless it is `settle`. What the cursor opens happens in `reveal`, and not 200 ms after it moves.
//
// Two mistakes of Monaco are not here, and `docs/DIVERGENCES.md` has them. After an edit, its view may keep lines hidden that
// the folds show: it compares the new ranges with where the old ones went, and not with the lines. Here they are set again.
// And `gotoNextFold` goes to the first line when there is nothing after the last range: nobody asks for it there. It says how
// many of both there were.
import fs from 'node:fs';
import './page.mjs';
import { grammarsLoad } from './grammars.mjs';
import { monaco, random as seeded } from './lib.mjs';

const [vscode, definitions, output, count, firstSeed = '1'] = process.argv.slice(2);
const { createCodeEditorServices, instantiateTestCodeEditor } = await monaco(vscode, 'test/browser/testCodeEditor.js');
const { instantiateTextModel } = await monaco(vscode, 'test/common/testTextModel.js');
const { FoldingController } = await monaco(vscode, 'contrib/folding/browser/folding.js');
const { getNextFoldLine } = await monaco(vscode, 'contrib/folding/browser/foldingModel.js');
const { EditorExtensionsRegistry } = await monaco(vscode, 'browser/editorExtensions.js');
const { CoreEditingCommands } = await monaco(vscode, 'browser/coreCommands.js');
const { MouseTargetType } = await monaco(vscode, 'browser/editorBrowser.js');
const { ILanguageConfigurationService } = await monaco(vscode, 'common/languages/languageConfigurationRegistry.js');
const { ILanguageService } = await monaco(vscode, 'common/languages/language.js');
const { ILanguageFeaturesService } = await monaco(vscode, 'common/services/languageFeatures.js');
const { ILanguageFeatureDebounceService } = await monaco(vscode, 'common/services/languageFeatureDebounce.js');
const { Range } = await monaco(vscode, 'common/core/range.js');
const { Selection } = await monaco(vscode, 'common/core/selection.js');
const { Position } = await monaco(vscode, 'common/core/position.js');
const { ServiceCollection } = await monaco(vscode, '../platform/instantiation/common/serviceCollection.js');
const { Emitter } = await monaco(vscode, '../base/common/event.js');
const { DisposableStore } = await monaco(vscode, '../base/common/lifecycle.js');

// It waits 200 ms after the cursor moves, and here `reveal` says when.
FoldingController.prototype.onCursorPositionChanged = () => { };
const actions = new Map([...EditorExtensionsRegistry.getEditorActions()].map(action => [action.id, action]));
const languages = (await grammarsLoad(definitions)).filter(({ name }) => ['csharp', 'python', 'plaintext'].includes(name));
const NEVER = 1e9;
const KINDS = ['comment', 'imports', 'region', 'inner'];
let staleViews = 0, lostGoes = 0;
const LETTERS = { comment: 'c', imports: 'i', region: 'g', inner: 'o' };

function lineOf(random) {
	const words = ['a', 'b c', 'if (x) {', '}', 'el niño', '日本', 'using a;', '/* a', '*/', "'''", '#region a', '#endregion',
		'#regional', '#endregion b', '// c', '😀 d'];
	const blanks = ['', '', '  ', '\t', '    \t'];
	if (random(6) === 0) { return blanks[random(blanks.length)]; }
	return blanksOf(random) + words[random(3) === 0 ? random(words.length) : random(4)];
}
function blanksOf(random) {
	if (random(12) === 0) { return [' ', '   ', ' \t', '\t', '\t\t ', '  \t  '][random(6)]; }
	return '  '.repeat(random(3) === 0 ? random(7) : random(4));
}
const linesOf = (random, most) => Array.from({ length: 1 + random(most) }, () => lineOf(random)).join('\n');

function rangesOf(random, lines) {
	if (random(12) === 0) { return null; } // The indentation says them.
	return Array.from({ length: random(random(8) === 0 ? 30 : 10) }, () => {
		const start = 1 + random(lines + (random(10) === 0 ? 3 : 0));
		const end = random(15) === 0 ? 1 + random(lines + 3) : start + random(random(3) === 0 ? lines : 6);
		return { start, end, ...(random(3) > 0 ? {} : { kind: { value: KINDS[random(KINDS.length)] } }) };
	});
}

// Ranges that touch are one.
const joined = text => {
	const spans = [];
	for (const [first, last] of text === '' ? [] : text.split(' ').map(span => span.split('-').map(Number))) {
		const before = spans[spans.length - 1];
		if (before && first <= before[1] + 1) { before[1] = Math.max(before[1], last); } else { spans.push([first, last]); }
	}
	return spans.map(span => span.join('-')).join(' ');
};

class Session {
	constructor(seed) {
		const random = this.random = seeded(seed);
		this.languageIndex = random(4);
		this.language = ['csharp', 'python', 'nothing', 'plaintext'][this.languageIndex];
		this.store = new DisposableStore();
		this.usesRanges = random(3) === 0;
		this.options = [random(30) > 0, random(6) > 0, random(3) === 0, random(3) === 0, random(4) === 0 ? 10 + random(8) : 5000];
		this.steps = [];
		this.batches = [];
		this.moves = [];
		const debounce = { get: () => NEVER, update: () => NEVER, default: () => NEVER }; // `settled` ends the wait.
		const services = new ServiceCollection([ILanguageFeatureDebounceService, { for: () => debounce }]);
		const instantiation = createCodeEditorServices(this.store, services);
		this.instantiation = instantiation;
		if (this.language !== 'plaintext') {
			this.store.add(instantiation.get(ILanguageService).registerLanguage({ id: this.language }));
		}
		const about = languages.find(({ name }) => name === this.language);
		if (about) { this.store.add(instantiation.get(ILanguageConfigurationService).register(this.language, about.conf)); }
		this.record = {
			seed, app: Number(this.usesRanges), language: this.languageIndex, tab: [4, 4, 2, 8, 3][random(5)], indent: [4, 2, 2, 8, 3][random(5)],
			text: linesOf(random, random(6) === 0 ? 90 : 25), options: this.options.map(Number), steps: this.steps,
		};
		this.model = this.store.add(instantiateTextModel(instantiation, this.record.text, this.language,
			{ tabSize: this.record.tab, indentSize: this.record.indent, insertSpaces: true, detectIndentation: false }));
		this.text = this.record.text;
		this.rangesRegister(instantiation);
		this.store.add(this.model.onDidChangeContent(event => this.changed(event)));
		this.editor = this.store.add(instantiateTestCodeEditor(instantiation, this.model, this.optionsOf()));
		this.view = this.editor.getViewModel();
		this.controller = this.editor.registerAndInstantiateContribution(FoldingController.ID, FoldingController);
		this.selectionsWatch();
		this.hiddenMend();
		this.known = this.cursors();
	}

	rangesRegister(instantiation) {
		if (!this.usesRanges) { return; }
		this.rangesChanged = this.store.add(new Emitter());
		this.ranges = rangesOf(this.random, this.model.getLineCount());
		this.store.add(instantiation.get(ILanguageFeaturesService).foldingRangeProvider.register(this.language, {
			onDidChange: this.rangesChanged.event,
			provideFoldingRanges: () => { this.wasAsked = true; return this.ranges; },
		}));
	}

	optionsOf() {
		const [folding, given, foldingImportsByDefault, unfoldOnClickAfterEndOfLine, foldingMaximumRegions] = this.options;
		return { folding, foldingStrategy: given ? 'auto' : 'indentation', foldingImportsByDefault, unfoldOnClickAfterEndOfLine,
			foldingMaximumRegions, autoIndent: 'keep', autoClosingBrackets: 'never', wordBasedSuggestions: 'off' };
	}

	// ----------------------------------------------------------------------------------------- What it says

	byteOf(position) {
		const before = this.model.getValueInRange(new Range(1, 1, position.lineNumber, position.column));
		return Buffer.byteLength(before);
	}
	selectionOf = selection => [this.byteOf(new Position(selection.selectionStartLineNumber, selection.selectionStartColumn)),
		this.byteOf(new Position(selection.positionLineNumber, selection.positionColumn))];
	cursors() { return this.editor.getSelections().map(this.selectionOf); }

	// What `forceMoveMarkers` says is in the change, though nobody hears of it.
	changed(event) {
		const size = (from, to) => Buffer.byteLength(this.text.slice(from, to));
		this.batches.push([...event.changes].reverse().sort((a, b) => a.rangeOffset - b.rangeOffset).map(change => [size(0, change.rangeOffset),
			size(0, change.rangeOffset + change.rangeLength), change.text, change.forceMoveMarkers ? 1 : 0]));
		this.text = this.model.getValue();
		if (this.usesRanges) { this.ranges = rangesOf(this.random, this.model.getLineCount()); }
	}

	selectionsWatch() {
		for (const name of ['setSelections', 'setSelection']) {
			const before = this.editor[name].bind(this.editor);
			this.editor[name] = selections => {
				const asked = (Array.isArray(selections) ? selections : [Selection.liftSelection({
					selectionStartLineNumber: selections.startLineNumber, selectionStartColumn: selections.startColumn,
					positionLineNumber: selections.endLineNumber, positionColumn: selections.endColumn,
				})]).map(this.selectionOf);
				before(selections);
				if (!this.isOutside) { this.moves.push([asked, this.known = this.cursors()]); }
			};
		}
	}

	hiddenMend() {
		const before = this.editor.setHiddenAreas.bind(this.editor);
		this.editor.setHiddenAreas = (ranges, source) => {
			before(ranges, source);
			const asked = ranges.map(range => `${range.startLineNumber - 1}-${range.endLineNumber - 1}`).join(' ');
			if (this.hiddenText() === joined(asked)) { return; }
			staleViews++;
			before([], source);
			before(ranges, source);
			if (this.hiddenText() !== joined(asked)) { throw new Error(`${this.record.seed}: ${this.hiddenText()} is not ${asked}`); }
		};
	}

	foldsText() {
		const folding = this.controller.foldingModel;
		if (!folding) { return ''; }
		const { regions } = folding;
		return Array.from({ length: regions.length }, (_, at) => {
			const range = this.model.getDecorationRange(folding._editorDecorationIds[at]);
			const type = regions.getType(at);
			return `${range.startLineNumber - 1}-${range.endLineNumber - 1}${['', 'u', 'r'][regions.getSource(at)]}${
				type === undefined ? '' : LETTERS[type]}${regions.isCollapsed(at) ? '+' : ''}`;
		}).join(' ');
	}

	hiddenText() {
		const converter = this.view.coordinatesConverter, spans = [];
		for (let line = 1; line <= this.model.getLineCount(); line++) {
			if (converter.modelPositionIsVisible(new Position(line, 1))) { continue; }
			const last = spans[spans.length - 1];
			if (last?.[1] === line - 2) { last[1] = line - 1; } else { spans.push([line - 1, line - 1]); }
		}
		return spans.map(span => span.join('-')).join(' ');
	}

	async step(name, args, act, { waits = true, waitsFirst = false, movesCursors = false } = {}) {
		this.moves = [];
		this.batches = [];
		this.wasAsked = false;
		const ranges = this.ranges;
		if (waitsFirst) { await this.settled(); }
		const answer = await act();
		if (waits) { await this.settled(); }
		const step = { do: [name, ...(name === 'edit' ? [this.batches] : args)] };
		if (answer !== undefined) { step.answer = answer; }
		if (this.wasAsked) { step.ranges = ranges?.map(({ start, end, kind }) => [start - 1, end - 1, kind ? 1 + KINDS.indexOf(kind.value) : 0]) ?? null; }
		if (this.moves.length > 0) { step.moves = this.moves; }
		const cursors = this.cursors();
		if (JSON.stringify(cursors) !== JSON.stringify(this.known)) {
			if (!movesCursors) { throw new Error(`${this.record.seed}: ${name} moved the cursors`); }
			step.cursors = this.known = cursors;
		}
		const folds = this.foldsText(), hidden = this.hiddenText();
		if (folds !== this.folds) { step.folds = this.folds = folds; }
		if (hidden !== this.hidden) { step.hidden = this.hidden = hidden; }
		this.steps.push(step);
	}
	// Until what waits has ended, and then nothing else waits.
	async settled() {
		const promise = this.controller.getFoldingModel(), delayer = this.controller.updateScheduler;
		if (delayer?.doResolve) {
			delayer.cancelTimeout();
			delayer.doResolve(null);
		}
		await promise;
		this.isStale = false;
		if (promise !== this.controller.getFoldingModel()) { await this.settled(); }
	}

	// ------------------------------------------------------------------------------------------ What it does

	outside(act) {
		this.isOutside = true;
		try { return act(); } finally { this.isOutside = false; }
	}
	place() {
		const line = 1 + this.random(this.model.getLineCount()), most = this.model.getLineMaxColumn(line);
		const column = this.random(3) === 0 ? 1 : this.random(3) === 0 ? most : 1 + this.random(most);
		return this.model.validatePosition(new Position(line, column));
	}

	select() {
		const { random } = this;
		const selections = Array.from({ length: random(4) === 0 ? 2 + random(2) : 1 }, () => {
			const start = this.place(), end = random(3) === 0 ? this.place() : start;
			return new Selection(start.lineNumber, start.column, end.lineNumber, end.column);
		});
		return this.step('select', [], () => this.outside(() => this.editor.setSelections(selections)), { waits: false, movesCursors: true });
	}

	textOf() {
		const { random } = this;
		const texts = ['x', ' ', '\n', '\n\n', '  ', '\t', '#region\n', 'a\n  b\n', '\n    c'];
		return random(5) === 0 ? `${linesOf(random, 6)}${random(2) === 0 ? '\n' : ''}` : texts[random(texts.length)];
	}
	rangeOf() {
		const { random, model } = this;
		const start = this.place();
		if (random(2) === 0) { return Range.fromPositions(start); }
		if (random(3) === 0) { // Whole lines.
			const last = Math.min(model.getLineCount(), start.lineNumber + random(4));
			return last < model.getLineCount() ? new Range(start.lineNumber, 1, last + 1, 1)
				: new Range(start.lineNumber, 1, last, model.getLineMaxColumn(last));
		}
		const end = random(4) === 0 ? this.place()
			: model.validatePosition(new Position(start.lineNumber + random(3), start.column + random(5)));
		return Range.fromPositions(...(Position.isBeforeOrEqual(start, end) ? [start, end] : [end, start]));
	}
	editsOf() {
		const edits = [];
		for (let more = this.random(4) === 0 ? 3 : 1; more > 0; more--) {
			const range = this.rangeOf();
			if (edits.some(edit => Range.areIntersectingOrTouching(edit.range, range))) { continue; }
			edits.push({ range, text: range.isEmpty() || this.random(2) === 0 ? this.textOf() : '', forceMoveMarkers: this.random(4) === 0 });
		}
		return edits;
	}
	edit() {
		const { random, editor, model } = this;
		const kind = random(10);
		this.isStale = true;
		return this.step('edit', [], () => this.outside(() => {
			if (kind < 5) { editor.executeEdits('test', this.editsOf()); } else if (kind < 7) {
				editor.trigger('keyboard', 'type', { text: random(3) === 0 ? '\n' : 'xy z'[random(4)] });
			} else if (kind === 7) { CoreEditingCommands[random(2) === 0 ? 'DeleteLeft' : 'DeleteRight'].runEditorCommand(null, editor, null); } else {
				model[random(3) === 0 ? 'redo' : 'undo']();
			}
			if (random(2) === 0) { editor.pushUndoStop(); }
		}), { waits: false, movesCursors: true });
	}

	run(name, args) {
		return this.instantiation.invokeFunction(accessor => actions.get(`editor.${name}`).runEditorCommand(accessor, this.editor, args));
	}
	async command() {
		const { random } = this;
		const names = ['foldRecursively', 'unfoldRecursively', 'toggleFold', 'toggleFold', 'toggleFoldRecursively', 'foldAll', 'unfoldAll',
			'foldAllBlockComments', 'foldAllMarkerRegions', 'unfoldAllMarkerRegions', 'foldAllExcept', 'unfoldAllExcept', 'gotoParentFold',
			'gotoPreviousFold', 'gotoNextFold', 'toggleImportFold', 'createFoldingRangeFromSelection', 'createFoldingRangeFromSelection',
			'removeManualFoldingRanges', 'foldLevel1', 'foldLevel2', 'foldLevel3', 'foldLevel7'];
		if (random(3) > 0) {
			let name = names[random(names.length)];
			if (name === 'gotoNextFold') {
				await this.settle();
				const folding = this.controller.foldingModel;
				if (folding && getNextFoldLine(this.editor.getSelections()[0].startLineNumber, folding) === 0) {
					lostGoes++;
					name = 'gotoPreviousFold';
				}
			}
			return this.step(name, [], () => this.run(name), { waitsFirst: true });
		}
		const name = random(3) > 0 ? 'fold' : 'unfold', args = {};
		if (random(3) === 0) { args.levels = 1 + random(4); }
		if (random(3) === 0) { args.direction = random(2) === 0 ? 'up' : 'down'; }
		if (random(4) === 0) {
			args.selectionLines = Array.from({ length: random(3) }, () => random(this.model.getLineCount())).sort((a, b) => a - b);
		}
		return this.step(name, [args.levels ?? 0, args.direction ?? '', args.selectionLines ?? null], () => this.run(name, args),
			{ waitsFirst: true });
	}

	reveal() {
		return this.step('reveal', [], () => { if (this.controller.hiddenRangeModel?.hasRanges()) { this.controller.revealCursor(); } },
			{ waitsFirst: true });
	}

	async press() {
		const { random, model } = this;
		if (this.isStale) { await this.settle(); }
		const line = random(3) > 0 && this.folds ? 1 + Number(this.folds.split(' ')[random(this.folds.split(' ').length)].split('-')[0])
			: 1 + random(model.getLineCount());
		const where = random(3), [altKey, shiftKey, middleButton] = [random(4) === 0, random(4) === 0, random(8) === 0];
		const column = where === 0 ? 1 : model.getLineMaxColumn(line);
		const target = {
			range: new Range(line, column, line, column), element: { offsetLeft: 0 }, detail: { offsetX: 8, isAfterLines: false },
			type: [MouseTargetType.GUTTER_LINE_DECORATIONS, MouseTargetType.CONTENT_TEXT, MouseTargetType.CONTENT_EMPTY][where],
		};
		const event = { target, event: { leftButton: !middleButton, middleButton, altKey, shiftKey } };
		return this.step('press', [line - 1, where, Number(altKey), Number(shiftKey || middleButton)], () => {
			this.controller.onEditorMouseDown(event);
			this.controller.onEditorMouseUp(event);
		});
	}

	settle() { return this.step('settle', [], () => { }); }

	save() {
		return this.step('save', [], () => {
			const { collapsedRegions, foldedImports } = this.saved = this.controller.saveViewState() ?? {};
			return [Number(foldedImports ?? false), (collapsedRegions ?? []).map(region => [region.startLineNumber - 1, region.endLineNumber - 1,
				Number(region.isCollapsed ?? false), region.source ?? 0, region.checksum ?? 0])];
		}, { waits: false });
	}
	async restore() {
		if (this.isStale) { await this.settle(); }
		if (!this.saved) { await this.save(); }
		const [isImports, regions] = [Number(this.saved?.foldedImports ?? false), this.saved?.collapsedRegions ?? []];
		return this.step('restore', [isImports, regions.map(region => [region.startLineNumber - 1, region.endLineNumber - 1,
			Number(region.isCollapsed ?? false), region.source ?? 0, region.checksum ?? 0])], () => this.controller.restoreViewState(this.saved), { waits: false });
	}

	option() {
		const { random, options } = this;
		const which = random(8);
		if (which === 0) { options[0] = !options[0]; } else if (which === 1) { options[4] = random(2) === 0 ? 10 + random(8) : 5000; }
		else { options[1 + which % 3] = !options[1 + which % 3]; }
		return this.step('options', options.map(Number), () => this.editor.updateOptions(this.optionsOf()));
	}

	forget() {
		if (!this.usesRanges) { return undefined; }
		this.ranges = rangesOf(this.random, this.model.getLineCount());
		return this.step('forget', [], () => this.rangesChanged.fire());
	}

	guides() {
		const { random, model } = this;
		const lines = model.getLineCount();
		const first = 1 + random(lines), last = Math.min(lines, first + random(random(3) === 0 ? lines : 8));
		const line = 1 + random(lines), from = 1 + random(line), to = line + random(lines - line + 1);
		const [least, most] = random(2) === 0 ? [1, lines] : [from, to];
		return this.step('guides', [first - 1, last - first + 1, line - 1, least - 1, most - 1], () => {
			const active = model.guides.getActiveIndentGuide(line, least, most);
			return [model.guides.getLinesIndentGuides(first, last), [active.startLineNumber - 1, active.endLineNumber - 1, active.indent]];
		}, { waits: false });
	}

	async play() {
		const { random } = this;
		if (random(8) === 0) { // What was kept of another session, before anything is found.
			const lines = this.text.split('\n').length;
			let line = 0;
			const collapsedRegions = [];
			while (line + 2 < lines && random(5) > 0) {
				const start = line + 1 + random(3), end = start + 1 + random(4);
				collapsedRegions.push({ startLineNumber: start, endLineNumber: end, isCollapsed: random(4) > 0, source: random(3) });
				line = random(2) === 0 ? start : end;
			}
			this.saved = { collapsedRegions, foldedImports: random(2) === 0 };
			await this.restore();
		}
		await this.settle();
		for (let more = 10 + random(40); more > 0; more--) {
			const kind = random(40);
			if (kind < 8) { await this.select(); } else if (kind < 16) { await this.edit(); } else if (kind < 29) { await this.command(); }
			else if (kind < 31) { await this.reveal(); } else if (kind < 34) { await this.press(); } else if (kind === 34) { await this.save(); }
			else if (kind === 35) { await this.restore(); } else if (kind === 36) { await this.option(); } else if (kind === 37) { await this.forget(); }
			else { await this.guides(); }
		}
		await this.settle();
		this.store.dispose();
		return this.record;
	}
}

const sessions = [];
for (let seed = Number(firstSeed); seed < Number(firstSeed) + Number(count); seed++) {
	const session = new Session(seed);
	session.isStale = true;
	sessions.push(JSON.stringify(await session.play()));
}
fs.writeFileSync(output, `${sessions.join('\n')}\n`);
console.log(`${sessions.length} sessions, ${staleViews} views that were not right, and ${lostGoes} goes to nowhere`);
process.exit(0);
