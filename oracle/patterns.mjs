// What V8 answers for every pattern that the rules of a language may use: the ones of the grammars of Monaco, the ones of
// the language files of VS Code, and a list that has one of each thing of the syntax.
//
// Usage: node oracle/patterns.mjs VSCODE DEFINITIONS OUTPUT [CASES] [SEED]
import fs from 'node:fs';
import path from 'node:path';
import { grammarsLoad } from './grammars.mjs';
import { monaco, random } from './lib.mjs';

const [vscode, definitions, output, cases = '4', seed = '1'] = process.argv.slice(2);
const below = random(Number(seed));
const all = new Map();
function add(source, flags) {
	const kept = flags.replace(/[gyd]/g, '');
	all.set(`${kept}/${source}`, { source, flags: kept });
}

// Guards are compiled out of sight, so the constructor is watched while a grammar is compiled.
const { compile } = await import(path.resolve(vscode, 'out/vs/editor/standalone/common/monarch/monarchCompile.js'));
const Native = globalThis.RegExp;
const copy = value => value instanceof Native || typeof value !== 'object' || value === null ? value
	: Array.isArray(value) ? value.map(copy) : Object.fromEntries(Object.entries(value).map(([k, v]) => [k, copy(v)]));
function walk(value) {
	if (value instanceof Native) { add(value.source, value.flags); return; }
	if (value && typeof value === 'object') { Object.values(value).forEach(walk); }
}
for (const { name, language, conf } of await grammarsLoad(definitions)) {
	const made = [];
	globalThis.RegExp = new Proxy(Native, { construct: (target, args) => { made.push(args); return new target(...args); } });
	const lexer = compile(name, copy(language));
	globalThis.RegExp = Native;
	made.forEach(([source, flags]) => add(source, flags ?? ''));
	for (const [state, rules] of Object.entries(lexer.tokenizer)) {
		for (const rule of rules.filter(x => !(x.regex instanceof Native))) {
			// What it makes depends on the name of the state.
			for (const part of ['x', 'END', 'a-b', 'R"(', 'div', '"""', '$', '(.*)+']) {
				const pattern = rule.resolveRegex(`${state}.${part}.${part}`);
				add(pattern.source, pattern.flags);
			}
		}
	}
	walk(conf);
}

const { parse } = await monaco(vscode, '../base/common/jsonc.js');
const one = value => {
	if (typeof value === 'string') { add(value, ''); } else if (value?.pattern !== undefined) { add(value.pattern, value.flags ?? ''); }
};
const extensions = path.join(vscode, 'extensions');
for (const file of fs.readdirSync(extensions, { recursive: true }).sort()) {
	if (!file.endsWith('language-configuration.json') || file.includes('node_modules')) { continue; }
	const json = parse(fs.readFileSync(path.join(extensions, file), 'utf8'));
	one(json.wordPattern);
	Object.values(json.indentationRules ?? {}).forEach(one);
	for (const rule of json.onEnterRules ?? []) { ['beforeText', 'afterText', 'previousLineText'].forEach(key => one(rule[key])); }
	one(json.folding?.markers?.start);
	one(json.folding?.markers?.end);
}

const syntax = [
	'a|b|', 'a*?b', 'a+?', 'a??b', '(a|ab)(c|bcd)(d*)', '(a*)*', '(a*)+b', '(?:a?){3}b', '(a|b){2,4}?c', 'a{0}b', 'a{2}', 'a{0,2000}b', '[ab]{1,60000}?c', '.{1001,}|b', 'a{,2}', 'x{', '{}',
	'(z)((a+)?(b+)?(c))*', '(?=(a+))a*b\\1', '(?!(a))b\\1', '(?<=a)b', '(?<!a)b', '(?<=(\\d+))x', '(?<=\\1(a))b', '(a)|b\\1', '(?<n>a)\\k<n>',
	'(?=a)*b', '^a$', '\\ba\\b', '\\Ba', '[^]', '[]', '[a-c-e]', '[\\w-x]', '[\\d\\-z]', '[\\]\\\\]', '[^\\W_]', '\\cA', '[\\b]', '\\0', '\\x41', '\\u0041',
	'\\uD83D\\uDE00', '\\/', '\\-', '.', '\\s+\\S', '\\D\\W', '(?:(?:(?:a)))+', '((a)|(b)|c)+', '(?:a|b|[cd])*e', 'ñ+', '[à-ü]', '中|文',
	'(?<!\\\\)(?:\\\\\\\\)*"', '(["\'])(?:\\\\.|(?!\\1).)*\\1', '(?:)', '()', '(|a)+', '(?:a|())*b', '(a?)*?b', '[\\s\\S]*?end', '(?=.*x)(?!.*y).+',
	'\\bB', '\\BB', '\\bBegin',
	'(?i:a)b', '(?-i:a)b', '(?i-s:a.)x', '(?s:.)$', '(?-s:.+)', '(?m:^a$)', '(?-m:^a$)', '(?i:(?-i:a)a)a', '(a)(?i:\\1)', '(?i:(a))\\1', '(?i:a|b)c',
	'\\k<n>(?<n>a)', '(?:\\k<n>x|(?<n>a))+', '\\2(a)(b)', '\\k<n>', '\\k', '\\1', '\\101', '\\08', '\\8', '\\377', '\\400', '[\\101-\\132]', '[\\1\\8]', '\\0',
];
const cased = ['(?i:ſ)K', '(?-i:ſ)K', '(?i:\\b)ſ', '(?i:\\W)', '(?-i:\\W)', '(?-i:\\w)', 'straße', 'ΣΑΣ', '[a-zà-ü]+', '[^k]', 'ſ', 'K', '[ω]', 'ǆ', '\\w', '(a)\\1', 'İ', '\\W', '[\\W]', '[^\\W]', '[^\\w]'];
const unicode = ['\\u{1F600}', '.', '[😀-😂]', '\\p{L}+', '\\P{L}', '[\\p{Nd}_]', '\\p{Lu}\\p{Ll}+', '[^\\p{Alphabetic}]', '\\p{Mn}', '\\p{Punctuation}', '\\p{Script=Han}+',
	'\\p{sc=Latin}+', '\\P{scx=Latin}+', '\\p{gc=Lu}', '\\P{Lu}', '[^\\P{Lu}]', '\\p{LC}+', '\\p{White_Space}', '\\p{Emoji_Presentation}', '\\p{ASCII}+$', '\\p{Any}',
	'\\p{Uppercase}', '(?i:\\p{Lu})', '\\p{S}', '\\p{ID_Start}\\p{ID_Continue}*'];
