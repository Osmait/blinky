// Runs the tests of Monaco about text, and saves what each one does from the outside: every call, its answer, what the
// listeners heard, and the state after it. `text.mjs` turns that into steps for C.
//
// Usage: node oracle/record.mjs VSCODE OUTPUT
//
// VSCODE is a compiled copy at the commit of PLAN.md. Nothing in it changes: the hooks are added while it loads.
import fs from 'node:fs';
import { createRequire, registerHooks } from 'node:module';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [vscode, output] = process.argv.slice(2).map(x => path.resolve(x));
const out = path.join(vscode, 'out/vs/editor');
const suites = ['pieceTreeTextBuffer/pieceTreeTextBuffer', 'linesTextBuffer/linesTextBuffer', 'linesTextBuffer/linesTextBufferBuilder',
	'editableTextModel', 'editableTextModelAuto', 'model', 'modelEditOperation', 'textChange', 'textModel', 'textModelSearch'];

// --------------------------------------------------------------------------------------------- Objects

const classes = {};       // name -> class
let objects, ids, seen, listeners, ears, events, trace, last;
let isOn = false, depth = 0;

const reset = () => {
	objects = []; ids = new Map(); seen = new Map(); listeners = 0; ears = new Map(); events = []; last = {};
	trace = { steps: [], reasons: new Set() };
};
const adopt = object => { ids.set(object, objects.push(object) - 1); return objects.length - 1; };
const isAlive = object => Object.values(classes).some(c => c.stateful && object instanceof c.target);
// What happens inside of Monaco is not a step.
const quiet = run => { depth++; try { return run(); } finally { depth--; } };

class NotData extends Error { }

const values = { // Classes that are only data. They travel as a list.
	Position: o => [o.lineNumber, o.column],
	Range: o => [o.startLineNumber, o.startColumn, o.endLineNumber, o.endColumn],
	SearchParams: o => [o.searchString, o.isRegex, o.matchCase, o.wordSeparators],
	TextChange: o => [o.oldPosition, o.oldText, o.newPosition, o.newText],
};

// `place` is the way to an answer, so that a later step may say that it uses a part of it. Without it, this goes in.
function encode(value, place, above = []) {
	if (value === undefined) { return { undefined: 1 }; }
	if (value === null || typeof value === 'string' || typeof value === 'boolean') { return value; }
	if (typeof value === 'number') { return Number.isFinite(value) ? value : { number: String(value) }; }
	if (typeof value === 'function') {
		if (place) { return { function: 1 }; }
		throw new NotData('a function as an argument');
	}
	if (ids.has(value)) { return { o: ids.get(value) }; }
	if (place && isAlive(value)) { return { new: adopt(value) }; }
	if (ArrayBuffer.isView(value)) { return { array: value.constructor.name, a: Array.from(value) }; }
	if (value instanceof RegExp) { return { regex: [value.source, value.flags] }; }
	const name = value.constructor?.name?.replace(/^_/, '');
	if (values[name] && classes[name]) { return { v: name, a: values[name](value).map(x => encode(x, undefined, above)) }; }
	if (!place && seen.has(value)) { return { answer: seen.get(value) }; }
	if (above.includes(value)) { return { above: above.length - above.indexOf(value) }; }
	if (above.length > 12) { return { deep: 1 }; }
	if (place?.length && !seen.has(value)) { seen.set(value, place); }
	const inside = key => encode(value[key], place && [...place, key], [...above, value]);
	if (Array.isArray(value)) { return value.map((_, index) => inside(index)); }
	if (place && typeof value.dispose === 'function') { return { new: adopt(value) }; }
	if (name === 'TextModelEditSource') { return { source: 1 }; }
	if (!place && ![Object.prototype, null].includes(Object.getPrototypeOf(value))) {
		const heard = encodeEars(value);
		if (heard) { return heard; }
		throw new NotData(`an instance of ${name || 'an unknown class'}`);
	}
	const keys = place ? Object.keys(value).sort() : Object.keys(value);
	return { plain: Object.fromEntries(keys.map(key => [key, inside(key)])) };
}

let hearing = 0;
const listen = (id, inner) => function (...args) {
	events.push([id, args.map(x => encode(x, []))]);
	hearing++;
	try { return inner.apply(this, args); } finally { hearing--; }
};

