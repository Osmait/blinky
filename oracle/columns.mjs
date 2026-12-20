// Writes `parity/recorded/columns.jsonl`: the visible columns that Monaco gives, for the lines of its own tests and for
// lines made by chance with tabs, wide letters, emoji and accents.
//
// Usage: node oracle/columns.mjs VSCODE OUTPUT [LINES] [SEED]
//
// Each line of the output is one text with a size of tab: `visible` has the visible column of each place between two
// graphemes, and `found` the place that Monaco finds for each visible column, from 0 to a few past the end. Places are
// bytes of UTF-8 from the start of the line.
import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';
import { monaco, random } from './lib.mjs';

const [vscode, output, count = '300', seed = '1'] = process.argv.slice(2);
const { CursorColumns } = await monaco(vscode, 'common/core/cursorColumns.js');
const { GraphemeIterator } = await import(pathToFileURL(path.resolve(vscode, 'out/vs/base/common/strings.js')).href);

const tested = ['\t\tvar x = 3;', '\t \tvar x = 3;', '\t  \tx\t', 'baz', '📚az', '    spaces', '\ttab', '𐌀𐌁𐌂𐌃𐌄𐌅𐌆', '🎈🎈🎈🎈', '何何何何'];
const pieces = ['a', 'b', ' ', '\t', '何', 'ｗ', '🎈', '👩‍👩‍👧', 'e\u0301', '\u0301', '🇦🇷', '𐌀', 'ñ', '\u200b', '한', '⌚'];
const next = random(Number(seed));
const made = Array.from({ length: Number(count) }, () => {
	let line = '';
	for (let size = next(14); size > 0; size--) {
		const piece = pieces[next(pieces.length)];
		// Two flags in a row are one grapheme for Monaco, and two here: docs/DIVERGENCES.md.
		if (!(piece === '🇦🇷' && line.endsWith('🇦🇷'))) { line += piece; }
	}
	return line;
});

const bytes = (text, units) => Buffer.byteLength(text.slice(0, units));
const out = [];
for (const [index, text] of [...tested, ...made].entries()) {
	const tab = index < tested.length ? 4 : 1 + next(8);
	const places = [0];
	const iterator = new GraphemeIterator(text);
	while (!iterator.eol()) { iterator.nextGraphemeLength(); places.push(iterator.offset); }
	const visible = places.map(units => [bytes(text, units), CursorColumns.visibleColumnFromColumn(text, units + 1, tab)]);
	const last = visible[visible.length - 1][1];
	const found = [];
	for (let column = 0; column <= last + 3; column++) {
		found.push(bytes(text, CursorColumns.columnFromVisibleColumn(text, column, tab) - 1));
	}
	out.push({ text, tab, visible, found });
}
fs.writeFileSync(output, out.map(x => JSON.stringify(x)).join('\n') + '\n');
console.log(`${out.length} lines`);
