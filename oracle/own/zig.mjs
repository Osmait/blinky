// Zig. It started as the grammar of another project of the owner of Blinky, which also has the MIT license.
export const about = { id: 'zig', aliases: ['Zig', 'zig'], mimetypes: ['text/x-zig'], extensions: ['.zig', '.zon'] };

export const conf = {
	comments: { lineComment: '//' },
	brackets: [['{', '}'], ['[', ']'], ['(', ')']],
	autoClosingPairs: [
		{ open: '{', close: '}' },
		{ open: '[', close: ']' },
		{ open: '(', close: ')' },
		{ open: '"', close: '"', notIn: ['string', 'comment'] },
		{ open: '\'', close: '\'', notIn: ['string', 'comment'] },
	],
	surroundingPairs: [
		{ open: '{', close: '}' },
		{ open: '[', close: ']' },
		{ open: '(', close: ')' },
		{ open: '"', close: '"' },
		{ open: '\'', close: '\'' },
	],
	// A comment of documentation, and a string of many lines, go on in the next line.
	onEnterRules: [
		{ beforeText: /^\s*\/\/\/(?!\/)/, action: { indentAction: 0, appendText: '/// ' } },
		{ beforeText: /^\s*\/\/!/, action: { indentAction: 0, appendText: '//! ' } },
		{ beforeText: /^\s*\\\\/, action: { indentAction: 0, appendText: '\\\\' } },
	],
};

export const language = {
	defaultToken: '',
	tokenPostfix: '.zig',
	keywords: ['addrspace', 'align', 'allowzero', 'and', 'anyframe', 'anytype', 'asm', 'async', 'await', 'break', 'callconv',
		'catch', 'comptime', 'const', 'continue', 'defer', 'else', 'enum', 'errdefer', 'error', 'export', 'extern', 'fn', 'for',
		'if', 'inline', 'linksection', 'noalias', 'noinline', 'nosuspend', 'opaque', 'or', 'orelse', 'packed', 'pub', 'resume',
		'return', 'struct', 'suspend', 'switch', 'test', 'threadlocal', 'try', 'union', 'unreachable', 'usingnamespace', 'var',
		'volatile', 'while'],
	constants: ['true', 'false', 'null', 'undefined'],
	types: ['bool', 'void', 'noreturn', 'type', 'anyerror', 'anyopaque', 'usize', 'isize', 'comptime_int', 'comptime_float',
		'f16', 'f32', 'f64', 'f80', 'f128', 'c_char', 'c_short', 'c_ushort', 'c_int', 'c_uint', 'c_long', 'c_ulong',
		'c_longlong', 'c_ulonglong', 'c_longdouble'],
	escape: /\\(?:[nrt\\'"]|x[0-9A-Fa-f]{2}|u\{[0-9A-Fa-f]+\})/,
	tokenizer: {
		root: [
			[/[ \t\r\n]+/, 'white'],
			[/\/\/(?:!|\/(?!\/)).*/, 'comment.doc'],
			[/\/\/.*/, 'comment'],
			[/\\\\.*/, 'string'],
			[/@"(?:[^"\\]|\\.)*"/, 'identifier'],
			[/"/, 'string.quote', '@string'],
			[/'(?:[^'\\]|@escape)'/, 'string'],
			[/'(?:[^'\\]|\\.)*'?/, 'string.invalid'],
			[/@[A-Za-z_]\w*/, 'predefined'],
			[/[iu]\d+\b/, 'type'],
			[/[A-Za-z_]\w*/, {
				cases: { '@keywords': 'keyword', '@constants': 'keyword.constant', '@types': 'type', '@default': 'identifier' },
			}],
			[/0x[0-9a-fA-F_]+(?:\.(?!\.)[0-9a-fA-F_]+)?(?:[pP][+-]?[\d_]+)?/, 'number.hex'],
			[/0o[0-7_]+/, 'number.octal'],
			[/0b[01_]+/, 'number.binary'],
			[/\d[\d_]*(?:\.\d[\d_]*)?(?:[eE][+-]?[\d_]+)?/, 'number'],
			[/[{}()\[\]]/, '@brackets'],
			[/[;,.]/, 'delimiter'],
			[/[=><!~?:&|+\-*\/%^]+/, 'operator'],
		],
		// It ends with the line, even without its quote.
		string: [
			[/[^"\\]+$/, 'string.invalid', '@pop'],
			[/[^"\\]+/, 'string'],
			[/@escape$/, 'string.escape', '@pop'],
			[/@escape/, 'string.escape'],
			[/\\.?$/, 'string.escape.invalid', '@pop'],
			[/\\./, 'string.escape.invalid'],
			[/"/, 'string.quote', '@pop'],
		],
	},
};