// An object that a test gives only to hear what happens, as a view that is not one.
function encodeEars(object) {
	if (ears.has(object)) { return ears.get(object); }
	const names = Object.getOwnPropertyNames(Object.getPrototypeOf(object)).concat(Object.keys(object))
		.filter(key => key !== 'constructor' && typeof object[key] === 'function');
	if (names.length === 0 || names.some(key => !/^(on|emit|handle)[A-Z]/.test(key))) { return undefined; }
	const data = { ears: {} };
	for (const key of names) {
		data.ears[key] = listeners++;
		object[key] = listen(data.ears[key], object[key]);
	}
	ears.set(object, data);
	return data;
}

// ----------------------------------------------------------------------------------------------- Steps

const stateOf = {
	TextModel: model => model.isDisposed() ? { disposed: true } : {
		text: model.getValue(), eol: model.getEOL(), version: model.getVersionId(),
		alternative: model.getAlternativeVersionId(), undo: model.canUndo(), redo: model.canRedo(),
	},
	PieceTreeBase: tree => ({ text: tree.getLinesRawContent(), lines: tree.getLineCount(), eol: tree.getEOL() }),
};

// Only what changed.
function stateChanged() {
	const changed = {};
	objects.forEach((object, id) => {
		const name = Object.keys(stateOf).find(n => object instanceof classes[n].target);
		const state = name && JSON.stringify(stateOf[name](object));
		if (!name || last[id] === state) { return; }
		last[id] = state;
		changed[id] = JSON.parse(state);
	});
	return changed;
}

function step(what, args, run) {
	if (!isOn || depth > 0) { return run(args); }
	const at = trace.steps.length;
	const entry = { ...what };
	trace.steps.push(entry);
	let passed = args;
	quiet(() => {
		passed = args.map(arg => typeof arg === 'function' && /^on[A-Z]/.test(what.call ?? '') ? listen(listeners++, arg) : arg);
		entry.args = args.map((arg, index) => {
			if (passed[index] !== arg) { return { listener: 1 }; }
			try { return encode(arg); } catch (error) {
				if (!(error instanceof NotData)) { throw error; }
				trace.reasons.add(error.message);
				return { lost: error.message };
			}
		});
	});
	events = [];
	let answer, failure;
	try { answer = quiet(() => run(passed)); } catch (error) { failure = error; }
	quiet(() => {
		if (failure) { entry.throws = String(failure.message ?? failure); } else { entry.answer = encode(answer, [at]); }
		if (events.length) { entry.events = events; }
		const state = stateChanged();
		if (Object.keys(state).length) { entry.state = state; }
	});
	if (failure) { throw failure; }
	return answer;
}

function hookMethods(name, holder, what) {
	for (const key of Object.getOwnPropertyNames(holder)) {
		const { value, writable } = Object.getOwnPropertyDescriptor(holder, key);
		if (key === 'constructor' || typeof value !== 'function' || !writable || /^class\b/.test(Function.prototype.toString.call(value))) { continue; }
		holder[key] = function (...args) {
			if (isOn && hearing > 0 && key === 'applyEdits') { trace.reasons.add('a change while another one is being told'); }
			if (!isOn || depth > 0) { return value.apply(this, args); }
			const entry = what(this, key);
			if (!entry) {
				trace.reasons.add(`${name}.${key} on an object from outside the test`);
				return quiet(() => value.apply(this, args));
			}
			return step(entry, args, a => value.apply(this, a));
		};
	}
}

// `count` is how many arguments of the constructor are data. The rest are services.
globalThis.__recorder = {
	class(name, target, { methods = true, statics = false, stateful = false, count = 0 } = {}) {
		if (methods) { hookMethods(name, target.prototype, (self, call) => ids.has(self) && { on: { o: ids.get(self) }, call }); }
		if (statics) { hookMethods(name, target, (_, call) => ({ static: name, call })); }
		classes[name] = { target, stateful };
		if (!stateful) { return target; }
		return classes[name].target = new Proxy(target, {
			construct: (inner, args, newTarget) =>
				step({ make: name }, isOn && depth === 0 ? args.slice(0, count) : args, () => Reflect.construct(inner, args, newTarget)),
		});
	},
	function: (name, original) => function (...args) { return step({ function: name }, args, a => original.apply(this, a)); },
	language(target, key, name) {
		const original = target.prototype[key];
		target.prototype[key] = function (...args) { return step({ language: name }, args, a => original.apply(this, a)); };
	},
};

