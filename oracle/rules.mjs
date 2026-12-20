// What VS Code answers about the rules of each language: where words are, what Enter does, how a line is indented, and
// which files it has.
//
// Usage: node oracle/rules.mjs VSCODE DEFINITIONS OUTPUT [LINES] [SEED]
//
// Each line is a language with its answers, and the last one has the files. Places are in bytes of UTF-8.
import fs from 'node:fs';
import path from 'node:path';
import { grammarsLoad } from './grammars.mjs';
import { monaco, random } from './lib.mjs';

const [vscode, definitions, output, count = '40', seed = '1'] = process.argv.slice(2);
const below = random(Number(seed));
const pick = list => list[below(list.length)];
const { ResolvedLanguageConfiguration } = await monaco(vscode, 'common/languages/languageConfigurationRegistry.js');
const { getWordAtText } = await monaco(vscode, 'common/core/wordHelper.js');
const { ModesRegistry } = await monaco(vscode, 'common/languages/modesRegistry.js');
const { LanguageService } = await monaco(vscode, 'common/services/languageService.js');
const { URI } = await monaco(vscode, '../base/common/uri.js');

const fixtures = path.join(vscode, 'extensions/vscode-colorize-tests/test/colorize-fixtures');
const texts = fs.readdirSync(fixtures).sort().map(file => path.join(fixtures, file)).filter(file => fs.statSync(file).isFile())
	.flatMap(file => fs.readFileSync(file, 'utf8').split(/\r\n|\n|\r/)).filter(x => x.length > 0 && x.length < 160 && x.isWellFormed());
const spaces = ['', ' ', '\t', '    ', '\u00a0', '\u3000'];
const pieces = ['/**', '/*', '*/', ' * ', ' */', '//', '///', '//!', '#', '#region', '#endregion', '//#region x', '<div>', '</div>', '<br>', '{',
	'}', '(', ')', '[', ']', 'begin', 'end', 'begins', 'xend', 'do', 'if x then', 'else', 'endif', 'if (a)', 'for (;;)', 'case 1:', 'default:', 'def f:',
	'class A', 'return x', '"a b"', '\'', 'ña', '😀', 'a.b', '-1.5', '3.14x', '$a', '@b', 'x-y', ':', ';', '\\\\', '- [ ]', '1.', '> '];
const compose = () => Array.from({ length: below(4) }, () => pick(spaces) + pick(pieces)).join('') + pick(spaces);
const line = () => below(2) ? compose() : pick(texts);
const bytes = (text, at) => Buffer.byteLength(text.slice(0, at));

const grammars = await grammarsLoad(definitions);
const out = [];
for (const { name, conf } of grammars) {
	const rules = new ResolvedLanguageConfiguration(name, conf ?? {});
	const notIn = x => ['String', 'Comment', 'RegEx'].reduce((sum, each, index) => sum | (x[`_in${each}`] === false ? 1 << index : 0), 0);
	const pairs = {
		closing: rules.characterPair.getAutoClosingPairs().map(x => [x.open, x.close, notIn(x)]),
		surrounding: rules.characterPair.getSurroundingPairs().map(x => [x.open, x.close, 0]),
	};
	const comments = [rules.comments?.lineCommentToken ?? '', rules.comments?.blockCommentStartToken ?? '', rules.comments?.blockCommentEndToken ?? ''];
	const words = [], indents = [], enters = [];
	for (let turn = 0; turn < Number(count); turn++) {
		// Some are longer than what Monaco looks at in one go.
		const text = turn % 10 === 9 ? Array.from({ length: 30 }, () => pick(texts)).join(' ') : line();
		let at = below(text.length + 1);
		// Never inside of an emoji.
		if (/[\udc00-\udfff]/.test(text[at] ?? '')) { at--; }
		const word = getWordAtText(at + 1, rules.getWordDefinition(), text, 0, { maxLen: 1000, windowSize: 15, timeBudget: 1e9 });
		words.push([text, bytes(text, at), word ? bytes(text, word.startColumn - 1) : -1, word ? bytes(text, word.endColumn - 1) : -1]);
		if (rules.indentRulesSupport) { const each = line(); indents.push([each, rules.indentRulesSupport.getIndentMetadata(each)]); }
		const around = [line(), line(), line()], level = below(5);
		const enter = rules.onEnter(level, ...around);
		enters.push([...around, level, enter ? enter.indentAction : -1, enter?.appendText ?? '', enter?.removeText ?? 0]);
	}
	out.push({ language: name, comments, ...pairs, words, indents, enters });
}

for (const { about } of grammars) { ModesRegistry.registerLanguage(about); }
const service = new LanguageService();
const endings = grammars.flatMap(({ about }) => [...about.extensions ?? [], ...about.filenames ?? []]);
const files = [];
for (let turn = 0; turn < Number(count) * 40; turn++) {
	const base = pick(['', 'a', 'Makefile', 'x.y', 'ñ', 'foo.bar.']), ending = below(5) ? pick(endings) : pick(['.txt', '', '.c.zig', '.nothing']);
	const file = `/${pick(['', 'src/', 'a.c/', 'Makefile/'])}${base}${below(4) ? ending : ending.toUpperCase()}`;
	const first = pick(['', '', '#!/usr/bin/env node', '#!/usr/bin/python3.12', '<?xml version="1.0"?>', '<svg>', '#!/usr/bin/make -f', 'x']);
	const id = service.guessLanguageIdByFilepathOrFirstLine(URI.file(file), first);
	files.push([file, first, id === 'unknown' ? null : id]);
}
out.push({ files });
fs.writeFileSync(output, out.map(x => JSON.stringify(x)).join('\n') + '\n');
console.log(`${grammars.length} languages, ${files.length} files`);
