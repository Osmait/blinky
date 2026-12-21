// The trees that the snippets of Monaco make: the templates of its tests, and random ones.
//
// Usage: node oracle/snippets.mjs VSCODE OUTPUT
//
// Each line is a template with its tree, written as in `dump`, or a text in another case.
import fs from 'node:fs';
import { monaco, random } from './lib.mjs';

const [vscode, output] = process.argv.slice(2);
const parser = await monaco(vscode, 'contrib/snippet/browser/snippetParser.js');
const { SnippetParser, TextmateSnippet, Text, Placeholder, Choice, Variable, FormatString } = parser;
const { parse } = SnippetParser.prototype;
const bytes = text => Buffer.byteLength(text);
const sum = numbers => numbers.reduce((all, x) => all + x, 0);

// A tree as text. Each string has its size before it, so nothing needs a backslash.
const put = text => `${bytes(text)}:${text}`;
const flagBits = { d: 1, g: 2, i: 4, m: 8, s: 16, u: 32, v: 64, y: 128 };
function dumpFormat(x) {
	if (x instanceof Text) { return `t${put(x.value)}`; }
	const shape = x.shorthandName ? 1 : x.ifValue && x.elseValue ? 4 : x.ifValue ? 2 : x.elseValue ? 3 : 0;
	return `f${x.index},${shape},${put(x.shorthandName ?? x.ifValue ?? '')}${put(x.elseValue ?? '')}`;
}
const dumpTransform = x => x ? `/${sum([...x.regexp.flags].map(f => flagBits[f]))}[${x.children.map(dumpFormat).join('')}]` : '';
function dump(x) {
	const inside = `(${x.children.map(dump).join('')})`;
	if (x instanceof Text) { return `t${put(x.value)}`; }
	if (x instanceof Placeholder) { return `p${x.index}${dumpTransform(x.transform)}${inside}`; }
	if (x instanceof Choice) { return `c(${x.options.map(dump).join('')})`; }
	if (x instanceof Variable) { return `v${put(x.name)}${dumpTransform(x.transform)}${inside}`; }
	return inside;
}

function record(title, template, isInserted, isEnforced, value) {
	const snippet = parse.call(new SnippetParser(), template, isInserted, isEnforced);
	const text = snippet.toString();
	const places = snippet.placeholders;
	const made = {
		title, template, final: (isInserted ? 1 : 0) + (isEnforced ? 2 : 0), tree: dump(snippet), text,
		textmate: snippet.toTextmateString(), clone: snippet.clone().toTextmateString(),
		places: places.flatMap(x => [bytes(text.slice(0, snippet.offset(x))), snippet.fullLen(x) ? bytes(x.toString()) : 0]),
		value, transforms: places.filter(x => x.transform).map(x => x.transform.resolve(value)),
	};
	snippet.resolveVariables({ resolve: () => value });
	return { ...made, resolved: snippet.toString() };
}

// The ones of the tests. Their names say which tests are played.
const out = [];
let title;
let asked = [];
SnippetParser.prototype.parse = function (template, isInserted, isEnforced) {
	asked.push([template, Boolean(isInserted), Boolean(isEnforced)]);
	return parse.call(this, template, isInserted, isEnforced);
};
globalThis.suite = (name, body) => body();
globalThis.setup = globalThis.teardown = globalThis.suiteSetup = globalThis.suiteTeardown = () => { };
globalThis.test = (name, body) => {
	title = name;
	asked = [];
	body();
	for (const x of asked) { out.push(record(title, ...x, 'fooBar-baz_Qux')); }
};
await monaco(vscode, 'contrib/snippet/test/browser/snippetParser.test.js');
const fromTests = out.length;

