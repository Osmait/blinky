// Loads the grammars of monaco-editor without its editor.
import fs from 'node:fs';
import { registerHooks } from 'node:module';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const stub = `data:text/javascript,${encodeURIComponent(`export const languages = { IndentAction: { None: 0, Indent: 1, IndentOutdent: 2, Outdent: 3 } };
	export const editor = {}; export const Uri = {}; export const typescript = {};`)}`;
registerHooks({
	resolve: (specifier, context, next) => /editor\.api2?\.js$/.test(specifier) ? { url: stub, shortCircuit: true } : next(specifier, context),
	// The package does not say that its files are modules.
	load: (url, context, next) => url.includes('/definitions/')
		? { format: 'module', source: fs.readFileSync(new URL(url), 'utf8'), shortCircuit: true } : next(url, context),
});

// What a language is called, as `register.js` says it: its id, its other names and its types.
function aboutOf(file) {
	const text = fs.readFileSync(file, 'utf8');
	return [...text.matchAll(/registerLanguage\((\{[\s\S]*?\n\})\)/g)]
		.map(([, body]) => new Function(`return ${body.replace(/loader:[\s\S]*?\n\}/, '}')}`)());
}

// DEFINITIONS is the folder `esm/vs/languages/definitions` of monaco-editor.
export async function grammarsLoad(definitions) {
	const grammars = [];
	for (const folder of fs.readdirSync(definitions).sort()) {
		const file = path.join(definitions, folder, `${folder}.js`);
		if (!fs.existsSync(file)) { continue; }
		const module = await import(pathToFileURL(path.resolve(file)).href);
		const about = aboutOf(path.join(definitions, folder, 'register.js'));
		const add = (name, language, conf) => grammars.push({ name, language, conf, about: about.find(x => x.id === name) });
		const found = Object.entries(module).filter(([, value]) => value?.tokenizer);
		for (const [key, language] of found) { add(found.length > 1 ? `${folder}.${key}` : folder, language, module.conf); }
		if (found.length > 0) { continue; }
		for (const [key, value] of Object.entries(module)) {
			if (value?.language?.tokenizer) { add(`${folder}.${key}`, value.language, value.conf); }
		}
	}
	return grammars;
}
