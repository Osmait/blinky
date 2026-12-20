// TOML, as version 1.0 says it.
export const about = {
	id: 'toml', aliases: ['TOML', 'toml'], mimetypes: ['application/toml'],
	extensions: ['.toml'], filenames: ['Cargo.lock', 'uv.lock', 'poetry.lock'],
};

export const conf = {
	comments: { lineComment: '#' },
	brackets: [['{', '}'], ['[', ']']],
	autoClosingPairs: [
		{ open: '{', close: '}', notIn: ['string', 'comment'] },
		{ open: '[', close: ']', notIn: ['string', 'comment'] },
		{ open: '"', close: '"', notIn: ['string', 'comment'] },
		{ open: '\'', close: '\'', notIn: ['string', 'comment'] },
	],
};

export const language = {
	defaultToken: '',
	tokenPostfix: '.toml',
	part: /(?:[A-Za-z0-9_\-]+|"(?:[^"\\]|\\.)*"|'[^']*')/,
	escape: /\\(?:[btnfr"\\e]|x[0-9A-Fa-f]{2}|u[0-9A-Fa-f]{4}|U[0-9A-Fa-f]{8})/,
	tokenizer: {
		root: [
			[/^(\s*)(\[\[?)(\s*@part(?:\s*\.\s*@part)*\s*)(\]\]?)/, ['', 'delimiter.square', 'type.identifier', 'delimiter.square']],
			{ include: '@value' },
		],
		value: [
			[/\s+/, ''],
			[/#.*/, 'comment'],
			[/@part(?=(?:\s*\.\s*@part)*\s*=)/, 'key'],
			[/"""/, 'string', '@text'],
			[/'''/, 'string', '@text_literal'],
			[/"/, 'string', '@string'],
			[/'[^']*'/, 'string'],
			[/'[^']*/, 'string.invalid'],
			[/\d{4}-\d\d-\d\d(?:[Tt ]\d\d:\d\d(?::\d\d(?:\.\d+)?)?(?:[Zz]|[+-]\d\d:\d\d)?)?/, 'number.date'],
			[/\d\d:\d\d(?::\d\d(?:\.\d+)?)?/, 'number.date'],
			[/0x[0-9A-Fa-f_]+/, 'number.hex'],
			[/0o[0-7_]+/, 'number.octal'],
			[/0b[01_]+/, 'number.binary'],
			[/[+-]?(?:inf|nan)\b/, 'number.float'],
			[/[+-]?\d[\d_]*(?:\.\d[\d_]*(?:[eE][+-]?[\d_]+)?|[eE][+-]?[\d_]+)/, 'number.float'],
			[/[+-]?\d[\d_]*/, 'number'],
			[/(?:true|false)\b/, 'keyword'],
			[/[{}]/, '@brackets'],
			[/\[/, 'delimiter.square', '@array'],
			[/\]/, 'delimiter.square'],
			[/[=,.]/, 'delimiter'],
			[/[A-Za-z0-9_\-]+/, 'invalid'],
		],
		array: [
			[/\]/, 'delimiter.square', '@pop'],
			{ include: '@value' },
		],
		string: [
			[/[^"\\]+$/, 'string.invalid', '@pop'],
			[/[^"\\]+/, 'string'],
			[/@escape$/, 'string.escape', '@pop'],
			[/@escape/, 'string.escape'],
			[/\\.?$/, 'string.escape.invalid', '@pop'],
			[/\\./, 'string.escape.invalid'],
			[/"/, 'string', '@pop'],
		],
		text: [
			[/[^"\\]+/, 'string'],
			[/@escape|\\\s*$/, 'string.escape'],
			[/\\./, 'string.escape.invalid'],
			[/"""(?!")/, 'string', '@pop'],
			[/["\\]/, 'string'],
		],
		text_literal: [
			[/[^']+/, 'string'],
			[/'''(?!')/, 'string', '@pop'],
			[/'/, 'string'],
		],
	},
};