// Random templates: pieces that make sense, and tokens that may break them.
const next = random(20261221);
const pick = list => list[next(list.length)];
const words = ['foo', 'Bar', 'x', ' ', '\n', 'é', '😀', 'ñandú', '10', '_a1', '-'];
const tokens = ['$', '${', '}', '{', ':', '|', ',', '/', '\\', '+', '-', '?', '1', '0', '$1', '${2', '${1|', '${a/', '\\}', '\\$', '\\\\', '\\,'];
const regexes = ['(.*)', '(foo)', 'o', '([a-z]+)', '^(.)|(?:-(.))|(\\.js)', '[A-Z]', 'x*', '', '(', '(a)|(o)', '\\/', '[/\\]]', '$', '(?=[A-Z])', '\\W+', '(.)(.)?', '\\\\', '[', 'a{2}', '^.*$'];
const shorthands = ['upcase', 'downcase', 'capitalize', 'pascalcase', 'camelcase', 'kebabcase', 'snakecase', 'other'];
const values = ['', 'foo', 'fooBar', 'foo_bar-baz.js', 'HTMLParser2 X', 'one\ntwo', 'Ünïcode ßtraße', 'a/b\\c', 'oo', ' my-class.js '];

function format() {
	const group = next(4);
	switch (next(8)) {
		case 0: return `$${group}`;
		case 1: return `\${${group}}`;
		case 2: return `\${${group}:/${pick(shorthands)}}`;
		case 3: return `\${${group}:+${pick(words)}}`;
		case 4: return `\${${group}:-${pick(words)}}`;
		case 5: return `\${${group}:?${pick(words)}:${pick(words)}}`;
		case 6: return `\${${group}:${pick(words)}}`;
		default: return pick([...words, ...tokens]);
	}
}
const many = (most, make) => Array.from({ length: next(most + 1) }, make).join('');
const transform = () => `/${pick(regexes)}/${many(3, format)}/${pick(['', '', 'g', 'g', 'i', 'gi', 'm', 'gm', 's', 'x', 'gg', 'd', 'gy'])}`;
const name = () => next(4) === 0 ? pick(['TM_FILENAME', 'a', '_b', 'foo9']) : next(6);
function piece(depth) {
	const inside = () => depth === 0 ? pick(words) : many(3, () => piece(depth - 1));
	switch (next(10)) {
		case 0: return `$${name()}`;
		case 1: return `\${${name()}}`;
		case 2: case 3: case 4: return `\${${name()}:${inside()}}`;
		case 5: return `\${${name()}|${pick(words)}${many(2, () => `,${pick([...words, '\\,', '\\|', '\\\\', '\\x'])}`)}|}`;
		case 6: return `\${${name()}${transform()}}`;
		case 7: return pick(tokens);
		default: return pick(words);
	}
}
const count = 6000;
while (out.length < fromTests + count) {
	const template = next(5) === 0 ? many(12, () => pick([...tokens, ...words])) : many(5, () => piece(3));
	const made = record('', template, next(2) === 0, next(4) === 0, pick(values));
	if (JSON.stringify(made).length < 6000) { out.push(made); }
}

// The words of the transforms, in more letters.
const letters = ['a', 'b', 'A', 'B', 'C', 'ß', 'ŉ', 'İ', 'Σ', 'σ', 'ǅ', '中', '1', '2', '_', '-', ' ', '\t', '.', '\'', '😀', '𐐀', '𐐨', '\uFEFF', 'ª', '\u0301'];
const cases = [];
for (let index = 0; index < 4000; index++) {
	const value = index < values.length ? values[index] : many(10, () => pick(letters));
	for (const shorthand of shorthands) { cases.push([shorthand, value, new FormatString(1, shorthand).resolve(value)]); }
}
const lines = [...out, ...Array.from({ length: Math.ceil(cases.length / 100) }, (_, at) => ({ cases: cases.slice(at * 100, at * 100 + 100) }))];
fs.writeFileSync(output, lines.map(x => JSON.stringify(x)).join('\n') + '\n');
console.log(`${fromTests} templates of the tests, ${count} random ones, ${cases.length} texts in another case`);
