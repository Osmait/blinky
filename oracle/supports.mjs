// What the tests of VS Code about Enter and about pairs ask and expect, each one with its own small language.
//
// Usage: node oracle/supports.mjs VSCODE OUTPUT
//
// Each line is a language already converted, so the C tests can load it, with the answers as in `rules.mjs`.
import fs from 'node:fs';
import { registerHooks } from 'node:module';
import { convert } from './convert.mjs';
import { monaco } from './lib.mjs';

const [vscode, output] = process.argv.slice(2);
const made = [];

// Each support says what it was made with, before it adds anything.
globalThis.supportMade = (support, conf) => made.push({ support, conf: { ...conf }, enters: [] });
registerHooks({
	load(url, context, next) {
		const loaded = next(url, context);
		if (!/\/supports\/(onEnter|characterPair)\.js$/.test(url)) { return loaded; }
		return { ...loaded, source: String(loaded.source).replace(/constructor\((opts|config)\) \{/, '$&\n globalThis.supportMade(this, $1);') };
	},
});
const { CharacterPairSupport } = await monaco(vscode, 'common/languages/supports/characterPair.js');
const { OnEnterSupport } = await monaco(vscode, 'common/languages/supports/onEnter.js');
const { onEnter } = OnEnterSupport.prototype;
OnEnterSupport.prototype.onEnter = function (level, ...around) {
	const enter = onEnter.call(this, level, ...around);
	made.find(x => x.support === this).enters.push([...around, level, enter ? enter.indentAction : -1, enter?.appendText ?? '', enter?.removeText ?? 0]);
	return enter;
};

const out = [];
let title;
globalThis.suite = (name, body) => body();
globalThis.setup = globalThis.teardown = globalThis.suiteSetup = globalThis.suiteTeardown = () => { };
globalThis.test = (name, body) => {
	title = name;
	made.length = 0;
	body();
	for (const { conf, enters } of [...made]) {
		// The pairs of a language with this configuration, made in the order of `ResolvedLanguageConfiguration`: the
		// support for Enter may add the usual brackets first.
		const resolved = { ...conf };
		if (resolved.brackets || resolved.indentationRules || resolved.onEnterRules) { new OnEnterSupport(resolved); }
		const pairs = new CharacterPairSupport(resolved);
		const { numbers, text } = convert({ name: 'test', language: { tokenizer: { root: [] } }, conf });
		out.push({
			title, grammar: { numbers, text: text.toString() }, comments: ['', '', ''],
			closing: pairs.getAutoClosingPairs().map(x => [x.open, x.close, ['String', 'Comment', 'RegEx']
				.reduce((sum, each, index) => sum | (x[`_in${each}`] === false ? 1 << index : 0), 0)]),
			surrounding: pairs.getSurroundingPairs().map(x => [x.open, x.close, 0]), words: [], indents: [], enters,
		});
	}
};
await monaco(vscode, 'test/common/modes/supports/onEnter.test.js');
await monaco(vscode, 'test/common/modes/supports/characterPair.test.js');
fs.writeFileSync(output, out.map(x => JSON.stringify(x)).join('\n') + '\n');
console.log(`${out.length} languages, ${out.reduce((sum, x) => sum + x.enters.length, 0)} times Enter`);
