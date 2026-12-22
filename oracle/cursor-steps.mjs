// Turns what `cursor.mjs` recorded into steps that the C tests can play.
//
// Usage: node oracle/cursor-steps.mjs OUTPUT LANGUAGES RECORDED...
//
// The languages that the tests make are written once in LANGUAGES, one on each line, and a step names the line from
// zero: many tests make the same one.
//
// Every step is an array: its name, the model or editor, and what went in. After it come the steps that say what is
// there now, only when it changed: `text`, as what is different from before; `cursors`, every selection; and `tokens`,
// the colours of each line when the language has its own, as Monaco keeps them without colouring more. Before a step
// come what it asked: `inserted`, the kind of a letter inserted, and `line_tokens`, a line that it read before changing
// the text, which it may have coloured itself, `far`, a line that it would not colour, as `isCheapToTokenize`, and
// `complete`, whether the last line was right. After it, `reveals` is what it asked the view to show: without the rows
// around it, where to leave it, also sideways, whether they are the selections of some cursors, and the places. Lines and
// columns count from one, and columns are units of UTF-16, as in Monaco. What the core does not have yet is a `skip` with its name, so that it can be counted.
import fs from 'node:fs';
import { convert } from './convert.mjs';
import { difference } from './lib.mjs';
import { conf as plaintextConf } from './own/plaintext.mjs';

const [output, languagesOutput, ...inputs] = process.argv.slice(2);
const languages = new Map(); // From its JSON to its line.

// ---------------------------------------------------------------------------------------------- Values

const selection = value => value?.Selection ?? (value?.Range ? [value.Range[0], value.Range[1], value.Range[2], value.Range[3]] : undefined);
const place = value => value?.Position ?? (value?.lineNumber !== undefined ? [value.lineNumber, value.column] : undefined);

// A value of the recorder, back as plain JSON: places and ranges as lists, and what has no meaning here as null.
function plain(value) {
	if (Array.isArray(value)) { return value.map(plain); }
	if (value === null || typeof value !== 'object') { return value; }
	if (value.undefined) { return null; }
	if (value.Position) { return value.Position; }
	if (value.Range) { return value.Range; }
	if (value.Selection) { return value.Selection; }
	if (value.regex) { return new RegExp(value.regex[0], value.regex[1]); }
	return Object.fromEntries(Object.entries(value).map(([key, inner]) => [key, plain(inner)]));
}

// The rules of a language that a test gives, in the form of `grammars/`.
function language(name, conf) {
	const { numbers, text } = convert({ name, language: { tokenizer: { root: [] } }, conf: plain(conf) });
	const made = JSON.stringify({ name, numbers, text: text.toString() });
	if (!languages.has(made)) { languages.set(made, languages.size); }
	return languages.get(made);
}

const edit = value => {
	const one = plain(value);
	return [...one.range, one.text ?? '', one.forceMoveMarkers === true];
};

// --------------------------------------------------------------------------------------------- Steps

