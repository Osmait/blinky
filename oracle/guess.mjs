// Writes `parity/recorded/guess.jsonl`: the indentation that Monaco guesses for the texts of its own tests, and for
// texts made by chance.
//
// Usage: node oracle/guess.mjs VSCODE OUTPUT [TEXTS] [SEED]
//
// Each line of the output is one text, with the usual size of tab and whether spaces are usual, and then the guess: the
// size of tab and whether to insert spaces.
import fs from 'node:fs';
import { registerHooks } from 'node:module';
import { monaco, random } from './lib.mjs';

const [vscode, output, count = '2000', seed = '1'] = process.argv.slice(2);
const out = new Map();
globalThis.guessed = (source, tab, spaces, guess) => {
	const text = Array.from({ length: source.getLineCount() }, (_, line) => source.getLineContent(line + 1)).join('\n');
	const line = JSON.stringify({ text, usual: [tab, spaces ? 1 : 0], guess: [guess.tabSize, guess.insertSpaces ? 1 : 0] });
	out.set(line, true);
};
registerHooks({
	load(url, context, next) {
		const loaded = next(url, context);
		if (!url.endsWith('/common/model/indentationGuesser.js')) { return loaded; }
		const changed = String(loaded.source).replace('function guessIndentation(', `function guessIndentation(source, tab, spaces) {
	const guess = guessOf(source, tab, spaces);
	globalThis.guessed(source, tab, spaces, guess);
	return guess;
}
function guessOf(`);
		return { ...loaded, source: changed };
	},
});
globalThis.suite = (name, body) => body();
globalThis.setup = globalThis.teardown = globalThis.suiteSetup = globalThis.suiteTeardown = () => { };
globalThis.test = (name, body) => { if (/indentation/i.test(name)) { body(); } };
globalThis.test.skip = globalThis.suite.skip = () => { };
await monaco(vscode, 'test/common/model/textModel.test.js');
const tested = out.size;

const { guessIndentation } = await monaco(vscode, 'common/model/indentationGuesser.js');
const next = random(Number(seed));
const pick = list => list[next(list.length)];
const words = ['x', 'a = 1,', 'b = 2;', '- item', '{', '}', 'ñ', '🎈 a,', '何 b', ',', 'a  b,', ' ', ''];
for (let index = 0; index < Number(count); index++) {
	// Each text has a unit of its own, and some lines that do not follow it.
	const unit = pick(['\t', '  ', '    ', '   ', '      ', '        ', '     ', '       ', ' ', '\t  ', '         ']);
	const lines = [];
	let depth = 0;
	for (let size = 1 + next(14); size > 0; size--) {
		depth = Math.max(0, Math.min(5, depth + next(3) - 1));
		const odd = next(5) === 0 ? pick([' ', '\t', '  ', '    ', '      ', ' \t']) : '';
		lines.push(unit.repeat(depth) + odd + pick(words) + (next(6) === 0 ? pick([',', ' ', ' ,']) : ''));
	}
	const source = { getLineCount: () => lines.length, getLineContent: line => lines[line - 1], getLineLength: line => lines[line - 1].length };
	guessIndentation(source, 1 + next(9), next(2) === 0);
}
fs.writeFileSync(output, [...out.keys()].join('\n') + '\n');
console.log(`${tested} texts of the tests, ${out.size - tested} by chance`);
