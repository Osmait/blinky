// Writes `parity/recorded/globs.jsonl`: which paths are what a pattern says, for the ones of the tests of Monaco and for
// others made by chance.
// Usage: node oracle/globs.mjs VSCODE OUTPUT [PATTERNS] [FIRST_SEED]
//
// Each line of the output is a pattern with its paths: [pattern, [path, ...], "0110..."], with a `1` for each one that is.
import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';
import { random as seeded } from './lib.mjs';

const [vscode, output, count = '3000', firstSeed = '1'] = process.argv.slice(2);
const glob = await import(pathToFileURL(path.resolve(vscode, 'out/vs/base/common/glob.js')));
const random = seeded(Number(firstSeed));
const pick = list => list[random(list.length)];
const many = (most, make) => Array.from({ length: random(most) }, make);

const lines = [];
const total = [0, 0];
function add(pattern, paths) {
	const answer = paths.map(one => glob.match(pattern, one) ? 1 : 0);
	for (const one of answer) { total[one]++; }
	lines.push(JSON.stringify([pattern, paths, answer.join('')]));
}

// The calls of the tests of Monaco, each one with the last `p` before it.
const tests = fs.readFileSync(path.join(vscode, 'src/vs/base/test/common/glob.test.ts'), 'utf8');
const asked = new Map();
let last;
for (const [, value, pattern, one, rest] of tests.matchAll(/\bp = '((?:[^'\\]|\\.)*)';|assert(?:No)?GlobMatch\((p|'(?:[^'\\]|\\.)*'), '((?:[^'\\]|\\.)*)'(, true)?/g)) {
	if (value !== undefined) { last = value; continue; }
	const name = pattern === 'p' ? last : pattern.slice(1, -1);
	if (name === undefined || rest || /\\/.test(name + one)) { continue; }
	asked.set(name, [...asked.get(name) ?? [], one]);
}
for (const [pattern, paths] of asked) { add(pattern, paths); }
const known = lines.length;

const names = ['a', 'b', 'ab', 'a.js', 'b.ts', '.a', 'ñ', 'a-b', 'src', ''];
const parts = ['*', '*', '?', '**', 'a', 'b', '.', '.js', 'ab', '[ab]', '[!a]', '[^a.]', '[a-c]', '[b-]', '[]a]', '-', 'ñ', '[à-ü]', '***'];
const sequence = (most, choices) => many(most, () => random(3) === 0 ? '**' : many(4, () =>
	choices && random(4) === 0 ? `{${Array.from({ length: 1 + random(3) }, () => sequence(3, false)).join(',')}}` : pick(parts)).join('')).join('/');
for (let i = 0; i < Number(count); i++) {
	const pattern = (random(8) === 0 ? '/' : '') + sequence(5, true) + (random(10) === 0 ? '/' : '');
	const paths = Array.from({ length: 12 }, () => (random(4) === 0 ? '/' : '') + many(5, () => pick(names)).join('/'));
	add(pattern, [...new Set(paths)]);
}
fs.writeFileSync(output, lines.join('\n') + '\n');
console.log(`${known} patterns of the tests and ${lines.length - known} by chance: ${total[1]} paths are, and ${total[0]} are not`);
