// Writes `parity/recorded/headings.jsonl`: the headings that Monaco finds in texts made by chance.
// Usage: node oracle/headings.mjs VSCODE OUTPUT [TEXTS] [FIRST_SEED]
//
// Each line of the output is one question with its answer. The places are bytes:
//   ["marks" or "regions", text, pattern, comment open, comment close, [[start, end, name, line], ...]]
//       `line` is 1 if a line goes above it
import fs from 'node:fs';
import './page.mjs';
import { monaco, random as seeded } from './lib.mjs';

const [vscode, output, count = '3000', firstSeed = '1'] = process.argv.slice(2);
const { findSectionHeaders } = await monaco(vscode, 'common/services/findSectionHeaders.js');

const random = seeded(Number(firstSeed));
const pick = list => list[random(list.length)];
const many = (most, make) => Array.from({ length: random(most) }, make);

const usual = '\\bMARK:\\s*(?<separator>\\-?)\\s*(?<label>.*)$';
const marks = [usual, usual, usual, 'MARK:\\s*(?<label>.*)$', '\\bMARK:\\s*(?<separator>[- ]*)\\s*(?<label>.*)$',
	'^<!--\\s*MARK:\\s*(?<label>.*)$', '\\bMARK:\\s*(?<separator>-?)\\s*(?<label>.*?)\\s*-->$', '\\bMARK:\\s*(?<label>\\w+ \\w+)',
	'^// =+\\n^// (?<label>[^\\n]+?)\\n^// =+$', '^(?:// )?[-=]+\\n^(?:// )?(?<label>[^\\n]+?)\\n^(?:// )?[-=]+$',
	'MARK:(?<label>.*?)\\n(?<separator>-*)', 'MARK:(?<separator>-)?(?:(?<label>a)|b)?', 'MARK:', '(?<label>MARK).(?<separator>-*)',
	'(?<separator>-+)|MARK:(?<label>.*)$'];
const regions = ['^\\s*//\\s*#?region\\b', '^\\s*<!--\\s*#?region\\b\\s*(?<label>.*?)\\s*-->', '^\\s*<!--\\s*#region\\b.*-->',
	'^\\s*/\\*\\s*#region\\b\\s*(?<label>.*?)\\s*\\*/', '^\\s*#region\\b(?:\\s+(?<label>\\w+))?'];
const comments = [['<!--', '-->'], ['/*', '*/'], ['"""', '"""'], ['(*', '*)'], ['', ''], ['<!--', '']];
const inLines = ['MARK:', 'MARK:', 'MARK: ', 'MARK: - ', 'MARK:-', 'mark:', '<!-- ', ' -->', '-->', '->', '-', ' - ', '--', '/*', '*/', '"""',
	'(*', '*)', '//', '// ', '#region', '#region ', 'region ', ' ', '\t', '\u00A0', '\uFEFF', '\u3000', 'a', 'b', 'One Two', 'ñ', '漢', '😀',
	'// =====', '-----', '=====', '\u2028'];
const wholes = ['// =====', '// Name', '-----', '=====', '// -----', '', 'text', '// MARK: Name', '/* MARK: - Name */', '<!-- #region Name -->',
	'// #region Name', '/* #region - Name - */', '  #region Name', '// #region ---', '// MARK:', 'MARK: <!-- Name -->'];

function text() {
	const lines = many(random(12) === 0 ? 260 : 12, () => random(2) ? pick(wholes) : many(9, () => pick(inLines)).join(''));
	return lines.join('\n').replace(/^\uFEFF+/, ''); // At the start it is no letter of the text.
}

const file = fs.createWriteStream(output);
const total = { marks: 0, regions: 0 };
for (let i = 0; i < Number(count); i++) {
	const value = text(), lines = value.split('\n');
	const model = { getLineCount: () => lines.length, getLineContent: line => lines[line - 1] };
	const starts = [0];
	for (const line of lines) { starts.push(starts.at(-1) + Buffer.byteLength(line) + 1); }
	const byte = (line, column) => starts[line - 1] + Buffer.byteLength(lines[line - 1].slice(0, column - 1));
	const what = random(4) ? 'marks' : 'regions';
	const source = pick(what === 'marks' ? marks : regions);
	const [open, close] = pick(comments);
	const found = findSectionHeaders(model, {
		findRegionSectionHeaders: what === 'regions', findMarkSectionHeaders: what === 'marks', markSectionHeaderRegex: source,
		foldingRules: { markers: { start: new RegExp(source), end: /^$/ } }, blockCommentStartToken: open, blockCommentEndToken: close,
	}).map(({ range, text, hasSeparatorLine }) => [byte(range.startLineNumber, range.startColumn), byte(range.endLineNumber, range.endColumn),
		text, Number(hasSeparatorLine)]);
	total[what] += found.length;
	file.write(JSON.stringify([what, value, source, open, close, found]) + '\n');
}
file.end();
console.log(total);
