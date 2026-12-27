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

// The texts that start in the line after `<<` and end at a word. The name of the state has that word, whatever its letters are.
// Above it goes the rest of the line, which is code. Another one in the same line goes above the first, so both are one text that
// ends where the last one does. WORDS has the blanks, the open quote, the word and the close quote of each way to write it, and
// STATES what goes before the word, the pattern of a line and its state. It gives the rules that open one.
function documents({ tokenizer }, words, states, [mark, white]) {
	const delimiter = 'string.heredoc.delimiter';
	const open = first => states.flatMap(([before, , state]) => words.map(([blanks, ...word]) =>
		[new RegExp(`(${before})(${blanks})${word.slice(0, 3).map(x => `(${x})`).join('')}${word[3] ?? ''}`),
			[...first(`${state}.$4`), delimiter, { token: 'string.heredoc', next: '@documentRest' }, delimiter]]));
	tokenizer.documentRest = [[/^/, '', '@pop'], ...open(next => [{ token: mark, switchTo: '@documentsEnd' }, { token: white, next }]),
		{ include: '@root' }];
	tokenizer.documentsEnd = [[/^/, '', '@popall']];
	for (const [, line, state] of states) {
		tokenizer[state.slice(1)] = [[line, { cases: {
			[`$S0==${state.slice(1)}.$1`]: { token: delimiter, next: '@pop' }, '@default': 'string.heredoc' } }]];
	}
	return open(next => [{ token: mark, next }, white]);
}

