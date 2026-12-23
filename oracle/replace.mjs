// Writes `parity/recorded/replace.jsonl`: what Monaco writes in the place of a match, with replacements made by chance.
//
// Usage: node oracle/replace.mjs VSCODE OUTPUT [RECORDS [SEED]]
//
// Each line of the output has what somebody wrote (`source`), whether it is for a regular expression (`regex`), whether it
// keeps the case (`keep`), the `groups` of the match, each one a text or null, and the `text` that takes its place.
import fs from 'node:fs';
import { monaco, random } from './lib.mjs';

const [vscode, output, records = '1000', seed = '1'] = process.argv.slice(2);
const { parseReplaceString, ReplacePattern } = await monaco(vscode, 'contrib/find/browser/replacePattern.js');

const number = random(Number(seed));
const pick = list => list[number(list.length)];
const many = (count, make) => Array.from({ length: number(count + 1) }, make).join('');

// Some change of size with their case, or have none, or are two units of UTF-16.
const letters = ['a', 'b', 'C', 'D', 'e', 'Z', '1', ' ', 'ñ', 'Ñ', 'ß', 'Σ', 'σ', 'ς', 'İ', 'ı', 'ŉ', 'ǅ', '你', '😀', '𐐨', '𐐀', '\n'];
const words = ['foo', 'Foo', 'FOO', 'bar', 'newBar', 'x', 'ΟΔΟΣ', '1'];
const separators = ['-', '-', '_', '_', ''];
const special = ['$0', '$1', '$2', '$3', '$10', '$11', '$12', '$99', '$00', '$01', '$&', '$$', '$', '\\', '\\\\', '\\n', '\\t', '\\u', '\\U', '\\l', '\\L',
	'\\u', '\\U', '\\l', '\\L', '\\x', '\\0', '\\$', '$x', '$`', '$ñ', '\\😀', '0', '5'];
const word = () => number(3) === 0 ? many(4, () => pick(letters)) : pick(words);
const parts = () => many(4, () => word() + pick(separators));

const lines = [];
while (lines.length < Number(records)) {
	const regex = number(4) !== 0;
	const keep = number(2) === 0;
	const source = number(3) === 0 ? parts() : many(7, () => number(3) === 0 ? word() : pick(special));
	const groups = [parts(), ...Array.from({ length: number(13) }, () => number(5) === 0 ? undefined : many(3, word))];
	const pattern = regex ? parseReplaceString(source) : ReplacePattern.fromStaticValue(source);
	const text = pattern.buildReplaceString(groups, keep);
	// A letter cut in two has no UTF-8.
	if (!text.isWellFormed() || !source.isWellFormed()) { continue; }
	lines.push(JSON.stringify({ source, regex, keep, groups: groups.map(group => group ?? null), text }));
}
fs.writeFileSync(output, lines.join('\n') + '\n');
console.log(`${lines.length} replacements`);