// ----------------------------------------------------------------------------------------------- Hooks

const hooked = (name, options = {}) => `${name} = __recorder.class('${name}', ${name}, ${JSON.stringify(options)});`;
const hookedFunction = name => `${name} = __recorder.function('${name}', ${name});`;
const pieceTree = 'common/model/pieceTreeTextBuffer/';
const added = {
	'common/core/position.js': hooked('Position', { methods: false }),
	'common/core/range.js': hooked('Range', { methods: false }),
	'common/core/textChange.js': hooked('TextChange', { methods: false, statics: true }) + hookedFunction('compressConsecutiveTextChanges'),
	'common/model/textModel.js': hooked('TextModel', { stateful: true, count: 4 }) + hookedFunction('createTextBufferFactory') + hookedFunction('createTextBuffer'),
	[`${pieceTree}pieceTreeBase.js`]: hooked('PieceTreeBase', { stateful: true, count: 3 }),
	[`${pieceTree}pieceTreeTextBuffer.js`]: hooked('PieceTreeTextBuffer', { stateful: true, count: 7, statics: true }),
	[`${pieceTree}pieceTreeTextBufferBuilder.js`]: hooked('PieceTreeTextBufferFactory', { stateful: true, count: 9 }) + hooked('PieceTreeTextBufferBuilder', { stateful: true }),
	'common/model/textModelSearch.js': hooked('SearchParams') + hooked('TextModelSearch', { statics: true }) + hookedFunction('isMultilineRegexSource'),
	'common/services/languageService.js': `__recorder.language(LanguageService, 'registerLanguage', 'register');`,
	'common/languages/languageConfigurationRegistry.js': `__recorder.language(LanguageConfigurationService, 'register', 'configure');`,
	'test/common/modes/testLanguageConfigurationService.js': `__recorder.language(TestLanguageConfigurationService, 'register', 'configure');`,
};
const addedByUrl = new Map(Object.entries(added).map(([file, code]) => [pathToFileURL(path.join(out, file)).href, code]));
const loaded = new Set();
registerHooks({
	load(url, context, next) {
		const result = next(url, context);
		const code = addedByUrl.get(url);
		if (!code) { return result; }
		loaded.add(url);
		return { ...result, source: `${result.source}\n;${code}\n` };
	},
});

// ------------------------------------------------------------------------------------------------- Run

const Mocha = createRequire(path.join(vscode, 'package.json'))('mocha');
const mocha = new Mocha({ ui: 'tdd', reporter: 'dot', timeout: 60000 });
mocha.suite.emit('pre-require', globalThis, undefined, mocha);
const lines = [];
setup(() => { reset(); isOn = true; });
teardown(function () {
	isOn = false;
	const { steps, reasons } = trace;
	if (this.currentTest.state !== 'passed') { reasons.add('the test itself did not pass'); }
	if (steps.length === 0) { reasons.add('nothing was recorded'); }
	let suite = this.currentTest.parent;
	while (!suite.parent.root) { suite = suite.parent; }
	const title = this.currentTest.fullTitle();
	lines.push({ file: suite.oracleFile, title, reasons: [...reasons], steps });
});
for (const name of suites) {
	const before = mocha.suite.suites.length;
	await import(pathToFileURL(path.join(out, 'test/common/model', `${name}.test.js`)).href);
	for (const suite of mocha.suite.suites.slice(before)) { suite.oracleFile = `${name}.test`; }
}
const missing = [...addedByUrl.keys()].filter(url => !loaded.has(url));
if (missing.length > 0) { throw new Error(`Monaco did not load ${missing}`); }
const failures = await new Promise(resolve => mocha.run(resolve));
fs.writeFileSync(output, lines.map(line => JSON.stringify(line)).join('\n') + '\n');
console.log(`${lines.length} tests, ${lines.filter(x => x.reasons.length > 0).length} not recorded, ${failures} failed`);
process.exit(failures > 0 ? 1 : 0);