function shell(language) {
	const { tokenizer } = language;
	// Its words are in small letters here, and the shell looks at that.
	language.ignoreCase = false;
	// A word that is made of pieces, as `E"O"F`, or that something else follows, as in `[1<<2]`, opens nothing.
	const end = '(?=[\\s;&|<>()`]|$)';
	const opens = documents(language, [['\\s*', "'", "[^']*", "'", end], ['\\s*', '"', '[^"]*', '"', end],
		['\\s*', '\\\\?', '[^\\s;&|<>()`\'"\\\\$[\\]{}=*?#]+', '', end]],
	[['<<-', /^\t*(.*)$/, '@documentTabs'], ['<<(?!<)', /^(.*)$/, '@document']], ['constants', 'white']);
	// The `)` of `case $1 in a)` does not end the command. `case` is only a word like the others where no command starts, as in
	// `grep case file in dir`. A rule cannot look back, so it has what is before the word too. A line may also go on with the
	// command of the one before, after a `\`, so there `case` needs its `in`, or to be alone with what it looks at.
	const cases = (...before) => before.flatMap(([mark, token]) => {
		const word = `(case)(?=${mark === '^()' ? '\\s+[^\\s)]+\\s*$|\\s.*\\sin(?:\\s|$)' : '\\s|$'})`;
		const open = { token: '', next: '@commandCase' };
		return [[new RegExp(`${mark}(\\s*)${word}`), [token, 'white', open]],
			[new RegExp(`${mark}(\\s*)(then|do|else|elif|if|while|until)(\\s+)${word}`), [token, 'white', 'keyword', 'white', open]]];
	});
	const command = [/\$\(/, 'variable', '@command'], commandCase = cases(['(\\$\\()', { token: 'variable', next: '@command' }]);
	const places = [['^()', ''], ['([;&|]+)', 'delimiter']];
	const inside = [...cases(...places, ['(\\{)(?=\\s)', '@brackets'], ['(\\()', { token: '@brackets', next: '@commandInside' }]),
		[/\(/, '@brackets', '@commandInside'],
		// In `a=;;` the `;` is not of the `=`.
		[/[=><!~?&|+\-*\/\^.,]+(?=;)/, 'delimiter'], { include: '@root' }];
	rulesReplaceAll(language, [
		// Inside of `$( )` there is code again, with its own strings, and after it the string goes on.
		[/'/, [[/'/, 'string', '@stringBody']]],
		[/\$\(/, [[/\$\((?=\()/, 'variable', '@sum'], ...commandCase, command]],
		// `<<<` has a text of the same line.
		[/(<<[-<]?)(\s*)(['"`]?)([\w\-]+)(['"`]?)/, [[/<<</, 'constants'], ...opens]],
	]);
	tokenizer.root.unshift([/\\./, ''], [/\((?=\()/, '@brackets', '@sumInside']);
	tokenizer.stringBody = [[/'/, 'string', '@pop'], [/./, 'string']];
	tokenizer.dblStringBody = [
		[/"/, 'string', '@pop'],
		[/\\./, 'string.escape'],
		[/\$\((?=\()/, 'variable', '@sum'],
		...commandCase, command,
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
		...commandCase, command,
		[/\$\{/, 'variable', '@push'],
		[/"/, 'string', '@dblStringBody'],
		// Between the quotes of `"${x:-it's}"` it is only a letter.
		[/'(?:[^'}"]*|[}"]+)'/, 'variable'],
		[/[#:%*@\-!_]/, 'delimiter'],
		[/[^#:%*@\-!_}\\"'$]+/, 'variable'],
		[/['$\\]/, 'variable'],
	];
	tokenizer.command = [[/\)/, 'variable', '@pop'], ...inside];
	tokenizer.commandInside = [[/\)/, '@brackets', '@pop'], ...inside];
	// `esac` ends it also where only another command could end.
	tokenizer.commandCase = [
		...[...places, ['(\\))', '@brackets'], ['(\\})', '@brackets'], ['(fi|done)(?=\\s)', 'keyword']].map(([before, token]) =>
			[new RegExp(`${before}(\\s*)(esac)(?![\\w-])`), [token, 'white', { token: 'keyword', next: '@pop' }]]),
		...cases(['(\\))', '@brackets']), ...inside];
	tokenizer.commandOld = [[/`/, 'variable', '@pop'], { include: '@root' }];
	// Here `<<` moves bits, and there are no comments: `16#ff` is a number, and so is `10#$text`.
	tokenizer.sum = [[/\)/, 'variable', '@pop'], [/\(/, '@brackets', '@sumInside'], { include: '@sumBody' }];
	tokenizer.sumInside = [[/\)/, '@brackets', '@pop'], [/\(/, '@brackets', '@push'], { include: '@sumBody' }];
	tokenizer.sumBody = [[/<<=?/, 'delimiter'], [/\d+#\w*/, 'number'], [/#/, 'delimiter'], { include: '@root' }];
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

// The operators of Perl that quote. As the name of a key, a method or a function they are only a name.
function perl(language) {
	const { tokenizer } = language;
	const pattern = '(\\/(?:\\[\\^?\\]?(?:\\\\.|[^\\]\\\\])*\\]|\\\\.|[^\\/\\\\[])+\\/\\w*)';
	const name = '(?:qr|qq|qx|qw|q|m|s|tr|y)(?!\\w)';
	tokenizer.root.unshift(
		[new RegExp(`${name}(?=\\s*(?:\\}|=>))`), ''],
		[new RegExp(`(->)(\\s*)(${name})`), ['operators', 'white', '']],
		[new RegExp(`(sub)(\\s+)(${name})`), ['keyword', 'white', '']],
		[/\$["'`]/, 'variable.predefined'],
		[/`/, 'string', '@commandString'],
		// After any of these `<<` moves bits, whatever comes after it. After a name or a `}` it may be either.
		...[[/0[xX][\da-fA-F_]+/, 'number.hex'], [/\d[\d_]*(?:\.\d+(?:[eE][-+]?\d+)?|[eE][-+]?\d+)/, 'number.float'], [/\d[\d_]*/, 'number'],
			[/[)\]]/, '@brackets']].map(([before, token]) => [new RegExp(`(${before.source})(\\s*)(<<)`), [token, 'white', 'operators']]),
		// After any of these a `/` does not divide.
		[new RegExp(`(=~|!~|&&|\\|\\||[!,?])(\\s*)${pattern}`), ['operators', 'white', 'regexp']],
		[new RegExp(`([({])(\\s*)${pattern}`), ['@brackets', 'white', 'regexp']],
		[new RegExp(`(and|grep|if|not|or|return|split|unless|until|while)(\\s+)${pattern}`),
			[{ cases: { '@keywords': 'keyword', '@default': 'type.identifier' } }, 'white', 'regexp']]);
	tokenizer.commandString = [[/`/, 'string', '@pop'], [/\\./, 'string.escape'], { include: '@variables' }, [/./, 'string']];
	rulesReplaceAll(language, [
		[/\\'/, [[/\\[\\']/, 'string.escape']]],
		// `<<` and a word together, or a quote.
		[/<<\s*['"`]?([\w\-]+)['"`]?/, documents(language, [['', '', '[a-zA-Z_]\\w*', ''], ['\\s*', "'", "[^']*", "'"],
			['\\s*', '"', '[^"]*', '"']], [['<<~', /^\s*(.*)$/, '@documentIndented'], ['<<', /^(.*)$/, '@document']],
		['string.heredoc.delimiter', 'string.heredoc.delimiter'])],
	]);
	// `s` and `tr` have two halves, and after them, or after the only one of `m`, there may be flags. So what comes last goes
	// first in the stack. Between brackets each half has its own ones, and a line may end between them.
	const halves = (names, token, first, second) => [['(', ')'], ['[', ']'], ['{', '}'], ['<', '>']].map(([open, close]) =>
		[new RegExp(`(${names})(\\s*)(\\${open})`), [{ token, switchTo: '@flags' },
			{ token, ...second && { next: `@${second}Second` } }, { token, next: `@${first}.${open}.${close}` }]]).concat(
		[`(${names})()([^\\w\\s.;)\\]}>])`, `(${names})(\\s+)([^\\w\\s.;)\\]}>#=,:+*?&-])`, `(${names})(\\s+)(\\w)`].map(pattern =>
			[new RegExp(pattern), [{ token, switchTo: '@flags' }, { token, ...second && { next: `@${second}.$3.$3` } },
				{ token, next: `@${first}.$3.$3` }]]));
	const second = (state, token) => [[/\s+/, 'white'], [/#.*$/, 'comment'],
		...[['(', ')'], ['[', ']'], ['{', '}'], ['<', '>']].map(([open, close]) =>
			[new RegExp(`\\${open}`), { token, switchTo: `@${state}.${open}.${close}` }]),
		[/[^\w\s]/, { token, switchTo: `@${state}.$0.$0` }], [/(?=.)/, '', '@pop']];
	const kept = tokenizer.quotedConstructs.filter(([pattern]) => /q\|qw|qq\|qx/.test(pattern.source))
		.map(([pattern, ...action]) => [new RegExp(pattern.source.replace('|tr|y', '')), ...action]);
	tokenizer.quotedConstructs = [...kept, ...halves('qr|m', 'regexp.delim', 'qregexp'),
		...halves('s', 'regexp.delim', 'qregexp', 'changed'), ...halves('tr|y', 'string.delim', 'qstring', 'qstring'),
		// It was only a name.
		[/\w+/, '', '@pop']];
	// The end goes first: in `s@a@b@g` it is not the start of a variable.
	const quoted = (token, inside, escape) => [[/\\./, escape], [/$S3/, token, '@pop'], [/$S2/, token, '@push'],
		{ include: '@variables' }, [/./, inside]];
	tokenizer.qregexp = quoted('regexp.delim', 'regexp', 'regexp.escape');
	tokenizer.changed = quoted('regexp.delim', 'string', 'string.escape');
	tokenizer.qqstring = quoted('string.delim', 'string', 'string.escape');
	tokenizer.changedSecond = second('changed', 'regexp.delim');
	tokenizer.qstringSecond = second('qstring', 'string.delim');
	// Below a string there may be the text of a `<<`, so not everything ends with it.
	tokenizer.stringBody.unshift([/'/, 'string', '@pop']);
	tokenizer.dblStringBody.unshift([/"/, 'string', '@pop']);
	delete tokenizer.regexpModifiers;
	tokenizer.flags = [[/^/, '', '@pop'], [/[msixpodualngcer]+/, 'regexp.modifier', '@pop'], [/(?=.)/, '', '@pop']];
}

// Only a line that starts with the word ends the text of `<<<`, and code may come after it.
function php(language) {
	const token = 'string.heredoc.delimiter.php';
	language.tokenizer.phpRoot.unshift(...['"', "'", ''].map(quote =>
		[new RegExp(`<<<[ \\t]*${quote}([a-zA-Z_]\\w*)${quote}\\s*$`), token, '@phpDocument.$1']));
	language.tokenizer.phpDocument = [
		[/^(\s*)([a-zA-Z_]\w*)/, { cases: { '$S0==phpDocument.$2': { token, next: '@pop' }, '@default': 'string.heredoc.php' } }],
		[/.+/, 'string.heredoc.php'],
	];
}

const MENDS = { c, cpp: c, javascript, markdown, mysql, perl, pgsql, php, python, redis, shell, swift, typescript: javascript };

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
