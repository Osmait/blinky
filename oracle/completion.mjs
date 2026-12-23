// The proposals that are seen and their order, as `CompletionModel` of Monaco says it: in its tests, and in lists made by
// chance while somebody types. And which one is selected, by what was accepted before.
//
// Usage: node oracle/completion.mjs VSCODE OUTPUT [HOW_MANY [SEED]]
//
// With HOW_MANY, only so many lists made by chance. Each line is a list:
// - `items`: [label, filterText or null, sortText or null, insertText, kind, provider, flags, place, start, insert end,
//   replace end, distance]. Flags: 1 its list is incomplete, 2 it is selected before others.
// - `sort`: how they were put in order before: 0 top, 1 inline, 2 bottom, or null if they were not.
// - `column`, `graceful`, `weak`, `snippets`.
// - `steps`: [the line before the cursor, how much it grew, the items that are seen, their scores, the providers whose
//   lists are incomplete, and the providers of the last ones that were looked at, with how many each one has].
// - `picks`, in some: the mode, and steps of what was accepted, asked, saved and restored.
import fs from 'node:fs';
import { registerHooks } from 'node:module';
import path from 'node:path';
import './page.mjs';
import { monaco, random } from './lib.mjs';

const [vscode, output, howMany, firstSeed] = process.argv.slice(2);
const made = []; // The models of the tests of Monaco.
globalThis.__completion = original => class extends original {
	constructor(...args) { super(...args); this.__given = args; this.__steps = []; made.push(this); }
	get items() {
		const items = super.items, { leadingLineContent, characterCountDelta } = this.lineContext;
		const last = this.__steps.at(-1);
		if (!last || last[0] !== leadingLineContent || last[1] !== characterCountDelta) {
			this.__steps.push([leadingLineContent, characterCountDelta, ...answerOf(this, items, this.__given[0])]);
		}
		return items;
	}
	// Setters and getters go together.
	set lineContext(value) { super.lineContext = value; }
	get lineContext() { return super.lineContext; }
	getIncompleteProvider() {
		// A test asks only this, and what is seen has to be there too.
		if (this.__steps.length === 0) { void this.items; }
		return super.getIncompleteProvider();
	}
};
registerHooks({
	load(url, context, next) {
		const loaded = next(url, context);
		return url.endsWith('/suggest/browser/completionModel.js')
			? { ...loaded, source: `${loaded.source}\nCompletionModel = __completion(CompletionModel);\n` } : loaded;
	},
	resolve(name, context, next) {
		return name === 'assert' ? { url: 'node:assert', shortCircuit: true } : next(name, context);
	},
});

const { CompletionItem, getSuggestionComparator } = await monaco(vscode, 'contrib/suggest/browser/suggest.js');
const { CompletionModel } = await monaco(vscode, 'contrib/suggest/browser/completionModel.js');
const { LRUMemory, PrefixMemory, NoMemory } = await monaco(vscode, 'contrib/suggest/browser/suggestMemory.js');

const wordDistance = { distance: (_, completion) => completion.__distance ?? 0 };
const providers = [];
const numberOf = provider => providers.includes(provider) ? providers.indexOf(provider) : providers.push(provider) - 1;
function answerOf(model, items, given) {
	const { getIncompleteProvider: incomplete, getItemsByProvider: by } = Object.getPrototypeOf(CompletionModel.prototype);
	return [items.map(item => given.indexOf(item)), items.map(item => item.score[0]),
		[...incomplete.call(model)].map(numberOf).sort((a, b) => a - b),
		[...by.call(model)].map(([provider, list]) => [numberOf(provider), list.length]).sort((a, b) => a[0] - b[0])];
}
function itemOf(item) {
	const { completion, position, container, provider } = item;
	return [item.textLabel, completion.filterText ?? null, completion.sortText ?? null, completion.insertText ?? '', completion.kind,
		numberOf(provider), (container.incomplete ? 1 : 0) | (completion.preselect ? 2 : 0), position.column - 1,
		item.editStart.column - 1, item.editInsertEnd.column - 1, item.editReplaceEnd.column - 1, completion.__distance ?? 0];
}
const lines = [];

