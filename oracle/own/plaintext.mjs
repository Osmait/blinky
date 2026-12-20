// Text without colours. VS Code has this language always, with these rules, in `languageConfigurationRegistry.ts`.
export const about = { id: 'plaintext', aliases: ['Plain Text', 'text'], mimetypes: ['text/plain'], extensions: ['.txt'] };

export const conf = {
	brackets: [['(', ')'], ['[', ']'], ['{', '}']],
	surroundingPairs: [
		{ open: '{', close: '}' },
		{ open: '[', close: ']' },
		{ open: '(', close: ')' },
		{ open: '<', close: '>' },
		{ open: '"', close: '"' },
		{ open: '\'', close: '\'' },
		{ open: '`', close: '`' },
	],
	colorizedBracketPairs: [],
	folding: { offSide: true },
};

export const language = { defaultToken: '', tokenPostfix: '', tokenizer: { root: [[/[^]+/, '']] } };
