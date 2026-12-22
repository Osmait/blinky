// Writes `parity/recorded/marks.jsonl`: where the decorations of Monaco go with an edit, for every one in a text of four
// letters with each edit that it can have, which covers the table of its tests.
//
// Usage: node oracle/marks.mjs VSCODE OUTPUT
//
// Each line of the output is one edit: what it replaces, how many letters it writes, and whether it moves the markers.
// `after` has where every decoration ends: by its start, its end, how it sticks (0 always grows, 1 never, 2 only before,
// 3 only after), and whether it collapses.
import fs from 'node:fs';
import { monaco } from './lib.mjs';

const [vscode, output] = process.argv.slice(2);
const { IntervalNode, nodeAcceptEdit, setNodeStickiness } = await monaco(vscode, 'common/model/intervalTree.js');
const LETTERS = 4;
const ranges = [];
for (let start = 0; start <= LETTERS; start++) { for (let end = start; end <= LETTERS; end++) { ranges.push([start, end]); } }

const out = [];
for (const [start, end] of ranges) {
	for (const letters of [0, 1, 2, 3, 6]) {
		for (const moves of [false, true]) {
			const after = [];
			for (const [from, to] of ranges) {
				for (let stickiness = 0; stickiness < 4; stickiness++) {
					for (const collapses of [false, true]) {
						const node = new IntervalNode('', from, to);
						node.setOptions({ stickiness, collapseOnReplaceEdit: collapses, glyphMarginClassName: null, affectsFont: false, className: null });
						setNodeStickiness(node, stickiness);
						nodeAcceptEdit(node, start, end, letters, moves);
						after.push([node.start, node.end]);
					}
				}
			}
			out.push({ start, end, letters, moves, after });
		}
	}
}
fs.writeFileSync(output, out.map(x => JSON.stringify(x)).join('\n') + '\n');
console.log(`${out.length} edits of ${out[0].after.length} decorations`);
