// CMake, as version 4 reads it.
export const about = {
	id: 'cmake', aliases: ['CMake', 'cmake'], mimetypes: ['text/x-cmake'],
	extensions: ['.cmake', '.cmake.in'], filenames: ['CMakeLists.txt'],
};

export const conf = {
	comments: { lineComment: '#', blockComment: ['#[[', ']]'] },
	brackets: [['{', '}'], ['[', ']'], ['(', ')']],
	autoClosingPairs: [
		{ open: '{', close: '}' },
		{ open: '[', close: ']' },
		{ open: '(', close: ')' },
		{ open: '"', close: '"', notIn: ['string', 'comment'] },
	],
	indentationRules: {
		increaseIndentPattern: /^\s*(?:if|elseif|else|foreach|while|function|macro|block)\s*\((?!.*\bend(?:if|foreach|while|function|macro|block)\s*\().*$/i,
		decreaseIndentPattern: /^\s*(?:elseif|else|endif|endforeach|endwhile|endfunction|endmacro|endblock)\s*\(/i,
	},
	folding: { markers: { start: /^\s*#\s*region\b/, end: /^\s*#\s*endregion\b/ } },
};

export const language = {
	defaultToken: '',
	tokenPostfix: '.cmake',
	ignoreCase: true,
	control: ['if', 'elseif', 'else', 'endif', 'foreach', 'endforeach', 'while', 'endwhile', 'function', 'endfunction', 'macro',
		'endmacro', 'block', 'endblock', 'return', 'break', 'continue', 'include', 'include_guard'],
	operators: ['and', 'or', 'not', 'command', 'policy', 'target', 'test', 'exists', 'is_directory', 'is_symlink', 'is_absolute',
		'matches', 'less', 'greater', 'equal', 'less_equal', 'greater_equal', 'strless', 'strgreater', 'strequal', 'version_less',
		'version_greater', 'version_equal', 'version_less_equal', 'version_greater_equal', 'in_list', 'defined', 'in', 'lists',
		'items', 'range'],
	constants: ['on', 'off', 'true', 'false', 'yes', 'no'],
	tokenizer: {
		root: [
			[/\s+/, ''],
			{ include: '@comments' },
			[/([a-z_]\w*)(\s*)(\()/, [{ cases: { '@control': 'keyword', '@default': 'predefined' } }, '',
				{ token: 'delimiter.parenthesis', next: '@arguments' }]],
			[/[^\s#(]+/, 'invalid'],
		],
		comments: [
			[/#\[(=*)\[/, 'comment', '@comment.$1'],
			[/#.*/, 'comment'],
		],
		comment: [
			[/[^\]]+/, 'comment'],
			[/\](=*)\]/, { cases: { '$1==$S2': { token: 'comment', next: '@pop' }, '@default': { token: 'comment', goBack: 1 } } }],
			[/\]/, 'comment'],
		],
		arguments: [
			[/\s+/, ''],
			[/\)/, 'delimiter.parenthesis', '@pop'],
			[/\(/, 'delimiter.parenthesis', '@arguments'],
			{ include: '@comments' },
			[/\[(=*)\[/, 'string', '@raw.$1'],
			[/"/, 'string', '@string'],
			{ include: '@references' },
			[/\d+(?:\.\d+)*(?![\w.\-\/])/, 'number'],
			[/[a-z_]\w*(?![\w.\-\/$])/, { cases: { '@operators': 'keyword.operator', '@constants': 'keyword.constant', '@default': '' } }],
			[/\\./, 'string.escape'],
			[/;/, 'delimiter'],
			[/[^\s()"#;$\\]+/, ''],
		],
		references: [
			[/\$(?:env|cache)?\{/, 'variable', '@reference'],
			[/\$</, 'delimiter.angle', '@generator'],
			[/@\w+@/, 'variable'],
			[/\$/, ''],
		],
		reference: [
			[/\}/, 'variable', '@pop'],
			[/\$(?:env|cache)?\{/, 'variable', '@reference'],
			[/[^$}]+/, 'variable'],
			[/\$/, 'variable'],
		],
		// `$<something:value>` is known after everything is configured.
		generator: [
			[/>/, 'delimiter.angle', '@pop'],
			[/[:,;]/, 'delimiter'],
			{ include: '@references' },
			[/[^$>:,;@]+/, 'predefined'],
			[/@/, 'predefined'],
		],
		raw: [
			[/[^\]]+/, 'string'],
			[/\](=*)\]/, { cases: { '$1==$S2': { token: 'string', next: '@pop' }, '@default': { token: 'string', goBack: 1 } } }],
			[/\]/, 'string'],
		],
		string: [
			[/"/, 'string', '@pop'],
			[/\\(?:.|$)/, 'string.escape'],
			[/\$(?:env|cache)?\{/, 'variable', '@reference'],
			[/[^"\\$]+/, 'string'],
			[/\$/, 'string'],
		],
	},
};
