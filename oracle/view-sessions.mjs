// Writes `parity/recorded/view-sessions.jsonl`: how the cursors of Monaco move over a view with wrapping, hidden lines
// and hints, in random sessions.
//
// Usage: node oracle/view-sessions.mjs VSCODE OUTPUT COUNT [FIRST_SEED]
//
// The first line of the output has the letters where a line may be cut, and each other one is one session. `column` is where its rows are cut, or zero, and `indent` how: none, same,
// one more or two more. A hint has its line and byte, whether it goes after what sticks to it, its letters, and where
// the cursor may stop: both sides, right, left or none. A step is its name and arguments: a place of the text is a line
// and a byte, and a place of the view a row and a byte without its blanks. After each one come the `cursors`: the two
// ends of what the selection started with, the place, the same three in the view, what they want to keep at the start
// and at the place, and what it started with: letters, a word or a line. `seen` are the rows that are whole on the
// screen, and `text` the text after an edit.
import fs from 'node:fs';
import './page.mjs';
import { monaco, random as seeded } from './lib.mjs';

const [vscode, output, count, firstSeed = '1'] = process.argv.slice(2);
// Of 100,000 sessions, the ones that notice what the first 400 do not: tabs of indentation in rows that are not the
// first one, half of a letter below, a row without text that starts with a hint, and the side where a column selection
// ends. They are added when no first seed is given.
const RARE = [8000197, 4000601, 8007694, 3002340, 7001712, 3007133, 7000490, 8000166];
const { createTextModel } = await monaco(vscode, 'test/common/testTextModel.js');
const { testViewModelOfModel } = await monaco(vscode, 'test/browser/viewModel/testViewModel.js');
const { Position } = await monaco(vscode, 'common/core/position.js');
const { Range } = await monaco(vscode, 'common/core/range.js');
const { ModelDecorationOptions } = await monaco(vscode, 'common/model/textModel.js');
const { CoreNavigationCommands: navigation, CoreEditingCommands: editing } = await monaco(vscode, 'browser/coreCommands.js');
const { EditorOptions } = await monaco(vscode, 'common/config/editorOptions.js');
const { CursorMoveCommands } = await monaco(vscode, 'common/cursor/cursorMoveCommands.js');

const words = ['a', 'word', 'long_name', '(', ') ', ' ', '  ', '    ', '\t', ', ', 'x = 1;', 'ñandú', '漢字', '👍🏽', 'é', '\n', '\n', '\n    ', '\n\t', '\n      '];
const moves = {
	CursorLeft: 5, CursorLeftSelect: 2, CursorRight: 5, CursorRightSelect: 2, CursorUp: 5, CursorUpSelect: 2, CursorDown: 5, CursorDownSelect: 2,
	CursorPageUp: 1, CursorPageDown: 1, CursorPageDownSelect: 1, CursorHome: 3, CursorHomeSelect: 1, CursorEnd: 3, CursorEndSelect: 1,
	CursorLineStart: 1, CursorLineEnd: 1, CursorLineEndSelect: 1, CursorTop: 1, CursorBottom: 1, CancelSelection: 1, RemoveSecondaryCursors: 1,
	CursorColumnSelectLeft: 1, CursorColumnSelectRight: 2, CursorColumnSelectUp: 1, CursorColumnSelectDown: 2,
	CursorMove: 14, MoveTo: 3, MoveToSelect: 3, LineSelect: 1, LineSelectDrag: 2, WordSelect: 1, WordSelectDrag: 1, ColumnSelect: 2,
	addUp: 1, addDown: 2, type: 2, deleteLeft: 1, deleteRight: 1, hide: 2, wrap: 1, scroll: 1,
};
const bag = Object.entries(moves).flatMap(([name, times]) => Array(times).fill(name));
const to = {
	left: ['character', 'halfLine'], right: ['character', 'halfLine'], up: ['line', 'wrappedLine', 'foldedLine'], down: ['line', 'wrappedLine', 'foldedLine'],
	prevBlankLine: ['line', 'wrappedLine'], nextBlankLine: ['line', 'wrappedLine'], wrappedLineStart: [], wrappedLineFirstNonWhitespaceCharacter: [],
	wrappedLineColumnCenter: [], wrappedLineEnd: [], wrappedLineLastNonWhitespaceCharacter: [], viewPortTop: [], viewPortCenter: [], viewPortBottom: [],
	viewPortIfOutside: [],
};
const bytes = text => Buffer.byteLength(text);