// What a call does, as a step. `undefined` is one that this phase does not play.
const calls = {
	setSelections: (s, on) => ['select', on, s.args[s.args.length - 1].map(selection)],
	// `Cursor.restoreState`: each state is a selection; a missing line or column is 1, and a missing start is the position.
	restoreCursorState: (s, on) => ['select', on, s.args[0].map(state => {
		const line = state.position?.lineNumber || 1, column = state.position?.column || 1;
		return [state.selectionStart?.lineNumber || line, state.selectionStart?.column || column, line, column];
	})],
	setSelection: (s, on) => ['select', on, [selection(s.args[0])]],
	setPosition: (s, on) => ['select', on, [[...place(s.args[0]), ...place(s.args[0])]]],
	type: (s, on) => ['type', on, s.args[0], s.args[1] === 'keyboard'],
	compositionType: (s, on) => ['compose', on, s.args[0], s.args[1], s.args[2], s.args[3]],
	startComposition: (s, on) => ['composing', on, true],
	// It runs the interceptors only from the keyboard.
	endComposition: (s, on) => ['composing', on, false, s.args[0] === 'keyboard'],
	// The last field says whether `onDidPaste` fires: only `_paste` of the editor from the keyboard.
	paste: (s, on) => ['paste', on, s.args[0], s.args[1] === true, plain(s.args[2]) ?? null, s.args[4] === true, false],
	cut: (s, on) => ['cut', on],
	trigger(s, on) {
		const [source, what, payload] = plain(s.args);
		if (what === 'type') { return ['type', on, payload.text, source === 'keyboard']; }
		if (what === 'paste') {
			return ['paste', on, payload.text, payload.pasteOnNewLine === true, payload.multicursorText ?? null, payload.isBlock === true,
				source === 'keyboard'];
		}
		if (what === 'cut') { return ['cut', on]; }
		// A command of the editor by its id, as `trigger` runs it.
		if (typeof what === 'string' && !what.includes('.')) { return ['command', on, what, payload ?? null]; }
		return undefined;
	},
	executeEdits: (s, on) => s.args.length === 2 || s.args[2] === null || Array.isArray(plain(s.args[2]))
		? ['edits', on, s.args[1].map(edit), s.args[2] ? plain(s.args[2]) : null] : undefined,
	applyEdits: (s, on) => s.args.length === 1 ? ['model_edits', on, s.args[0].map(edit)] : undefined,
	undo: (s, on) => ['undo', on],
	redo: (s, on) => ['redo', on],
	setValue: (s, on) => typeof s.args[0] === 'string' ? ['set', on, s.args[0]] : undefined,
	setEOL: (s, on) => ['newline', on, s.args[0] === 1, false],
	pushEOL: (s, on) => ['newline', on, s.args[0] === 1, true],
	pushStackElement: (s, on) => ['undo_stop', on],
	pushUndoStop: (s, on) => ['undo_stop', on],
	updateOptions: (s, on) => ['options', on, plain(s.args[0])],
	// `executeCommand` of the view model or of the editor, with a `ShiftCommand` that a test made.
	executeCommand(s, on) {
		const made = s.args.find(arg => arg?.made)?.made;
		if (made) { return ['made', on, made[0], plain(made[1])]; }
		const shift = s.args.find(arg => arg?.ShiftCommand)?.ShiftCommand;
		if (!shift) { return undefined; }
		const { isUnshift, ...options } = plain(shift.opts);
		return ['shift', on, isUnshift === true, options, shift.selection];
	},
	dispose: (s, on) => ['dispose', on],
	// An editor of Blinky always has a document: without one, it is closed.
	setModel: (s, on) => s.args[0] === null ? ['dispose', on] : undefined,
	// The state of find changes, as the find widget changes it: only the fields that the test gives.
	find: (s, on) => ['find', on, plain(s.args[0])],
	// What a controller of snippets does, or a session without one: the template or the edits, and the options.
	snippet: (s, on) => ['snippet', on, s.what, ...snippet(s)],
	session: (s, on) => ['session', on, s.what, ...snippet(s)],
	// The lines that are hidden, from one to another.
	setHiddenAreas: (s, on) => ['hide', on, s.args[0].map(area => [area.Range[0], area.Range[2]])],
	hints: (s, on) => ['hints', on, s.hints],
	setHasTextFocus: (s, on) => ['text_focus', on, s.args[0] === true],
	setHasFocus: (s, on) => ['focus', on, s.args[0] === true],
	// A contribution that a test makes. The highlights of a selection are decorations, which come later.
	contribute: (s, on) => s.args[0] === 'editor.contrib.selectionHighlighter' ? undefined : ['contribute', on, s.args[0]],
};

function snippet(s) {
	const [first, options] = plain(s.args);
	if (s.what === 'cancel') { return [first === true]; }
	if (!['insert', 'apply', 'merge'].includes(s.what)) { return []; }
	const given = options ?? {};
	const what = Array.isArray(first) ? first.map(one => [...one.range, one.template, one.keepWhitespace ?? null]) : first;
	return [what, given.overwriteBefore ?? 0, given.overwriteAfter ?? 0, given.adjustWhitespace ?? true, given.undoStopBefore ?? true,
		given.undoStopAfter ?? true, given.clipboardText ?? null];
}

function stepOf(s, ids) {
	if (s.make === 'model') {
		const [text, languageId, options] = s.args;
		// A model without a language has `plaintext`.
		return ['model', ids.model(s.id), typeof text === 'string' ? null : 'from a buffer', plain(languageId) || 'plaintext',
			plain(options) ?? null];
	}
	if (s.make === 'editor') { return ['editor', ids.editor(s.id), ids.model(s.args[0]?.model), plain(s.args[1])]; }
	if (s.language === 'register') { return undefined; }
	if (s.language === 'configure') { return ['language', language(s.args[0], s.args[1])]; }
	if (s.language === 'colours') { return ['colours', s.args[0]]; }
	if (s.input) { return ['input_mode', s.args[0]]; }
	const on = s.editor !== undefined ? ids.editor(s.editor) : ids.model(s.model);
	if (s.command !== undefined) { return ['command', on, s.command, plain(s.args[0]) ?? null]; }
	if (s.call === 'runCommand') { return ['command', on, s.args[0].command, plain(s.args[1]) ?? null]; }
	const make = calls[s.call];
	return make ? make(s, on) : undefined;
}