if (howMany === undefined) {
	const tests = [], before = [], after = [];
	globalThis.suite = (_, run) => run.call({ timeout() { } });
	globalThis.test = (name, run) => tests.push([name, run]);
	globalThis.setup = run => before.push(run);
	globalThis.teardown = run => after.push(run);
	globalThis.suite.skip = globalThis.test.skip = () => { };
	await import(path.resolve(vscode, 'out/vs/editor/contrib/suggest/test/browser/completionModel.test.js'));
	for (const [name, run] of tests) {
		made.length = 0;
		for (const one of before) { await one.call({}); }
		await run.call({ timeout() { } });
		for (const model of made) {
			const [items, column, , , options, snippets, fuzzy] = model.__given;
			if (model.__steps.length === 0) { continue; }
			lines.push(JSON.stringify({ test: name, items: items.map(itemOf), sort: null, column: column - 1, graceful: Boolean(options.filterGraceful),
				weak: Boolean(fuzzy?.firstMatchCanBeWeak), snippets, steps: model.__steps }));
		}
		for (const one of after) { try { one.call({}); } catch { /* What it looks for is not here. */ } }
	}
}

// ---------------------------------------------------------------------------------------- By chance

const starts = ['foo', 'Foo', 'get', 'set', 'Get', 'is', 'on', 'x', 'a', '_', '$', '', 'é', 'Σ', 'İ', 'mat-', 'std::'];
const ends = ['Bar', 'bar', 'Value', 'Element', 'ById', 'of', 'Index', 'a', 'b', '1', '2', '_id', '.log', '()', ' x', 'é', 'ΟΣ', '😀', '\uE001', ''];
const kinds = [0, 1, 4, 17, 18, 28, 28, 5];
const pick = (next, list) => list[next(list.length)];
const label = next => (pick(next, starts) + pick(next, ends) + (next(3) === 0 ? pick(next, ends) : '')) || 'x';
const flip = (next, text) => next(4) === 0 ? text.toUpperCase() : next(4) === 0 ? text.toLowerCase() : text;

function chance(seed, isBig) {
	const next = random(seed);
	const own = [{ _debugDisplayName: 'a' }, { _debugDisplayName: 'b' }, { _debugDisplayName: 'c' }].slice(0, 1 + next(3));
	providers.length = 0;
	const lists = own.map(() => ({ suggestions: [], incomplete: next(4) === 0 }));
	const blanks = pick(next, ['', '', '  ', '\t']);
	// A few letters of something like a label, in order.
	const some = Array.from({ length: 1 + next(8) }, () => label(next));
	const letters = [...pick(next, some)].filter((_, index) => index === 0 || next(3) !== 0);
	const typed = flip(next, letters.slice(0, 1 + next(5)).join('')) + (next(8) === 0 ? pick(next, [' ', '.', '-']) + label(next) : '');
	const line = blanks + pick(next, ['', '', 'x.', 'a b ', 'é😀 ']) + typed;
	// Where it was asked, and how many of the letters were there.
	const asked = Math.max(0, line.length - next(typed.length + 1));
	const many = isBig || next(400) === 0 ? 1995 + next(12) : 1 + next(next(4) === 0 ? 120 : 12);
	const items = [];
	for (let index = 0; index < many; index++) {
		const which = next(own.length), text = next(3) === 0 ? label(next) : pick(next, some) + (next(3) === 0 ? pick(next, ends) : '');
		// A list that was asked before keeps the place where it was.
		const place = next(8) === 0 ? Math.max(0, asked - next(3)) : asked;
		let start = Math.max(0, next(6) === 0 ? place - next(place + 2) : asked - (asked - line.length + typed.length));
		// Here half a letter is the whole letter, so no range starts there.
		if (!line.slice(0, start).isWellFormed()) { start--; }
		const end = next(5) === 0 ? place + next(4) : place;
		const range = (from, to) => ({ startLineNumber: 1, startColumn: from + 1, endLineNumber: 1, endColumn: to + 1 });
		const insert = range(start, Math.max(start, place)), replace = range(start, Math.max(start, end));
		const completion = {
			label: text, kind: pick(next, kinds), insertText: next(4) === 0 ? label(next) : text,
			range: next(3) === 0 ? { insert, replace } : insert,
			filterText: next(4) === 0 ? flip(next, next(2) === 0 ? text : label(next)) : undefined,
			sortText: next(2) === 0 ? pick(next, ['a', 'A', 'b', '11', 'ÉE', '😀', '\uE001', 'aaaaaaaaaa1', 'aaaaaaaaaa2']) : undefined,
			preselect: next(10) === 0 || undefined, __distance: next(3) === 0 ? next(5) : next(8) === 0 ? 2 << 20 : 0,
		};
		if (!completion.sortText) { completion.sortText = completion.label; }
		items.push(new CompletionItem({ lineNumber: 1, column: place + 1 }, completion, lists[which], own[which]));
	}
	for (const provider of own) { numberOf(provider); }
	const sort = next(3), snippets = ['top', 'inline', 'bottom'][sort];
	const options = { filterGraceful: next(3) !== 0 }, weak = next(3) !== 0;
	const sorted = [...items].sort(getSuggestionComparator(sort));
	let at = asked + next(line.length - asked + 1), text = line.slice(0, at);
	if (!text.isWellFormed()) { return; }
	const context = () => ({ leadingLineContent: text, characterCountDelta: text.length - asked });
	const model = new CompletionModel(sorted, asked + 1, context(), wordDistance, options, snippets, { firstMatchCanBeWeak: weak, boostFullMatch: true });
	const steps = [];
	for (let left = 1 + next(7); left > 0; left--) {
		steps.push([text, text.length - asked, ...answerOf(model, model.items, items)]);
		const how = model.items.length === 0 ? 6 : next(8);
		if (how < 5) { text += at < line.length ? line[at++] : pick(next, ['a', 'B', ' ', 'o', '1', 'é', 'e', 'a', 'd', 'l']); }
		else if (how === 5) { text += 'ar'; }
		else if (text.length > asked) { text = text.slice(0, -1); at = Math.min(at, text.length); }
		if (!text.isWellFormed()) { break; }
		// Nobody looks at every step.
		model.lineContext = context();
		if (next(8) === 0 && model.items.length > 0) { model.lineContext = { ...context(), characterCountDelta: model.lineContext.characterCountDelta }; }
	}
	const { leadingLineContent, characterCountDelta } = model.lineContext;
	steps.push([leadingLineContent, characterCountDelta, ...answerOf(model, model.items, items)]);
	made.length = 0;
	const list = { items: items.map(itemOf), sort, column: asked, graceful: options.filterGraceful, weak, snippets, steps };
	if (isBig || next(3) === 0) { list.picks = picks(next, model, items, isBig); }
	lines.push(JSON.stringify(list));
}

