// Writes `parity/recorded/scroll.jsonl`: which lines are on the screen of Monaco after each thing that moves it.
//
// Usage: node oracle/scroll.mjs VSCODE OUTPUT
//
// Each line of the output is one view of lines that do not wrap. `options` has the width and height of the screen, the
// space above and below, the size of both bars, the space after the widest line, the lines around a cursor, and whether
// those are always there, whether it goes past the end, and whether lines are cut at its width. Each step has what
// is done and then what Monaco answers: the top, the left, the height and width of everything, the first and last line,
// the ones that are whole, and the one in the middle. The code that reveals a range is in a part that paints, so here
// it runs with a page that is not there.
import fs from 'node:fs';
import { registerHooks } from 'node:module';
import { monaco, random as seeded } from './lib.mjs';

registerHooks({
	load(url, context, next) {
		return url.endsWith('.css') ? { format: 'module', source: '', shortCircuit: true } : next(url, context);
	},
});
// Calling it, making one and reading from it give another one.
const page = new Proxy(function () { }, {
	get: (_, key) => key === Symbol.toPrimitive ? () => '' : key === Symbol.iterator ? undefined : page,
	apply: () => page, construct: () => page, has: () => true, set: () => true,
});
globalThis.window = new Proxy(globalThis, { get: (target, key) => key in target ? target[key] : page });
for (const name of ['document', 'matchMedia', 'location', 'HTMLElement', 'Element', 'Node', 'MutationObserver',
	'ResizeObserver', 'requestAnimationFrame', 'getComputedStyle', 'UIEvent', 'MouseEvent', 'KeyboardEvent',
	'DocumentFragment', 'customElements']) {
	if (!(name in globalThis)) { globalThis[name] = page; }
}

const [vscode, output] = process.argv.slice(2);
const { ViewLayout } = await monaco(vscode, 'common/viewLayout/viewLayout.js');
const { ViewLines } = await monaco(vscode, 'browser/viewParts/viewLines/viewLines.js');
const { EditorOption } = await monaco(vscode, 'common/config/editorOptions.js');
const { VerticalRevealType } = await monaco(vscode, 'common/viewEvents.js');
const { Range } = await monaco(vscode, 'common/core/range.js');
const { Selection } = await monaco(vscode, 'common/core/selection.js');

const KINDS = ['Simple', 'Center', 'CenterIfOutsideViewport', 'Top', 'Bottom', 'NearTop', 'NearTopIfOutsideViewport'];
const IMMEDIATE = 1;

function configuration(row, options) {
	const [width, height, top, bottom, barWidth, barHeight, right, , , past, cut] = options;
	const values = {
		[EditorOption.layoutInfo]: { contentWidth: width, height, verticalScrollbarWidth: barWidth },
		[EditorOption.padding]: { top, bottom },
		[EditorOption.lineHeight]: row,
		[EditorOption.smoothScrolling]: false,
		[EditorOption.scrollBeyondLastLine]: past === 1,
		[EditorOption.scrollbar]: { horizontal: 1, horizontalScrollbarSize: barHeight, ignoreHorizontalScrollbarInContentHeight: false },
		[EditorOption.wrappingInfo]: { isViewportWrapping: cut === 1 },
		[EditorOption.fontInfo]: { typicalHalfwidthCharacterWidth: 1 },
		[EditorOption.scrollBeyondLastColumn]: right,
		[EditorOption.minimap]: { enabled: false },
	};
	return { options: { get: id => { if (!(id in values)) { throw new Error(`option ${id}`); } return values[id]; } } };
}

