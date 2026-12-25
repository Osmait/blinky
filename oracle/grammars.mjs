// Loads the grammars of monaco-editor without its editor.
import fs from 'node:fs';
import { registerHooks } from 'node:module';
import path from 'node:path';
import { pathToFileURL } from 'node:url';
import { mend } from './own/mends.mjs';

const stub = `data:text/javascript,${encodeURIComponent(`export const languages = { IndentAction: { None: 0, Indent: 1, IndentOutdent: 2, Outdent: 3 } };
	export const editor = {}; export const Uri = {}; export const typescript = {};`)}`;
registerHooks({
	resolve: (specifier, context, next) => /editor\.api2?\.js$/.test(specifier) ? { url: stub, shortCircuit: true } : next(specifier, context),
	// The package does not say that its files are modules.
	load: (url, context, next) => url.includes('/definitions/')
		? { format: 'module', source: fs.readFileSync(new URL(url), 'utf8'), shortCircuit: true } : next(url, context),
});

// The languages of a `register.js`: their id, their other names, their types and files, and which grammar they have. One
// grammar may be of two languages, as the one of C and C++.
function registered(file) {
	const text = fs.readFileSync(file, 'utf8');
	return [...text.matchAll(/registerLanguage\((\{[\s\S]*?\n\})\)/g)].map(([, body]) => ({
		about: new Function(`return ${body.replace(/loader:[\s\S]*?\n\}/, '}')}`)(),
		key: body.match(/\.then\(\(m\) => m\.(\w+)\)/)?.[1],
	}));
}

// DEFINITIONS is the folder `esm/vs/languages/definitions` of monaco-editor.
export async function grammarsLoad(definitions) {
	const grammars = [];
	for (const folder of fs.readdirSync(definitions).sort()) {
		const file = path.join(definitions, folder, `${folder}.js`);
		if (!fs.existsSync(file)) { continue; }
		const module = await import(pathToFileURL(path.resolve(file)).href);
		for (const { about, key } of registered(path.join(definitions, folder, 'register.js'))) {
			const { language, conf } = key ? module[key] : module;
			grammars.push(mend({ name: about.id, language, conf, about }));
		}
	}
	// The ones that Monaco does not have, after all of its own.
	for (const name of ['cmake', 'json', 'make', 'plaintext', 'toml', 'zig']) {
		const { about, conf, language } = await import(`./own/${name}.mjs`);
		grammars.push({ name: about.id, language, conf, about, isOwn: true });
	}
	return grammars;
}

// The scanner that Monaco has for JSON, as a tokenizer. JSON_FOLDER has `vs` and `external` of monaco-editor. Two tokens in
// a row with the same colour are one, as in Monarch.
export async function jsonLoad(folder) {
	const file = path.resolve(folder, 'vs/languages/features/json/tokenization.js');
	const { createTokenizationSupport } = await import(pathToFileURL(file).href);
	const support = createTokenizationSupport(true);
	return {
		getInitialState: () => support.getInitialState(),
		tokenize(line, hasNewline, state) {
			const { tokens, endState } = support.tokenize(line, state);
			const joined = line === '' ? [] : tokens.filter((x, index) => index === 0 || tokens[index - 1].scopes !== x.scopes);
			return { tokens: joined.map(x => ({ offset: x.startIndex, type: x.scopes, language: 'json' })), endState };
		},
	};
}
