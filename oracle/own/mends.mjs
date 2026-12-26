// What the grammars of Monaco read wrong, and how they read it here. `grammarsLoad` calls it, so the data of `grammars/`
// and the colours that `oracle/tokens.mjs` records have the same changes. `docs/DIVERGENCES.md` says which ones.
//
// In the colours, only what makes the lines after it wrong is changed. A rule is found by its pattern, and one that is not there stops the
// program: another version of Monaco cannot lose a change without anybody knowing.
import { patternExpand } from '../convert.mjs';

const partsOf = rule => Array.isArray(rule) ? rule : [rule.regex, rule.action];
const textOf = pattern => typeof pattern === 'string' ? pattern : pattern.source;

// Calls `make` with each rule that has that pattern, and puts what it answers in its place.
function rulesReplace(language, pattern, make) {
	let count = 0;
	for (const [state, rules] of Object.entries(language.tokenizer)) {
		language.tokenizer[state] = rules.flatMap(rule => {
			if (rule.include || patternExpand(language, textOf(partsOf(rule)[0]), 'mends') !== pattern.source) { return [rule]; }
			count += 1;
			return make(rule);
		});
	}
	if (count === 0) { throw new Error(`No rule has the pattern ${pattern.source}`); }
}
function rulesReplaceAll(language, changes) {
	for (const [pattern, rules] of changes) { rulesReplace(language, pattern, () => rules); }
}

// A `\` goes with the letter after it, whatever that is, and also with the end of the line.
const escaped = (token, quote) => [[/\\./, token], [new RegExp(`[^\\\\${quote}]+`), token], [/\\/, token]];

// The name of the state has the word that ends a document, whatever its letters are. Above it goes the rest of this line, which
// is code. A word that is made of pieces, as `E"O"F`, or that something else follows, as in `[1<<2]`, opens nothing.
const documentOpen = (mark, state, first = [{ token: 'constants', next: `${state}.$4` }, 'white']) => [["'", "[^']+", "'"], ['"', '[^"]+', '"'], ['\\\\?', '[^\\s;&|<>()`\'"\\\\$[\\]{}=*?#]+', '']]
	.map(([open, word, close]) => [new RegExp(`(${mark})(\\s*)(${open})(${word})(${close})(?=[\\s;&|<>()\`]|$)`),
		[...first, 'string.heredoc.delimiter', { token: 'string.heredoc', next: '@documentRest' }, 'string.heredoc.delimiter']]);
// Another one in the same line goes above the first, so both are one text that ends where the last one does.
const documentMore = (mark, state) => documentOpen(mark, state, [{ token: 'constants', switchTo: '@documentsEnd' },
	{ token: 'white', next: `${state}.$4` }]);
const documentLines = (state, line) => [[line, { cases: {
	[`$S0==${state}.$1`]: { token: 'string.heredoc.delimiter', next: '@pop' }, '@default': 'string.heredoc' } }]];

