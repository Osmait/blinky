// Writes `parity/recorded/written.jsonl`: the links, the colours and the letters that look like others that Monaco finds in
// texts made by chance, and how it writes a colour. Usage: node oracle/written.mjs VSCODE OUTPUT [TEXTS] [FIRST_SEED]
//
// Each line of the output is one question with its answer. The places are bytes:
//   ["links", text, [[start, end], ...]]
//   ["tints", text, [[start, end, red, green, blue, alpha], ...]]   the alpha in thousandths
//   ["looks", text, [foreign, invisible, ambiguous], [language, ...], [allowed, ...], [[start, end, kind, like], ...]]
//       `kind` is 1 for a foreign letter, 2 for one that is not seen, and 3 for one that looks like `like`
//   ["write", red, green, blue, alpha, rgb, hsl, hex]
import fs from 'node:fs';
import path from 'node:path';
import './page.mjs';
import { monaco, random as seeded } from './lib.mjs';

const [vscode, output, count = '1500', firstSeed = '1'] = process.argv.slice(2);
const { computeLinks } = await monaco(vscode, 'common/languages/linkComputer.js');
const { computeDefaultDocumentColors } = await monaco(vscode, 'common/languages/defaultDocumentColorsComputer.js');
const { UnicodeTextModelHighlighter } = await monaco(vscode, 'common/services/unicodeTextModelHighlighter.js');
const { Color, RGBA } = await import(path.resolve(vscode, 'out/vs/base/common/color.js'));

// Each line by itself, as the copy of a text that the worker of Monaco has.
class Text {
	constructor(value) {
		this.value = value;
		this.lines = value.split('\n');
		this.starts = [];
		let start = 0;
		for (const line of this.lines) { this.starts.push(start); start += line.length + 1; }
	}
	getValue() { return this.value; }
	getLineCount() { return this.lines.length; }
	getLineContent(line) { return this.lines[line - 1]; }
	positionAt(offset) {
		let line = this.starts.length;
		while (this.starts[line - 1] > offset) { line--; }
		return { lineNumber: line, column: offset - this.starts[line - 1] + 1 };
	}
	findMatches(pattern) {
		return this.lines.flatMap((line, i) => [...line.matchAll(pattern)].map(match => {
			match.index += this.starts[i];
			return match;
		}));
	}
	bytes({ startLineNumber, startColumn, endLineNumber, endColumn }) {
		const byte = (line, column) => Buffer.byteLength(this.value.slice(0, this.starts[line - 1] + column - 1));
		return [byte(startLineNumber, startColumn), byte(endLineNumber, endColumn)];
	}
}

const heads = ['http://', 'https://', 'file://', 'HTTP://'];
const inLinks = [...heads, 'h', 'ht', 'f', 'fi', 'http:/', 'a', 'b.c', '.', ',', ':', ';', '(', ')', '[', ']', '{', '}',
	'\'', '"', '`', '*', ' ', ' ', '\t', '|', '<', '>', '\n', '\n', '。', '（', '」', '’', '“', 'ñ', '漢', '😀', '…', '～'];
const names = ['rgb', 'rgba', 'hsl', 'hsla', 'rgb', 'RGB', 'argb', '_hsl', 'ñrgb', '-hsla'];
const numbers = ['0', '7', '00', '25', '99', '100', '253', '255', '256', '359', '360', '361', '1000', '253.5', '360.5', '7.'];
const parts = ['0%', '7%', '05%', '50%', '99.95%', '100%', '100.0%', '100.5%', '100.%', '47.10%', '33.', '83.6%', '101%', '12.345%'];
const alphas = ['0', '1', '0.5', '.5', '0.', '1.', '1.0', '1.5', '0.125', '0.9995', '.0004', '2', '50%', '0.33333333333333333'];
const between = [', ', ',', ' ', '  ', ' , ', ' / ', '/', ',,', '\t', '\u00A0', '\u2003', '\n', ''];
const after = ['', '', '\n', ' ', ';', ')', ',', '\'', '"', '-', 'x', '.', '\u3000', 'é'];

const random = seeded(Number(firstSeed));
const pick = list => list[random(list.length)];
const linkText = () => Array.from({ length: random(40) }, () => random(4) === 0 ? pick(heads) : pick(inLinks)).join('');

