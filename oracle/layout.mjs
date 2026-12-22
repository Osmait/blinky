// Writes `parity/recorded/layout.jsonl`: how high the lines and the zones of Monaco are, and what is at each height.
//
// Usage: node oracle/layout.mjs VSCODE OUTPUT
//
// Each line of the output is one text, with lines that do not wrap. `zones` has the line that each one goes after, its
// ordinal and its height, in the order that they are added. Then the ones in `changed` get another height, and the ones
// in `removed` go away. `tall` has ranges of lines and how high they are, in eighths of `row`. The rest is what Monaco
// answers: the height of everything, the top and the height of each line, the top of each zone that is left, and for
// some heights the line at or after them, and the zone that is there or -1.
import fs from 'node:fs';
import { monaco } from './lib.mjs';

const [vscode, output] = process.argv.slice(2);
const { LinesLayout } = await monaco(vscode, 'common/viewLayout/linesLayout.js');
const { CustomLineHeightData } = await monaco(vscode, 'common/viewLayout/lineHeights.js');

let state = 1;
const random = limit => {
	state = (Math.imul(state, 1103515245) + 12345) >>> 0;
	return (state >>> 8) % limit;
};

const out = [];
for (let turn = 0; turn < 400; turn++) {
	const lines = 1 + random(12), row = 10 + random(12);
	const zones = Array.from({ length: random(9) }, () => [random(lines + 1), random(3) - 1, random(4) ? random(40) : 0]);
	const tall = Array.from({ length: random(5) }, () => {
		const from = 1 + random(lines);
		return [from, from + random(lines - from + 1), 1 + random(30)];
	});
	const changed = zones.map((_, i) => [i, random(40)]).filter(() => random(4) === 0);
	const removed = zones.map((_, i) => i).filter(() => random(5) === 0);

	const layout = new LinesLayout(lines, row, 0, 0,
		tall.map(([from, to, eighths], i) => new CustomLineHeightData(`${i}`, from, to, eighths / 8 * row)));
	const ids = [];
	layout.changeWhitespace(accessor => {
		for (const [after, ordinal, height] of zones) { ids.push(accessor.insertWhitespace(after, ordinal, height, 0)); }
	});
	for (const [i, height] of changed) {
		layout.changeWhitespace(accessor => accessor.changeOneWhitespace(ids[i], zones[i][0], height));
	}
	for (const i of removed) { layout.changeWhitespace(accessor => accessor.removeWhitespace(ids[i])); }

	const numbers = Array.from({ length: lines }, (_, i) => i + 1);
	const total = layout.getLinesTotalHeight();
	const tops = zones.map(() => null);
	layout.getWhitespaces().forEach((zone, i) => { tops[ids.indexOf(zone.id)] = layout.getVerticalOffsetForWhitespaceIndex(i); });
	const at = [];
	for (let height = 0; height < total + 3; height += 1 + random(7)) {
		const zone = layout.getWhitespaceAtVerticalOffset(height);
		at.push([height, layout.getLineNumberAtOrAfterVerticalOffset(height), zone ? ids.indexOf(zone.id) : -1]);
	}
	out.push({
		lines, row, zones, changed, removed, tall, total,
		line_tops: numbers.map(x => layout.getVerticalOffsetForLineNumber(x)),
		line_heights: numbers.map(x => layout.getLineHeightForLineNumber(x)),
		zone_tops: tops, at,
	});
}
fs.writeFileSync(output, out.map(x => JSON.stringify(x)).join('\n') + '\n');
console.log(`${out.length} texts, ${out.reduce((sum, x) => sum + x.at.length, 0)} heights`);