function shell(language) {
	const { tokenizer } = language;
	// Its words are in small letters here, and the shell looks at that.
	language.ignoreCase = false;
	rulesReplaceAll(language, [
		// Inside of `$( )` there is code again, with its own strings, and after it the string goes on.
		[/'/, [[/'/, 'string', '@stringBody']]],
		[/\$\(/, [[/\$\((?=\()/, 'variable', '@sum'], [/\$\(/, 'variable', '@command']]],
		// `<<<` has a text of the same line.
		[/(<<[-<]?)(\s*)(['"`]?)([\w\-]+)(['"`]?)/, [[/<<</, 'constants'], ...documentOpen('<<-', '@documentTabs'),
			...documentOpen('<<', '@document')]],
	]);
	tokenizer.root.unshift([/\\./, ''], [/\((?=\()/, '@brackets', '@sumInside']);
	tokenizer.stringBody = [[/'/, 'string', '@pop'], [/./, 'string']];
	tokenizer.dblStringBody = [
		[/"/, 'string', '@pop'],
		[/\\./, 'string.escape'],
		[/\$\((?=\()/, 'variable', '@sum'],
		[/\$\(/, 'variable', '@command'],
		[/\$\{/, 'variable', '@parameterBodyCurlyBrace'],
		[/`/, 'variable', '@commandOld'],
		[/./, 'string'],
	];
	const quoted = (quote, others) => [[/\\./, 'variable'], [quote, 'variable', '@pop'], [/[#:%*@\-!_]/, 'delimiter'],
		[others, 'variable'], [/\\/, 'variable']];
	tokenizer.parameterBodyQuote = quoted(/'/, /[^#:%*@\-!_\\']+/);
	tokenizer.parameterBodyDoubleQuote = quoted(/"/, /[^#:%*@\-!_\\"]+/);
	tokenizer.parameterBodyCurlyBrace = [
		[/\\./, 'variable'],
		[/\}/, 'variable', '@pop'],
		[/\$\((?=\()/, 'variable', '@sum'],
		[/\$\(/, 'variable', '@command'],
		[/\$\{/, 'variable', '@push'],
		[/"/, 'string', '@dblStringBody'],
		// Between the quotes of `"${x:-it's}"` it is only a letter.
		[/'(?:[^'}"]*|[}"]+)'/, 'variable'],
		[/[#:%*@\-!_]/, 'delimiter'],
		[/[^#:%*@\-!_}\\"'$]+/, 'variable'],
		[/['$\\]/, 'variable'],
	];
	// The `)` of `case $1 in a)` does not end the command.
	const inside = [[/case(?=\s.*\sin(?:\s|$))/, '', '@commandCase'], { include: '@root' }];
	tokenizer.command = [[/\)/, 'variable', '@pop'], [/\(/, '@brackets', '@commandInside'], ...inside];
	tokenizer.commandInside = [[/\)/, '@brackets', '@pop'], [/\(/, '@brackets', '@push'], ...inside];
	tokenizer.commandCase = [[/esac(?![\w-])/, 'keyword', '@pop'], ...inside];
	tokenizer.commandOld = [[/`/, 'variable', '@pop'], { include: '@root' }];
	// Here `<<` moves bits, and there are no comments: `16#ff` is a number, and so is `10#$text`.
	tokenizer.sum = [[/\)/, 'variable', '@pop'], [/\(/, '@brackets', '@sumInside'], { include: '@sumBody' }];
	tokenizer.sumInside = [[/\)/, '@brackets', '@pop'], [/\(/, '@brackets', '@push'], { include: '@sumBody' }];
	tokenizer.sumBody = [[/<<=?/, 'delimiter'], [/\d+#\w*/, 'number'], [/#/, 'delimiter'], { include: '@root' }];
	tokenizer.documentRest = [[/^/, '', '@pop'], [/<<</, 'constants'], ...documentMore('<<-', '@documentTabs'),
		...documentMore('<<', '@document'), { include: '@root' }];
	tokenizer.documentsEnd = [[/^/, '', '@popall']];
	tokenizer.document = documentLines('document', /^(.+)$/);
	tokenizer.documentTabs = documentLines('documentTabs', /^\t*(.*)$/);
}

function python(language) {
	const { tokenizer } = language;
	const isLong = (quote, state) => [new RegExp(`f${quote}{3}`), 'string.escape', state];
	rulesReplaceAll(language, [
		[/f'{1,3}/, [isLong('\'', '@fLongString'), [/f'/, 'string.escape', '@fStringBody']]],
		[/f"{1,3}/, [isLong('"', '@fLongDblString'), [/f"/, 'string.escape', '@fDblStringBody']]],
		[/[^']+/, escaped('string', '\'')],
		[/[^"]+/, escaped('string', '"')],
		// The width of a format may have its own `{ }`.
		[/[:][^}]+/, [[/:(?:[^{}]|\{[^{}]*\})+/, 'string'], [/[:][^}]+/, 'string']]],
	]);
	// A `:` between `[` and `]` starts no format, and the `]` after it is the pair of the `[`.
	const code = /\{(?:[^{}[\]'":!=]|\[[^{}[\]]*\])+/;
	for (const state of ['fStringBody', 'fDblStringBody']) {
		tokenizer[state].unshift([/\{\{|\}\}/, 'string'], [code, 'identifier', '@fStringDetail']);
	}
	const long = (end, inside) => [
		[/\{\{|\}\}/, 'string'],
		[code, 'identifier', '@fStringDetail'],
		[/\{[^}':!=]*/, 'identifier', '@fStringDetail'],
		[/\\./, 'string'],
		[end, 'string.escape', '@pop'],
		[inside, 'string'],
		[/['"\\]/, 'string'],
	];
	tokenizer.fLongString = long(/'''/, /[^\\'{}]+/);
	tokenizer.fLongDblString = long(/"""/, /[^\\"{}]+/);
}

function mysql(language) {
	rulesReplaceAll(language, [[/[^']+/, escaped('string', '\'')], [/[^"]+/, escaped('string.double', '"')]]);
}

// Between `'` only `\'` is something else.
function redis(language) {
	rulesReplaceAll(language, [[/[^']+/, [[/\\'/, 'string'], [/[^\\']+/, 'string'], [/\\/, 'string']]], [/[^"]+/, escaped('string.double', '"')]]);
}

function swift(language) {
	rulesReplaceAll(language, [[/[^"]+/, escaped('string', '"')]]);
}

function pgsql(language) {
	rulesReplace(language, /'/, rule => partsOf(rule)[2] === '@string' || partsOf(rule)[1].next === '@string'
		? [[/e'/, 'string', '@stringEscaped'], rule] : [rule]);
	language.tokenizer.stringEscaped = [...escaped('string', '\''), [/''/, 'string'], [/'/, 'string', '@pop']];
	// What is between `$$` is most often the code of a function, and it has its colours. It is a text when a quote stays
	// open in it.
	language.tokenizer.root.unshift([/\$(\w*)\$[^$']*'[^$']*(?:'[^$']*'[^$']*)*\$\1\$/, 'string']);
}

// After `#include NAME` there is nothing to wait for.
function c(language) {
	rulesReplace(language, /^\s*#\s*include/, ([, ...action]) => [
		[/^\s*#\s*include(?:_next)?(?=\s*(?:<[^<>]*>|"[^"]*"))/, ...action],
		[/^\s*#\s*include/, 'keyword.directive.include'],
	]);
}

// A `/` between `[` and `]` does not end a regular expression.
function javascript(language) {
	const change = (from, to) => rulesReplace(language, from, ([, ...action]) => [[to, ...action]]);
	change(/\/(?=([^\\\/]|\\.)+\/([dgimsuy]*)(\s*)(\.|;|,|\)|\]|\}|$))/,
		/\/(?=([^\\\/[]|\\.|\[(?:[^\]\\]|\\.)*\])+\/([dgimsuy]*)(\s*)(\.|;|,|\)|\]|\}|$))/);
	change(/(\[)(\^?)(?=(?:[^\]\\\/]|\\.)+)/, /(\[)(\^?)(?=(?:[^\]\\]|\\.)+)/);
}

// The name of a tag starts with a letter, as CommonMark says, so `node <18` opens none. An address between `<` and `>` has
// the colours of a tag, and ends in its line. What stays open ends with its paragraph: at an empty line, or where a block of code starts.
function markdown(language) {
	rulesReplace(language, /<(\w+)\/>/, ([, ...action]) => [[/<([a-zA-Z]\w*)\/>/, ...action]]);
	rulesReplace(language, /<(\w+)(\-|\w)*/, ([, ...action]) => [
		[/<(\w+)(?:-[\w-]*)?(?![\w-])(?=[^\s<>:@]*[:@][^\s<>]*>)/, ...action],
		[/<([a-zA-Z]\w*)(?:-[\w-]*)?(?=[\s\/>]|$)/, ...action],
	]);
	language.tokenizer.tag.unshift([/^\s*$/, '', '@pop'], [/^\s*(?:```|~~~)/, '@rematch', '@pop']);
}

const MENDS = { c, cpp: c, javascript, markdown, mysql, pgsql, python, redis, shell, swift, typescript: javascript };

// Names and files that people write and Monaco does not know, as the ones of the blocks of Markdown.
const NAMES = {
	c: { aliases: ['h'] },
	clojure: { aliases: ['clj', 'cljs'] },
	cpp: { aliases: ['cc', 'cxx', 'hpp'], extensions: ['.ipp', '.inl', '.tpp'] },
	csharp: { aliases: ['cs'] },
	dockerfile: { aliases: ['docker', 'containerfile'], filenames: ['Containerfile'] },
	elixir: { aliases: ['exs'] },
	fsharp: { aliases: ['fs'] },
	go: { aliases: ['golang'] },
	javascript: { aliases: ['jsx', 'javascriptreact', 'mjs', 'cjs', 'node'] },
	julia: { aliases: ['jl'] },
	kotlin: { aliases: ['kt', 'kts'] },
	markdown: { aliases: ['md'] },
	'objective-c': { aliases: ['objc', 'objectivec'] },
	powershell: { aliases: ['pwsh'] },
	python: { aliases: ['py3', 'python3', 'pyi'], extensions: ['.pyi'] },
	rust: { aliases: ['rs'] },
	shell: {
		aliases: ['bash', 'zsh', 'ksh', 'console', 'shellscript'], extensions: ['.zsh', '.ksh'],
		filenames: ['.bashrc', '.bash_profile', '.bash_aliases', '.bash_logout', '.profile', '.zshrc', '.zshenv', '.zprofile', '.kshrc'],
		firstLine: '^#!.*\\b(?:ba|da|k|z)?sh\\b',
	},
	typescript: { aliases: ['tsx', 'typescriptreact', 'mts', 'cts'] },
};

// The marks of a comment that Monaco does not have, or has wrong. In `mips` and `vb` there is none for several lines.
const ANGLE = { blockComment: ['<#--', '-->'] }, BRACKET = { blockComment: ['[#--', '--]'] };
const COMMENTS = {
	dockerfile: { lineComment: '#' },
	// The ones that find out which tags a text has start with these.
	freemarker2: ANGLE,
	'freemarker2.tag-angle.interpolation-bracket': ANGLE,
	'freemarker2.tag-angle.interpolation-dollar': ANGLE,
	'freemarker2.tag-auto.interpolation-bracket': ANGLE,
	'freemarker2.tag-auto.interpolation-dollar': ANGLE,
	'freemarker2.tag-bracket.interpolation-bracket': BRACKET,
	'freemarker2.tag-bracket.interpolation-dollar': BRACKET,
	julia: { lineComment: '#', blockComment: ['#=', '=#'] },
	liquid: { blockComment: ['{% comment %}', '{% endcomment %}'] },
	mips: { blockComment: undefined },
	tcl: { lineComment: '#' },
	vb: { blockComment: undefined },
};

// Two languages may share one grammar, so each one gets its own.
export function mend(grammar) {
	const { name, about, conf } = grammar, change = MENDS[name], names = NAMES[name], comments = COMMENTS[name];
	if (!change && !names && !comments) { return grammar; }
	const mended = { ...grammar, language: structuredClone(grammar.language), isMended: true };
	change?.(mended.language);
	if (comments) { mended.conf = { ...conf, comments: { ...conf.comments, ...comments } }; }
	if (names) {
		const both = key => [...about[key] ?? [], ...names[key] ?? []];
		mended.about = { ...about, aliases: both('aliases'), extensions: both('extensions'), filenames: both('filenames'),
			firstLine: names.firstLine ?? about.firstLine };
	}
	return mended;
}
