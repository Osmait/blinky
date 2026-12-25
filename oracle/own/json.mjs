// JSON. Monaco has no grammar for it, but a scanner of its own. This one gives the same colours.
export const about = {
	id: 'json', aliases: ['JSON', 'json', 'jsonc'], mimetypes: ['application/json'],
	extensions: ['.json', '.jsonc', '.bowerrc', '.jshintrc', '.jscsrc', '.eslintrc', '.babelrc', '.har'],
};

// The one of `jsonMode.js`.
export const conf = {
	wordPattern: /(-?\d*\.\d\w*)|([^\[\{\]\}\:\"\,\s]+)/g,
	comments: { lineComment: '//', blockComment: ['/*', '*/'] },
	brackets: [['{', '}'], ['[', ']']],
	autoClosingPairs: [
		{ open: '{', close: '}', notIn: ['string'] },
		{ open: '[', close: ']', notIn: ['string'] },
		{ open: '"', close: '"', notIn: ['string'] },
	],
};

const word = { cases: { 'true|false|null': 'keyword', '@default': '' } };
const wordOfValue = { cases: { 'true|false|null': { token: 'keyword', next: '@pop' }, '@default': '' } };

export const language = {
	defaultToken: '',
	tokenPostfix: '.json',
	inside: /[^"\\]*(?:\\[^][^"\\]*)*/,
	number: /-?(?:0|[1-9]\d*)(?:\.(?!\d)|(?:\.\d+)?(?:[eE][+-]?\d*)?)/,
	word: /[^ \t{}\[\]":,\/\-\d][^ \t{}\[\]":,\/]*/,
	tokenizer: {
		// Outside of everything. Monaco takes what is there as if it was inside of an object.
		root: [
			[/\}/, 'delimiter.bracket'],
			[/\]/, 'delimiter.array'],
			{ include: '@keys' },
			{ include: '@common' },
		],
		object: [
			[/\}/, 'delimiter.bracket', '@pop'],
			[/\]/, 'delimiter.array', '@pop'],
			{ include: '@keys' },
			{ include: '@common' },
		],
		array: [
			[/\}/, 'delimiter.bracket', '@pop'],
			[/\]/, 'delimiter.array', '@pop'],
			[/"@inside"/, 'string.value'],
			[/"@inside\\?$/, 'string.value', '@string_value'],
			[/:/, 'delimiter.colon'],
			{ include: '@common' },
		],
		// After a colon.
		value: [
			[/[,}\]]/, '@rematch', '@pop'],
			[/:/, 'delimiter.colon'],
			[/\{/, { token: 'delimiter.bracket', switchTo: '@object' }],
			[/\[/, { token: 'delimiter.array', switchTo: '@array' }],
			[/"@inside"/, 'string.value', '@pop'],
			// In Monaco the next line has forgotten that this was a value.
			[/"@inside\\?$/, { token: 'string.value', switchTo: '@string_key' }],
			[/@number/, 'number', '@pop'],
			[/@word/, wordOfValue],
			{ include: '@rest' },
		],
		keys: [
			[/"@inside"/, 'string.key'],
			[/"@inside\\?$/, 'string.key', '@string_key'],
			[/:/, 'delimiter.colon', '@value'],
		],
		common: [
			[/\{/, 'delimiter.bracket', '@object'],
			[/\[/, 'delimiter.array', '@array'],
			[/,/, 'delimiter.comma'],
			[/@number/, 'number'],
			[/@word/, word],
			{ include: '@rest' },
		],
		rest: [
			[/[ \t]+/, ''],
			[/\/\/[^]*/, 'comment.line'],
			[/\/\*[^]*?\*\//, 'comment.block'],
			[/\/\*[^]*/, 'comment.block', '@comment'],
			[/[\/\-]/, ''],
		],
		// A string may go on in the next line, which is a mistake, but Monaco colours it.
		string_key: [
			[/@inside"/, 'string.key', '@pop'],
			[/@inside\\?$/, 'string.key'],
		],
		string_value: [
			[/@inside"/, 'string.value', '@pop'],
			[/@inside\\?$/, 'string.value'],
		],
		comment: [
			[/[^]*?\*\//, 'comment.block', '@pop'],
			[/[^]+/, 'comment.block'],
		],
	},
};
