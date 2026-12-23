// Writes `parity/recorded/letters.jsonl`: what `stringDiff` of Monaco says of texts made by chance.
// Usage: node oracle/letters.mjs VSCODE OUTPUT [PAIRS] [FIRST_SEED]
//
// Each line of the output is one question with its answer. The places are code points:
//   [before, after, 1 if it is pretty, [[start before, count before, start after, count after], ...]]
import fs from 'node:fs';
import { monaco, random as seeded } from './lib.mjs';

const [vscode, output, count = '3000', firstSeed = '1'] = process.argv.slice(2);
const { stringDiff } = await monaco(vscode, '../base/common/diff/diff.js');

const random = seeded(Number(firstSeed));
const pick = list => list[random(list.length)];
const alphabets = ['ab', 'abc', 'ab \n', 'abcdefgh', 'aé漢😀', '😀😃a', '(){};,. \n\tif', '0123456789abcdefghijklmnopqrstuvwxyz'].map(text => [...text]);
const make = (letters, most) => Array.from({ length: random(most + 1) }, () => pick(letters));

// The same text with some places changed, as a formatter leaves it.
function changed(letters, text) {
	const after = [...text];
	for (let left = 1 + random(6); left > 0; left--) {
		const at = random(after.length + 1);
		after.splice(at, random(4), ...make(letters, 3));
	}
	return after;
}

// From units of UTF-16 to code points.
const points = (text, start, length) => [[...text.slice(0, start)].length, [...text.slice(start, start + length)].length];

const file = fs.createWriteStream(output);
let total = 0;
for (let i = 0; i < Number(count); i++) {
	const letters = pick(alphabets);
	// A few are so different that Monaco has no memory for all its steps.
	const isLong = i % 1000 === 999;
	const most = isLong ? 0 : pick([4, 12, 40, 120, 400]);
	const before = isLong ? Array.from({ length: 2600 }, () => pick(alphabets[7])) : make(letters, most);
	const after = isLong ? Array.from({ length: 2600 }, () => pick(alphabets[7])) : random(3) ? changed(letters, before) : make(letters, most);
	const [a, b] = [before.join(''), after.join('')];
	const pretty = random(2);
	const changes = stringDiff(a, b, pretty === 1).map(change => [
		...points(a, change.originalStart, change.originalLength), ...points(b, change.modifiedStart, change.modifiedLength)]);
	total += changes.length;
	file.write(JSON.stringify([a, b, pretty, changes]) + '\n');
}
file.end();
console.log({ total });
