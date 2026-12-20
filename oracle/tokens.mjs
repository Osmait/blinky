// The colours that the Monarch of VS Code gives to some lines, with each grammar of monaco-editor.
//
// Usage: node oracle/tokens.mjs VSCODE DEFINITIONS JSON_FOLDER OUTPUT [LINES] [SEED]
//
// JSON is the one of the scanner of Monaco. Zig, TOML, Make and CMake are ours, so there only Monarch is compared.
//
// The lines are of the fixtures of VS Code: some of the language, and pieces of all the others, which is how the rules
// that nobody remembers are found.
import fs from 'node:fs';
import path from 'node:path';
import { grammarsLoad, jsonLoad } from './grammars.mjs';
import { monaco, random } from './lib.mjs';

const [vscode, definitions, jsonFolder, output, count = '60', seed = '1'] = process.argv.slice(2);
const below = random(Number(seed));
const { compile } = await monaco(vscode, 'standalone/common/monarch/monarchCompile.js');
const { MonarchTokenizer } = await monaco(vscode, 'standalone/common/monarch/monarchLexer.js');
const { TokenizationRegistry } = await monaco(vscode, 'common/languages.js');
const { ModesRegistry } = await monaco(vscode, 'common/languages/modesRegistry.js');
const { LanguageService } = await monaco(vscode, 'common/services/languageService.js');

const grammars = await grammarsLoad(definitions);
for (const { about } of grammars) { ModesRegistry.registerLanguage(about); }
const service = new LanguageService();
const configuration = { getValue: () => 20000, onDidChangeConfiguration: () => ({ dispose() { } }) };
// Every language is ready from the start. In Monaco an embedded one arrives a moment later.
const tokenizers = new Map(grammars.map(({ name, language }) =>
	[name, new MonarchTokenizer(service, null, name, compile(name, language), configuration)]));
for (const [name, each] of tokenizers) {
	TokenizationRegistry.register(name, { getInitialState: () => each.getInitialState(), tokenize: (...args) => each.tokenize(...args) });
}

const fixtures = path.join(vscode, 'extensions/vscode-colorize-tests/test/colorize-fixtures');
const texts = fs.readdirSync(fixtures).sort().map(file => path.join(fixtures, file)).filter(file => fs.statSync(file).isFile())
	.map(file => ({ ending: path.extname(file), lines: fs.readFileSync(file, 'utf8').split(/\r\n|\n|\r/).filter(x => x.length < 200 && x.isWellFormed()) }));
const foreign = texts.flatMap(x => x.lines).filter(x => x.length > 0);

// For the languages that have others inside: what opens them and what closes them.
const nested = ['<script>', '</script>', '<style>', '</style>', '{{', '}}', '{{{', '<?php', '<?', '?>', '@', '@{', '}', '```js', '```', '~~~', '"""',
	'var a = "b";', 'a { b: c }', '<div class="d">', '<!--', '-->', '/*', '*/', ' ', ' ', 'x'];
// The first end is not the one of the first rule, and the other way around.
const ends = ['<script>', 'var a = 1; </script> {{b}} <?php c ?>', '<script>', 'd {{e}} <?php f ?> </script> g', '<script>x</script><style>y</style>',
	'<style>', 'a { b: c } </style> {{d}} <?php e ?>', '<style>', '{{f}} <?php g ?> </style> h', '<p><script>i</script></p>', '```js', 'var j;', '```', 'k'];
const has = (value, key) => typeof value === 'object' && value !== null && !(value instanceof RegExp)
	&& Object.entries(value).some(([name, each]) => name === key || has(each, key));

const out = [];
let total = 0;
for (const { name, about, language } of grammars) {
	const isNested = has(language.tokenizer, 'nextEmbedded');
	const own = texts.filter(x => about?.extensions?.includes(x.ending)).flatMap(x => x.lines);
	const lines = own.slice(0, Number(count));
	if (isNested) { lines.push(...ends); }
	while (lines.length < Number(count) * (own.length > 0 ? 1.5 : 1)) {
		const from = own.length > 0 && below(2) === 0 ? own : foreign;
		if (isNested && below(4) === 0) {
			lines.push(Array.from({ length: 1 + below(8) }, () => nested[below(nested.length)]).join(''));
			continue;
		}
		// A line cut anywhere leaves things open.
		const line = from[below(from.length)];
		lines.push(below(3) === 0 ? line.slice(0, below(line.length + 1)).toWellFormed().replaceAll('\ufffd', '') : line);
	}
	const main = name === 'json' ? await jsonLoad(jsonFolder) : tokenizers.get(name);
	const types = [], languages = [], tokens = [];
	const index = (list, value) => list.includes(value) ? list.indexOf(value) : list.push(value) - 1;
	let state = main.getInitialState();
	for (const line of lines) {
		let result;
		// The editor does the same with a mistake of a grammar: no colours, and the state of before.
		try { result = main.tokenize(line, true, state); } catch { result = { tokens: [{ offset: 0, type: '', language: name }], endState: state }; }
		state = result.endState;
		tokens.push(result.tokens.flatMap(x => [Buffer.byteLength(line.slice(0, x.offset)), index(types, x.type), index(languages, x.language)]));
		total += result.tokens.length;
	}
	out.push(JSON.stringify({ language: name, types, languages, lines, tokens }));
}
fs.writeFileSync(output, out.join('\n') + '\n');
console.log(`${out.length} languages, ${total} tokens`);
