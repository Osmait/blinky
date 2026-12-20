// Makefiles, as GNU make reads them.
export const about = {
	id: 'makefile', aliases: ['Makefile', 'makefile', 'make'], mimetypes: ['text/x-makefile'],
	extensions: ['.mk', '.mak'], filenames: ['Makefile', 'makefile', 'GNUmakefile'], firstLine: '^#!\\s*/.*\\bmake\\b',
};

export const conf = {
	comments: { lineComment: '#' },
	brackets: [['{', '}'], ['[', ']'], ['(', ')']],
	autoClosingPairs: [
		{ open: '{', close: '}' },
		{ open: '[', close: ']' },
		{ open: '(', close: ')' },
		{ open: '"', close: '"', notIn: ['string', 'comment'] },
		{ open: '\'', close: '\'', notIn: ['string', 'comment'] },
	],
};

export const language = {
	defaultToken: '',
	tokenPostfix: '.makefile',
	directives: ['ifeq', 'ifneq', 'ifdef', 'ifndef', 'else', 'endif', 'include', 'sinclude', 'define', 'endef', 'override',
		'export', 'unexport', 'undefine', 'private', 'vpath', 'load'],
	functions: ['subst', 'patsubst', 'strip', 'findstring', 'filter', 'filter-out', 'sort', 'word', 'wordlist', 'words',
		'firstword', 'lastword', 'dir', 'notdir', 'suffix', 'basename', 'addsuffix', 'addprefix', 'join', 'wildcard', 'realpath',
		'abspath', 'if', 'or', 'and', 'intcmp', 'foreach', 'file', 'call', 'value', 'eval', 'origin', 'flavor', 'error',
		'warning', 'info', 'shell', 'guile', 'let'],
	tokenizer: {
		root: [
			// What the shell gets.
			[/^\t[@\-+]*/, 'delimiter', '@recipe'],
			[/^\s*-include\b/, 'keyword'],
			[/^(\s*)([a-z]+)\b(?=\s|$|\()/, ['', { cases: { '@directives': 'keyword', '@default': '' } }]],
			[/^\s*\.(?:PHONY|SUFFIXES|DEFAULT|PRECIOUS|INTERMEDIATE|SECONDARY|DELETE_ON_ERROR|ONESHELL|SILENT|NOTPARALLEL)\b/, 'predefined'],
			[/[A-Za-z0-9_.\-]+(?=\s*(?:::?:?|[+?!])?=)/, 'variable'],
			[/(?:::?:?|[+?!])?=/, 'operator'],
			[/^[^\s:=#$"'][^:=#$"']*(?=\s*::?(?!=))/, 'type.identifier'],
			[/&?::?/, 'delimiter'],
			[/#.*/, 'comment'],
			{ include: '@common' },
		],
		common: [
			[/\s+/, ''],
			[/\$[@<^+*?%|]/, 'variable.predefined'],
			[/\$\$/, 'string.escape'],
			[/\$[({]/, 'delimiter', '@reference'],
			[/\$\w/, 'variable'],
			[/"(?=(?:[^"\\]|\\.)*")/, 'string', '@string'],
			[/'(?:[^'\\$]|\\.)*'/, 'string'],
			[/\\$/, 'string.escape'],
			[/[^\s$"'#\\:=+?!&@(){},]+/, ''],
		],
		string: [
			[/"/, 'string', '@pop'],
			[/\$\$/, 'string.escape'],
			[/\$[({]/, 'delimiter', '@reference'],
			[/\$[@<^+*?%|\w]/, 'variable'],
			[/\\./, 'string.escape'],
			[/[^"\\$]+/, 'string'],
			[/[$\\]/, 'string'],
		],
		// `$(name)`, or `$(function something)`.
		reference: [
			[/[)}]/, 'delimiter', '@pop'],
			[/([a-z\-]+)(\s+)/, [{ cases: { '@functions': 'predefined', '@default': 'variable' } }, { token: '', switchTo: '@arguments' }]],
			[/\$[({]/, 'delimiter', '@reference'],
			[/\$[@<^+*?%|\w]/, 'variable'],
			[/[^$(){}]+/, 'variable'],
			[/[$({]/, 'variable'],
		],
		arguments: [
			[/[)}]/, 'delimiter', '@pop'],
			[/,/, 'delimiter'],
			[/\(/, '', '@parenthesis'],
			{ include: '@common' },
		],
		parenthesis: [
			[/\)/, '', '@pop'],
			[/\(/, '', '@parenthesis'],
			{ include: '@common' },
		],
		// It goes on in the next line after a `\`.
		recipe: [
			[/^(?![\t])/, { token: '@rematch', next: '@pop' }],
			[/^\t[@\-+]*/, 'delimiter'],
			[/#.*/, 'comment'],
			{ include: '@common' },
		],
	},
};