function tint() {
	if (random(3) === 0) {
		const digits = Array.from({ length: random(4) === 0 ? random(11) : pick([3, 4, 6, 8]) }, () => pick([...'0123456789abcdefABCDEF']));
		return '#' + digits.join('') + (random(12) === 0 ? 'g' : '');
	}
	const name = pick(names), isHsl = /hsl/i.test(name);
	const usual = random(3) > 0, separator = pick([', ', ' ', ',']);
	const join = () => usual ? separator : pick(between);
	const color = () => usual ? String(random(256)) : pick(numbers);
	const part = () => usual ? `${random(1001) / 10}%` : pick(parts);
	let text = `${name}(${random(5) === 0 ? pick([' ', '\t', '\u00A0']) : ''}`;
	text += isHsl ? (usual ? random(361) : pick(numbers)) + join() + part() + join() + part() : color() + join() + color() + join() + color();
	if (/a$/.test(name) !== (random(12) === 0)) { text += (usual ? pick([', ', ' / ', ' ']) : pick(between)) + pick(alphas); }
	return text + (random(20) === 0 ? '' : pick([')', ')', ')', ' )']));
}

const tintText = () => Array.from({ length: random(12) }, () => pick(['', ' ', '\'', '"', '\n', 'x', ': ', '(']) + tint() + pick(after)).join('');

const lookLetters = ['a', 'b', 'x1', '5', '.', '.5', '1.5', '-', '_', ' ', ' ', '\t', '\n', '(', 'а', 'е', 'р', 'ж', 'я', 'ο', 'λ', '漢',
	'字', 'ノ', '，', '！', '（', '\u00A0', '\u200B', '\u200D', '\u2003', '\u3000', '\uFEFF', '\u000B', '\u007F', '\u0001', 'é', 'å', '´', '’',
	'×', '–', '𝐀', '𝑈', '😀', '\u{E0101}', '\uFE0F', '°'];
const lookLanguages = ['es', 'ru', 'ja', 'pt-BR', 'zh-hans', 'tr', 'xx'];
function looks() {
	const text = new Text(Array.from({ length: random(50) }, () => pick(lookLetters)).join('')
		.replace(/^\uFEFF+/, '')); // At the start it is no letter of the text.
	const has = [random(6) === 0, random(4) > 0, random(4) > 0];
	const allowedLocales = lookLanguages.filter(() => random(5) === 0);
	const allowedCodePoints = lookLetters.filter(letter => [...letter].length === 1 && random(20) === 0)
		.map(letter => letter.codePointAt(0)).sort((a, b) => a - b);
	const options = { nonBasicASCII: has[0], invisibleCharacters: has[1], ambiguousCharacters: has[2], includeComments: true,
		includeStrings: true, allowedCodePoints, allowedLocales };
	// Without any of them there is nothing to ask for, and Monaco makes a pattern that is not valid.
	if (!has.includes(true)) { return; }
	const { ranges } = UnicodeTextModelHighlighter.computeUnicodeHighlights(text, options);
	const found = ranges.map(range => {
		const letter = String.fromCodePoint(text.getLineContent(range.startLineNumber).codePointAt(range.startColumn - 1));
		const reason = UnicodeTextModelHighlighter.computeUnicodeHighlightReason(letter, options);
		return [...text.bytes(range), [3, 2, 1][reason.kind], reason.confusableWith?.codePointAt(0) ?? 0];
	});
	total.looks += found.length;
	write(['looks', text.value, has.map(Number), allowedLocales, allowedCodePoints, found]);
}

const file = fs.createWriteStream(output);
const write = record => file.write(JSON.stringify(record) + '\n');
const total = { links: 0, tints: 0, looks: 0 };
for (let i = 0; i < Number(count); i++) {
	const links = new Text(linkText());
	const found = computeLinks(links).map(link => links.bytes(link.range));
	total.links += found.length;
	write(['links', links.value, found]);

	const tints = new Text(tintText());
	const colors = computeDefaultDocumentColors(tints).map(({ range, color }) => {
		// What the editor makes of it.
		const { r, g, b, a } = new RGBA(Math.round(255 * color.red), Math.round(255 * color.green), Math.round(255 * color.blue), color.alpha);
		return [...tints.bytes(range), r, g, b, Math.round(a * 1000)];
	});
	total.tints += colors.length;
	write(['tints', tints.value, colors]);
	looks();
}

const css = Color.Format.CSS;
function writeColor(red, green, blue, alpha) {
	const color = new Color(new RGBA(red, green, blue, alpha / 1000));
	write(['write', red, green, blue, alpha, css.formatRGB(color), css.formatHSL(color), css.formatHexA(color, true)]);
}
for (let alpha = 0; alpha <= 1000; alpha++) { writeColor(random(256), random(256), random(256), alpha); }
for (let i = 0; i < Number(count); i++) {
	const close = random(256), near = () => random(2) ? random(256) : Math.min(255, close + random(3));
	writeColor(near(), near(), near(), 1000);
}
file.end();
console.log(total);