for (const source of syntax) { ['', 'i', 'm', 's'].forEach(flags => add(source, flags)); }
for (const source of cased) { ['i', 'iu'].forEach(flags => add(source, flags)); }
for (const source of unicode) { ['u', 'iu'].forEach(flags => add(source, flags)); }

// ------------------------------------------------------------------------------------------------ Texts

const fixtures = path.join(vscode, 'extensions/vscode-colorize-tests/test/colorize-fixtures');
const lines = fs.readdirSync(fixtures).sort().map(file => path.join(fixtures, file)).filter(file => fs.statSync(file).isFile())
	.flatMap(file => fs.readFileSync(file, 'utf8').split(/\r\n|\n|\r/)).filter(line => line.length < 120 && line.isWellFormed());
const pieces = ['', ' ', 'a', 'Z', '0', '9', '_', '"', '\'', '\\', '\t', 'ñ', '中', '😀', '.', '-', '//', '/*', '(', ')', '[', '{', '<', '>', '@', '#', '$',
	'e\u0301', '\u00a0', '\u2028', '\r', 'İ', 'ſ', '\u212a', 'aab', 'abc', 'x', 'end'];
// What a pattern says as it is, so that some texts match.
const literals = source => source.replace(/\\u([0-9a-f]{4})/gi, (_, h) => String.fromCharCode(parseInt(h, 16)))
	.replace(/\\[dDwWsSbBpPkc]/g, '\0').replace(/\(\?(:|=|!|<=|<!|<\w+>)/g, '\0').replace(/\\[nrtvf]/g, '\0').replace(/\\(.)/g, '$1\0')
	.split(/[\0()|[\]*+?^${}]+/).filter(s => s.isWellFormed() && s.length > 0);
function textMake(words, hasLines, index) {
	let text = '';
	if (index % 3 === 0) {
		text = lines[below(lines.length)];
		if (below(2) === 0) { text = text.slice(below(text.length + 1)); }
	} else {
		for (let parts = 1 + below(5); parts > 0; parts--) {
			text += below(3) > 0 && words.length > 0 ? words[below(words.length)] : pieces[below(pieces.length)];
		}
		if (below(4) === 0) { text = text.toUpperCase(); }
		if (hasLines && below(2) === 0) { text = `${text}\n${words[0] ?? 'a'}\n`; }
	}
	return text;
}
const isHalf = (text, at) => at > 0 && /^[\ud800-\udbff][\udc00-\udfff]$/.test(text.slice(at - 1, at + 1));

const out = [];
let halves = 0, found = 0, total = 0;
for (const { source, flags } of all.values()) {
	const words = literals(source);
	const groups = new RegExp(`${source}|`, flags).exec('').length;
	const answers = [];
	for (let index = 0; index < Number(cases) * (syntax.includes(source) ? 4 : 1); index++) {
		const text = textMake(words, /[ms]/.test(flags), index);
		if (!text.isWellFormed()) { continue; }
		const places = new RegExp(source, `${flags}d`).exec(text)?.indices.flatMap(p => p ?? [-1, -1]);
		// Without the flag `u`, V8 sees an emoji as two letters, and can stop in the middle: `docs/DIVERGENCES.md`.
		if (!flags.includes('u') && /[\ud800-\udfff]/.test(text)) { halves++; continue; }
		if (places?.some(p => isHalf(text, p))) { halves++; continue; }
		answers.push([text, places ? places.map(p => p < 0 ? -1 : Buffer.byteLength(text.slice(0, p))) : null]);
		total++;
		found += places ? 1 : 0;
	}
	out.push(JSON.stringify({ source, flags, groups, answers }));
}
fs.writeFileSync(output, out.join('\n') + '\n');
console.log(`${out.length} patterns, ${total} texts, ${found} matches, ${halves} with half a letter`);