const out = [];
let mistakes = 0;
const random = seeded(7);
for (let turn = 0; turn < 300; turn++) {
	const lines = 1 + random(random(3) ? 60 : 8), row = 10 + random(12);
	const options = [50 + random(200), random(8) ? 20 + random(300) : random(12), random(3) ? 0 : random(30), random(3) ? 0 : random(30),
		random(2) * 14, random(2) * 10, random(20), random(3) ? random(4) : random(20), random(2), random(2), random(2)];
	const zones = Array.from({ length: random(6) }, () => [random(lines + 1), random(80), random(3) ? 0 : random(600)]);
	const current = configuration(row, options);
	const layout = new ViewLayout(current, lines, [], () => ({ dispose() { } }));
	layout.changeWhitespace(accessor => {
		for (const [after, height, width] of zones) { accessor.insertWhitespace(after, 0, height, width); }
	});
	layout.setMaxLineWidth(0);
	const view = Object.assign(Object.create(ViewLines.prototype), {
		_context: { viewLayout: layout, configuration: current }, _lineHeight: row,
		_cursorSurroundingLines: options[7], _cursorSurroundingLinesStyle: options[8] ? 'all' : 'default',
		_stickyScrollEnabled: false, _maxNumberStickyLines: 0,
	});
	let widest = 0;
	const steps = [];
	for (let step = 0; step < 24; step++) {
		const does = random(8);
		let said;
		if (does === 0) {
			said = ['top', random(4) ? random(layout.getScrollHeight() + 50) : random(3) ? 0 : 1000000];
			layout.setScrollPosition({ scrollTop: said[1] }, IMMEDIATE);
		} else if (does === 1) {
			said = ['left', random(700)];
			layout.setScrollPosition({ scrollLeft: said[1] }, IMMEDIATE);
		} else if (does === 2) {
			widest = random(600);
			said = ['widest', widest];
			layout.setMaxLineWidth(widest);
		} else if (does === 3) {
			const start = random(500), end = start + random(random(4) ? 20 : 300);
			said = ['columns', start, end, random(30), random(2), random(2)];
			view._revealHorizontalRightPadding = said[3];
			const request = said[4]
				? { type: 'selections', selections: [new Selection(1, 1, 1, 1)], minimalReveal: said[5] === 1 }
				: { type: 'range', lineNumber: 1, startColumn: 1, endColumn: 1, minimalReveal: said[5] === 1 };
			const found = view._computeScrollLeftToRevealCore(request, () => ({ startX: start, endX: end }), () => false);
			if (found) {
				widest = Math.max(widest, found.maxHorizontalOffset);
				layout.setMaxLineWidth(widest);
				layout.setScrollPosition({ scrollLeft: found.scrollLeft }, IMMEDIATE);
			}
		} else {
			const first = 1 + random(lines), last = random(3) ? first : first + random(Math.min(12, lines - first + 1));
			const kind = random(KINDS.length);
			said = ['rows', first, last, kind, random(2), random(4) ? 0 : 1, random(4) ? 0 : 1];
			const [, , , , cursors, minimal, mouse] = said;
			const answer = down => {
				const { top, left, width, height } = layout.getFutureViewport();
				const lower = { getVerticalOffsetForLineNumber: line => layout.getVerticalOffsetForLineNumber(line) + down };
				const own = Object.assign(Object.create(view), { _context: { viewLayout: lower, configuration: current } });
				return own._computeScrollTopToRevealRange({ top: top + down, left, width, height }, mouse ? 'mouse' : 'keyboard', minimal === 1,
					cursors ? null : new Range(first, 1, last, 1), cursors ? [new Selection(first, 1, first, 1), new Selection(last, 1, last, 1)] : null,
					VerticalRevealType[KINDS[kind]]);
			};
			const top = answer(0);
			// It uses -1 to say that nothing moves. When it is also the height that it wants, it does not move by mistake, and
			// that step is left out. With everything lower, only the first one is still -1.
			if (top === -1 && answer(5000) !== -1) { mistakes++; continue; }
			if (top !== -1) { layout.setScrollPosition({ scrollTop: top }, IMMEDIATE); }
		}
		const seen = layout.getLinesViewportData();
		steps.push([said, [layout.getCurrentScrollTop(), layout.getCurrentScrollLeft(), layout.getScrollHeight(), layout.getScrollWidth(),
			seen.startLineNumber, seen.endLineNumber, seen.completelyVisibleStartLineNumber, seen.completelyVisibleEndLineNumber,
			seen.centeredLineNumber]]);
	}
	out.push({ lines, row, options, zones, steps });
}
fs.writeFileSync(output, out.map(x => JSON.stringify(x)).join('\n') + '\n');
console.log(`${out.length} views, ${mistakes} steps left out`);