// What is there now, as steps, only for what changed.
function told(state, before) {
	const steps = [];
	state.models.forEach((model, id) => {
		const old = before.models[id];
		if (!model || model.disposed) { return; }
		if (old?.text !== model.text) {
			steps.push(['text', `m${id}`, ...difference(old?.text ?? '', model.text)]);
		}
		if (old?.eol !== model.eol) { steps.push(['newline_is', `m${id}`, model.eol === 'crlf']); }
		if (JSON.stringify(old?.options) !== JSON.stringify(model.options)) { steps.push(['indentation', `m${id}`, ...model.options]); }
		if (old?.language !== model.language) { steps.push(['language_is', `m${id}`, model.language]); }
		const isNew = JSON.stringify(old?.tokens) !== JSON.stringify(model.tokens) || old?.complete !== model.complete;
		if (model.tokens && isNew) {
			steps.push(['tokens', `m${id}`, model.tokens, model.complete]);
		}
	});
	state.editors.forEach((editor, id) => {
		const old = before.editors[id];
		if (!editor || editor.closed) { return; }
		if (JSON.stringify(old?.selections) !== JSON.stringify(editor.selections)) {
			steps.push(['cursors', `e${id}`, editor.selections]);
		}
		if (editor.find && JSON.stringify(old?.find) !== JSON.stringify(editor.find)) {
			steps.push(['find_is', `e${id}`, ...editor.find]);
		}
		for (const key of ['snippet', 'session']) {
			if (editor[key] && JSON.stringify(old?.[key]) !== JSON.stringify(editor[key])) {
				steps.push([`${key}_is`, `e${id}`, ...editor[key]]);
			}
		}
	});
	return steps;
}

const tests = [];
const skipped = new Map();
for (const input of inputs) {
	for (const line of fs.readFileSync(input, 'utf8').split('\n').filter(Boolean)) {
		const recorded = JSON.parse(line);
		if (recorded.reasons.length > 0) { continue; }
		const ids = { model: id => id === undefined ? null : `m${id}`, editor: id => `e${id}` };
		let before = { models: [], editors: [] };
		const steps = [];
		for (const s of recorded.steps) {
			const step = stepOf(s, ids);
			// Steps that only change the colours: what they leave is told, before the next one.
			const colours = ['register', 'uncolours', 'background'].includes(s.language) || ['forceTokenization', 'tokenizeIfCheap'].includes(s.call);
			if (step === undefined && colours) {
				const state = JSON.parse(s.state);
				steps.push(...told(state, before));
				before = state;
				continue;
			}
			// The answers that the step had from the tokens, about letters inserted, go before it.
			for (const [model, line, column, character, type] of s.asked ?? []) {
				steps.push(['inserted', ids.model(model), line, column, character, type]);
			}
			// And the tokens of the lines that it read, which it may have coloured itself.
			// Line 0 is whether the last line was right, when it asked, and no tokens a line that it would not colour.
			for (const [model, line, tokens] of s.read ?? []) {
				if (line === 0) {
					steps.push(['complete', ids.model(model), tokens]);
				} else {
					steps.push(tokens === null ? ['far', ids.model(model), line] : ['line_tokens', ids.model(model), line, tokens]);
				}
			}
			if (s.screen) { steps.push(['screen', ids.editor(s.editor), ...s.screen]); }
			if (step === undefined) {
				const name = s.call ?? s.command ?? s.make ?? s.language;
				skipped.set(name, (skipped.get(name) ?? 0) + 1);
				steps.push(['skip', name]);
			} else {
				steps.push(step);
			}
			if (s.threw !== undefined) { steps.push(['threw', s.threw]); }
			// What it showed at its end. What it showed before, as each letter of a text typed, is not seen by anybody.
			const last = new Map((s.revealed ?? []).map(([editor, ...rest]) => [editor, rest]));
			for (const [editor, rest] of last) { steps.push(['reveals', ids.editor(editor), ...rest]); }
			const state = JSON.parse(s.state);
			steps.push(...told(state, before));
			before = state;
		}
		tests.push({ file: recorded.file.split('/').pop(), title: recorded.title, steps });
	}
}
// Monaco has `plaintext` always, with its rules, before any test registers a language.
const plaintext = language('plaintext', plaintextConf);
for (const test of tests) { test.steps.unshift(['language', plaintext]); }
fs.writeFileSync(output, tests.map(test => JSON.stringify(test)).join('\n') + '\n');
fs.writeFileSync(languagesOutput, [...languages.keys()].join('\n') + '\n');
console.log(`${tests.length} tests`);
for (const [name, count] of [...skipped].sort((a, b) => b[1] - a[1])) { console.log(String(count).padStart(5), 'skip', name); }
