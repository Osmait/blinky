// Writes `parity/recorded/places.jsonl`: where Monaco puts the small window that shows an edit out of the screen.
// Usage: node oracle/places.mjs VSCODE OUTPUT [COUNT] [FIRST_SEED]
//
// Each line of the output is one question with its answer, all in pixels but the lines:
//   [[[line, top, height, width], ...], line of the hint, width, width with the bar, width of what it shows, height of it,
//    null or [left, top, width, height, 1 if it goes over the text]]
//   [scrolled, width, start, end, answer of `scrollToReveal`]
//
// The parts are the ones of Monaco. How `_previewEditorLayoutInfo` puts them together is written again here, because it is
// private to a widget.
import fs from 'node:fs';
import './page.mjs';
import { monaco, random as seeded } from './lib.mjs';

const [vscode, output, count = '4000', firstSeed = '1'] = process.argv.slice(2);
const views = 'contrib/inlineCompletions/browser/view/inlineEdits';
const { WidgetPlacementContext } = await monaco(vscode, `${views}/inlineEditsViews/longDistanceHint/longDistnaceWidgetPlacement.js`);
const { scrollToReveal } = await monaco(vscode, `${views}/inlineEditsViews/longDistanceHint/inlineEditsLongDistanceHint.js`);
const { distributeFlexBoxLayout } = await monaco(vscode, `${views}/utils/flexBoxLayout.js`);
const { LineRange } = await monaco(vscode, 'common/core/ranges/lineRange.js');
const { OffsetRange } = await monaco(vscode, 'common/core/ranges/offsetRange.js');
const { Size2D } = await monaco(vscode, 'common/core/2d/size.js');

const random = seeded(Number(firstSeed));
const constants = { previewEditorMargin: 2, widgetPadding: 2, widgetBorder: 1, lowerBarHeight: 20, minWidgetWidth: 250 };

function place(lines, hint, width, widthAll, previewWidth, previewHeight) {
	const groups = [];
	for (const [line, top, height, own] of lines) {
		const group = groups.at(-1);
		if (group && group.next === line && group.bottom === top) {
			group.sizes.push(new Size2D(own, height));
		} else {
			groups.push({ first: line, top, sizes: [new Size2D(own, height)] });
		}
		groups.at(-1).next = line + 1;
		groups.at(-1).bottom = top + height;
	}
	const height = previewHeight + 2;
	const contexts = groups.map(group => new WidgetPlacementContext(
		{ lineRange: LineRange.ofLength(group.first, group.sizes.length), top: group.top, sizes: group.sizes },
		width, line => line === hint ? 40 : 20));
	let found, over = 0;
	for (const context of contexts) {
		found = context.tryFindWidgetOutline(hint, height, width, constants);
		if (found) { break; }
	}
	if (!found) {
		// Out of the lines that it knows, Monaco has no place.
		if (groups.length !== 1 || hint + 2 > groups[0].next) { return undefined; }
		over = 1;
		const most = Math.min(widthAll, 375);
		found = {
			horizontalWidgetRange: OffsetRange.ofStartAndLength(width - most, most),
			verticalWidgetRange: contexts[0].getWidgetVerticalOutline(hint + 2, height, constants).delta(10),
		};
	}
	const most = Math.min(over ? 375 : 425, Math.max(previewWidth + 4, 250));
	const share = distributeFlexBoxLayout(found.horizontalWidgetRange.length, {
		spaceBefore: { min: 0, max: 10, priority: 1 },
		content: { min: 50, rules: [{ max: 150, priority: 2 }, { max: most, priority: 1 }] },
		spaceAfter: { min: 10 },
	});
	if (!share) { return null; }
	const before = Math.floor(share.spaceBefore);
	// What is out of the text at its left or at its top cannot be said in C.
	return [Math.max(0, found.horizontalWidgetRange.start) + before, Math.max(0, found.verticalWidgetRange.start),
		Math.round(share.spaceBefore + share.content) - before, found.verticalWidgetRange.length, over];
}

const file = fs.createWriteStream(output);
let over = 0, none = 0;
for (let i = 0; i < Number(count); i++) {
	const first = random(3) ? random(100) : 0, long = 1 + random(11);
	const width = random(20) ? 260 + random(900) : random(260), high = 14 + random(20);
	let top = first * high, line = first;
	const lines = [];
	for (let at = 0; at < long; at++) {
		const height = random(8) ? high : high * (1 + random(4));
		lines.push([line, top, height, random(3) ? random(width + 40) : random(80)]);
		top += height + (random(20) ? 0 : 30); // A zone.
		line += random(20) ? 1 : 2 + random(30); // A fold.
	}
	const hint = lines[random(long)][0];
	const question = [lines, hint, width, width + random(2) * 14, random(500), high * (1 + random(3))];
	const answer = place(...question);
	if (answer === undefined) { continue; }
	over += answer?.[4] ?? 0;
	none += answer ? 0 : 1;
	file.write(JSON.stringify([...question, answer]) + '\n');
}
for (let i = 0; i < Number(count) / 4; i++) {
	const scrolled = random(200), width = random(100), start = random(300), end = start + random(150);
	file.write(JSON.stringify([scrolled, width, start, end, scrollToReveal(scrolled, width, new OffsetRange(start, end)).newScrollPosition]) + '\n');
}
file.end();
console.log({ over, none });