const broken = {}; // How many sessions ended before their time, for each command.
const ended = ([name]) => { broken[name] = (broken[name] ?? 0) + 1; };

function session(seed) {
	const random = seeded(seed), pick = list => list[random(list.length)];
	const text = Array.from({ length: random(50) }, () => pick(words)).join('');
	const model = createTextModel(text);
	const column = random(4) ? 6 + random(20) : 0, indent = random(4), sticky = random(4) === 0;
	const anywhere = () => model.validatePosition(model.getPositionAt(random(model.getValueLength() + 1)));
	const spot = p => [p.lineNumber - 1, bytes(model.getLineContent(p.lineNumber).slice(0, p.column - 1))];
	const hints = Array.from({ length: random(3) ? random(4) : 0 }, () => [anywhere(), random(2), pick(['i', ': int', 'a longer hint ', 'é: 漢']), random(4)]);
	const ids = model.deltaDecorations([], hints.map(([place, after, content, cursorStops]) => ({
		range: Range.fromPositions(place),
		options: ModelDecorationOptions.register({
			description: 'hint', showIfCollapsed: true, [after ? 'after' : 'before']: { content, cursorStops },
		}),
	})));
	const wrapped = column => ({ wordWrap: column ? 'wordWrapColumn' : 'off', wordWrapColumn: column });
	const options = {
		...wrapped(column), wrappingIndent: ['none', 'same', 'indent', 'deepIndent'][indent], stickyTabStops: sticky,
		fontSize: 14, fontFamily: 'mono', autoIndent: 'none', dimension: { width: 1000, height: 120 },
	};
	const recorded = { seed, text, column, indent, sticky, hints: hints.map(([place, ...rest]) => [...spot(place), ...rest]), steps: [] };
	testViewModelOfModel(model, options, (view, _, configuration) => {
		const converter = view.coordinatesConverter;
		const seenSpot = p => {
			const content = view.getLineContent(p.lineNumber), blanks = view.getLineMinColumn(p.lineNumber) - 1;
			return [p.lineNumber - 1, bytes(content.slice(blanks, Math.max(blanks, p.column - 1)))];
		};
		const cursors = () => view.getCursorStates().map(({ modelState: m, viewState: v }) => [
			...spot(m.selectionStart.getStartPosition()), ...spot(m.selectionStart.getEndPosition()), ...spot(m.position),
			...seenSpot(v.selectionStart.getStartPosition()), ...seenSpot(v.selectionStart.getEndPosition()), ...seenSpot(v.position),
			m.selectionStartLeftoverVisibleColumns, m.leftoverVisibleColumns, m.selectionStartKind,
		]);
		const seen = () => { const r = view.getCompletelyVisibleViewRange(); return [r.startLineNumber - 1, r.endLineNumber - 1]; };
		recorded.page = view.cursorConfig.pageSize;
		let now = text;
		const hide = areas => view.setHiddenAreas(areas.map(([line, many]) => new Range(line + 1, 1, line + many, 1)));
		const hiddenNow = () => {
			const areas = [];
			for (let line = 0; line < model.getLineCount(); line++) {
				if (converter.modelPositionIsVisible(new Position(line + 1, 1))) { continue; }
				const last = areas.at(-1);
				if (last && last[0] + last[1] === line) { last[1]++; } else { areas.push([line, 1]); }
			}
			return areas;
		};
		const mouse = () => {
			const line = 1 + random(view.getLineCount()), low = view.getLineMinColumn(line);
			let at = low + random(view.getLineMaxColumn(line) - low + 1);
			if (/[\udc00-\udfff]/.test(view.getLineContent(line)[at - 1] ?? '')) { at--; } // Never inside of a letter.
			const wanted = new Position(line, at);
			// As the mouse does: the place of the view is the one of a place of the text.
			const position = converter.convertViewPositionToModelPosition(wanted);
			const viewPosition = converter.validateViewPosition(view.normalizePosition(wanted, 2), position);
			return { position, viewPosition };
		};
		// The center of a row may be inside of a letter for Monaco. Here it never is, so the session ends before that.
		const isInside = p => /[\udc00-\udfff]/.test(view.getLineContent(p.lineNumber)[p.column - 1] ?? '');
		// A row may start with the second half of a letter, and Monaco joins it to the blanks before it.
		const isJoined = () => Array.from({ length: view.getLineCount() }, (_, i) => i + 1).some(line => {
			const low = view.getLineMinColumn(line);
			return low > 1 && /^[\p{M}\p{Emoji_Modifier}\u200d]/u.test(view.getLineContent(line).slice(low - 1));
		});
		// Hints that an edit leaves in one place are in the order that they were added here, and not in the one of the text.
		const isMixed = () => {
			const order = view.model.getInjectedTextDecorations().map(x => ids.indexOf(x.id));
			const places = ids.map((id, i) => { const range = model.getDecorationRange(id); return hints[i][1] ? range.getEndPosition() : range.getStartPosition(); });
			return order.some((id, i) => order.slice(0, i).some(other => other > id && hints[id][1] === hints[other][1] && places[id].equals(places[other])));
		};
		const isBroken = () => isJoined() || isMixed() || view.getCursorStates().some(({ viewState: v }) =>
			[v.selectionStart.getStartPosition(), v.selectionStart.getEndPosition(), v.position].some(isInside));
		// Moving by many columns, Monaco counts halves of letters and may go on from the middle of one.
		const isJumpInside = (side, many) => view.getCursorStates().some(({ viewState: { position: p } }) => {
			const jump = (many || Math.round(view.getLineLength(p.lineNumber) / 2)) - 1, content = view.getLineContent(p.lineNumber);
			return jump > 0 && /^[\udc00-\udfff\p{M}\p{Emoji_Modifier}\u200d]/u.test(content.slice(Math.max(0, p.column - 1 + side * jump)));
		});
		// A letter may have several code points, and the center may be between two of them.
		const isCenterInside = () => view.getCursorStates().some(({ viewState: { position: p } }) =>
			/^[\p{M}\p{Emoji_Modifier}\u200d]/u.test(view.getLineContent(p.lineNumber).slice(p.column - 1)));
		for (let turn = 0; turn < 30; turn++) {
			const kept = recorded.steps.length;
			const name = pick(bag);
			let args = {}, step = [name];
			if (name === 'CursorMove') {
				const direction = pick(Object.keys(to)), by = to[direction].length ? pick(to[direction]) : undefined;
				args = { to: direction, by, value: random(3) ? 1 : 1 + random(5), select: random(3) === 0 };
				step.push(direction, by ?? null, args.value, args.select);
			} else if (/^(MoveTo|Line|Word|ColumnSelect$)/.test(name)) {
				args = mouse();
				step.push(...spot(args.position), ...seenSpot(args.viewPosition));
				if (name === 'ColumnSelect') {
					Object.assign(args, { mouseColumn: 1 + random(30), doColumnSelect: random(2) === 1 });
					step.push(args.mouseColumn - 1, args.doColumnSelect);
				}
			} else if (/^(add|type)/.test(name)) {
				step.push(name === 'type' ? pick(['x', ' ', 'é', '\n']) : random(2) === 1);
			}
			// A place between two hints may not be one where the cursor stops, and Monaco moves it again when a command keeps it.
			if (/^(add|delete|type|Cancel|RemoveSecondary)|viewPortIfOutside/.test(step.slice(0, 2).join(' ')) && view.getCursorStates().some(({ viewState: v }) =>
				[v.selectionStart.getStartPosition(), v.selectionStart.getEndPosition(), v.position].some(p => !p.equals(view.normalizePosition(p, 2))))) { ended(step); return; }
			if (name === 'hide') {
				const lines = model.getLineCount();
				const hidden = Array.from({ length: random(3) }, () => { const line = random(lines); return [line, Math.min(1 + random(3), lines - line)]; })
					.sort((a, b) => a[0] - b[0]).filter(([line], i, all) => i === 0 || line > all[i - 1][0] + all[i - 1][1]);
				if (hidden.reduce((sum, x) => sum + x[1], 0) >= lines) { hidden.length = 0; }
				hide(hidden);
				step.push(hidden);
			} else if (name === 'wrap') {
				const other = random(4) ? 6 + random(20) : 0;
				configuration.updateOptions(wrapped(other));
				step.push(other);
			} else if (name === 'scroll') {
				view.viewLayout.setScrollPosition({ scrollTop: 19 * random(view.getLineCount()) }, 1);
			} else if (name === 'addUp' || name === 'addDown') {
				const add = name === 'addUp' ? 'addCursorUp' : 'addCursorDown';
				model.pushStackElement();
				view.setCursorStates('test', 3, CursorMoveCommands[add](view, view.getCursorStates(), step[1]));
			} else if (name === 'type') {
				view.type(step[1], 'keyboard');
			} else if (name === 'deleteLeft' || name === 'deleteRight') {
				editing[name === 'deleteLeft' ? 'DeleteLeft' : 'DeleteRight'].runCoreEditingCommand({ pushUndoStop() { model.pushStackElement(); }, executeCommands(source, commands) { view.executeCommands(commands, source); } }, view, {});
			} else {
				if ((step[1] === 'left' || step[1] === 'right') && isJumpInside(step[1] === 'left' ? -1 : 1, step[2] === 'halfLine' ? 0 : step[3])) { ended(step); return; }
				if (step[1]?.startsWith?.('viewPort')) {
					if (seen()[1] < 0) { ended(step); return; } // Monaco does not know yet what is on the screen.
					recorded.steps.push(['seen', ...seen()]);
				}
				// It fails when it asks for a line that does not exist.
				try { navigation[name].runCoreEditorCommand(view, args); } catch { recorded.steps.length = kept; ended(step); return; }
			}
			if (isBroken() || (step[1] === 'wrappedLineColumnCenter' && isCenterInside())) { recorded.steps.length = kept; ended(step); return; }
			recorded.steps.push(step);
			if (model.getValue() !== now) { now = model.getValue(); recorded.steps.push(['text', now]); }
			// Which lines are hidden after an edit is not the same here: `docs/DIVERGENCES.md`. And Monaco may keep the area
			// of lines that are not hidden any more.
			if (/^(type|delete|wrap)/.test(name) && view.getHiddenAreas().length > 0) {
				const areas = hiddenNow();
				hide(areas);
				recorded.steps.push(['hide', areas]);
			}
			recorded.steps.push(['cursors', cursors()]);
		}
	});
	model.dispose();
	return recorded;
}

const out = fs.openSync(output, 'w');
const [before, after] = [EditorOptions.wordWrapBreakBeforeCharacters, EditorOptions.wordWrapBreakAfterCharacters].map(x => x.defaultValue);
fs.writeSync(out, JSON.stringify({ before, after }) + '\n');
let steps = 0;
const seeds = Array.from({ length: Number(count) }, (_, index) => Number(firstSeed) + index);
if (process.argv[5] === undefined) seeds.push(...RARE);
for (const seed of seeds) {
	const recorded = session(seed);
	steps += recorded.steps.length;
	fs.writeSync(out, JSON.stringify(recorded) + '\n');
}
fs.closeSync(out);
console.log(`${seeds.length} sessions, ${steps} steps, ended early: ${JSON.stringify(broken)}`);
process.exit(0);