// What was accepted, and then which one is selected. The text around the cursor is another one each time.
function picks(next, model, items, isBig) {
	const mode = isBig ? 1 : next(3), memories = [NoMemory, LRUMemory, PrefixMemory];
	let memory = new memories[mode]();
	const texts = ['foo', 'f', 'fo', 'getValue(', '    bar ', 'x.', 'a b', '', 'longer than ten letters', 'longer than ten ', '\u3000'];
	const steps = [];
	// More than the 300 that the one of the last ones keeps.
	for (let left = isBig ? 900 : 2 + next(12); left > 0; left--) {
		const language = pick(next, ['a', 'a', 'a/b', 'c']), text = pick(next, texts), at = next(4) === 0 ? next(text.length + 1) : text.length;
		const word = /[a-zA-Z]*$/.exec(text.slice(0, at))[0];
		const fake = { getLanguageId: () => language, getLineContent: () => text, getWordUntilPosition: () => ({ word }) };
		const place = { lineNumber: 1, column: at + 1 };
		const how = isBig && next(20) > 0 ? 0 : next(8);
		if (how < 3) {
			const item = !isBig && model.items.length > 0 && next(3) !== 0 ? pick(next, model.items) : pick(next, items);
			memory.memorize(fake, place, item);
			steps.push([0, language, word, items.indexOf(item)]);
		} else if (how < 7) {
			steps.push([1, language, text, at, word, memory.select(fake, place, model.items)]);
		} else if (mode > 0) {
			// Two of the saved ones may be the same place of the list, so the order is seen too.
			const saved = JSON.parse(JSON.stringify(memory));
			memory = new memories[mode]();
			steps.push([2, saved.map(([key, value]) => [key, value.type, value.insertText])]);
			memory.fromJSON(saved);
		}
	}
	return { mode, steps };
}

const count = Number(howMany ?? 700), seed = Number(firstSeed ?? 1);
for (let index = 0; index < count; index++) { chance(seed * 1000003 + index, index === 1); }
fs.writeFileSync(output, lines.join('\n') + '\n');
console.log(`${lines.length} lists`);
