// The scenarios, inside of the page. `run.mjs` calls one step after another, and reads the memory between them.
import * as monaco from 'vs/editor/editor.main.js';

const clock = window.__clock;
const { raw, now } = clock;
const micro = milliseconds => Math.round(milliseconds * 1000);
const container = document.getElementById('editor');
const decoder = new TextDecoder('utf-8', { ignoreBOM: true });

let settings, editor, model, bytes, places, marks;
let placesUsed = 0;

// Chromium drops its requests when any network of the computer changes, even the ones to the computer itself. No request is
// inside of a sample, so asking again changes no figure.
const ask = async what => {
	for (let left = 10; ; left -= 1) {
		try {
			const answer = await fetch(`/data/${what}`);
			if (!answer.ok) { throw new Error(`no ${what}`); }
			return await answer.arrayBuffer();
		} catch (error) {
			if (left === 0) { throw error; }
			await new Promise(resolve => clock.raw.setTimeout(resolve, 200));
		}
	}
};

const askJson = async what => JSON.parse(new TextDecoder().decode(await ask(what)));

// ------------------------------------------------------------------------------------------- The clock

// One frame. This is asked for after Monaco asked for its own, so Monaco has written the page when it runs. A message sent
// from here arrives when the task of the frame is over: its style, layout, paint and commit. `check.mjs` proves it with a
// trace of Chromium.
const channel = new MessageChannel();
let painted;
channel.port1.onmessage = () => painted();
const frame = isReady => new Promise(resolve => {
	raw.frame(() => {
		const ready = isReady();
		const work = clock.work;
		const end = now();
		painted = () => {
			const at = now();
			resolve({ ready, painted: at, paint: at - end - (clock.work - work) });
		};
		slow.paint?.();
		channel.port2.postMessage(0);
	});
});

// Monaco colours in idle time, and there is none while somebody keeps asking for frames. So this looks after each thing that
// Monaco does, and only then asks for one.
const colours = () => new Promise(resolve => {
	const look = () => { const ready = hasColours(); clock.after = ready ? undefined : look; if (ready) { resolve(); } };
	look();
});
async function frameWithColours() {
	let one = await frame(hasColours);
	while (!one.ready) { await colours(); one = await frame(hasColours); }
	return one;
}

const visibleLast = () => editor.getVisibleRanges().at(-1)?.endLineNumber ?? 1;
const hasColours = () => model.tokenization.hasAccurateTokensForLine(visibleLast());

// What Monaco ran while this harness went to a place or took a letter back. It is of no sample.
let apart = 0;
async function unmeasured(action) {
	const before = clock.work;
	const result = await action();
	apart += clock.work - before;
	return result;
}

class Samples {
	constructor() {
		this.of = { call: [], frame: [], paint: [], shown: [], work: [], ready: [] };
		this.count = 0; this.wrong = 0; this.cut = 0; this.compared = 0; this.inside = 0;
		this.start = clock.work; this.apart = apart; this.slow = [];
	}
	add(one) {
		for (const part in this.of) { this.of[part].push(micro(one[part])); }
		this.slow.push(one.slow ? 1 : 0);
		this.count += 1;
		this.inside += one.work - one.call;
	}
	// Now and then the page is read, outside of the time: what was measured has to be there.
	compare() {
		const { wrong, cut } = rowsCompare();
		this.compared += 1; this.wrong += wrong; this.cut += cut;
	}
	// When the page is quiet again. `outside` is what Monaco ran between the samples and after the last one: links, folds, words
	// like this one, colours of other lines. Nothing is hidden by leaving it for later.
	async result(more = {}) {
		await clock.quiet(settings.stillMs);
		const moved = apart - this.apart;
		const outside = micro(clock.work - this.start - this.inside - moved);
		return { count: this.count, compared: this.compared, wrong: this.wrong, cut: this.cut, outside, apart: micro(moved), ...settings.slow && { slow: this.slow }, ...more, of: this.of };
	}
}

// From a command to the frame that shows it (`shown`), and to the one that shows it with its colours (`ready`). `work` is
// what Monaco ran until then: its model and its view, without the wait for a frame and without the painting of Chromium.
async function measure(action, samples) {
	if (settings.slow) { slowNext(); }
	const before = clock.work;
	const frames = clock.frames;
	if (settings.marks) { performance.mark('e6 start'); }
	const start = now();
	action();
	await undefined; // The promises that it resolved.
	const call = now() - start;
	let one = await frame(hasColours);
	if (settings.marks) { performance.mark('e6 shown'); }
	const sample = { call, frame: clock.work - before, paint: one.paint, shown: one.painted - start };
	if (clock.frames === frames) { throw new Error('Monaco painted nothing'); }
	if (!one.ready) { await colours(); one = await frameWithColours(); }
	sample.work = call + clock.work - before;
	sample.ready = one.painted - start;
	if (settings.marks) { performance.mark('e6 ready'); }
	sample.slow = slow.on;
	samples?.add(sample);
	return { start, before, call };
}

const turn = () => new Promise(resolve => raw.setTimeout(resolve, 0));

// The rows of the page against the rows of the view model.
function rowsCompare() {
	const view = editor._getViewModel();
	const limit = settings.options.stopRenderingLineAfter;
	let wrong = 0, cut = 0;
	const seen = new Set();
	// In a text of more than 500,000 pixels, a row says its place from a start that moves with the scroll.
	const start = view.viewLayout.getLinesViewportData().bigNumbersDelta;
	for (const row of container.querySelectorAll('.view-lines > .view-line')) {
		const number = Math.round((parseFloat(row.style.top) + start) / settings.frame.rowPixels) + 1;
		if (number > view.getLineCount()) { wrong += 1; continue; }
		seen.add(number);
		const text = view.getLineContent(number);
		if (limit !== -1 && text.length > limit) { cut += 1; continue; }
		const shown = row.textContent.replaceAll('\u00a0', ' ').replaceAll('\u200c', '');
		wrong += shown === text.replaceAll('\u200c', '') ? 0 : 1;
	}
	for (const { startLineNumber, endLineNumber } of [view.getCompletelyVisibleViewRange()]) {
		for (let number = startLineNumber; number <= endLineNumber; number += 1) { wrong += seen.has(number) ? 0 : 1; }
	}
	return { wrong, cut };
}

// ------------------------------------------------------------------------------------------- Slower on purpose

// Only `check.mjs` asks for these, to see that each part of a sample notices what happens in it.
// Half of the samples are slower, and each one says whether it is. Both halves are of the same run, so what else this
// computer is doing falls on both. The order is the one of Thue and Morse, which never goes along with the letters of a word.
const slow = { on: false, count: 0 };
function slowNext() {
	let bits = 0;
	for (let left = slow.count; left > 0; left = Math.floor(left / 2)) { bits += left % 2; }
	slow.count += 1;
	slow.on = bits % 2 === 1;
}
const burn = milliseconds => { const end = now() + milliseconds; while (slow.on && now() < end) { /* Busy. */ } };
async function slowDown({ part, amount }) {
	const wrap = async (file, name, method) => {
		const prototype = (await import(`vs/${file}`))[name].prototype;
		const before = prototype[method];
		if (typeof before !== 'function') { throw new Error(`no ${method} in ${file}`); }
		prototype[method] = function (...values) { burn(amount); return before.apply(this, values); };
	};
	if (part === 'model') { await wrap('editor/common/model/textModel.js', 'TextModel', 'pushEditOperations'); }
	if (part === 'view') { await wrap('editor/browser/viewParts/viewLines/viewLines.js', 'ViewLines', 'renderText'); }
	if (part === 'scroll') { await wrap('editor/common/viewLayout/viewLayout.js', 'ViewLayout', 'setScrollPosition'); }
	if (part === 'decorations') { await wrap('editor/common/model/textModel.js', 'TextModel', '_deltaDecorationsImpl'); }
	if (part === 'open') { await wrap('editor/common/model/pieceTreeTextBuffer/pieceTreeTextBufferBuilder.js', 'PieceTreeTextBufferBuilder', 'finish'); }
	if (part === 'tokens') { await wrap('editor/standalone/common/monarch/monarchLexer.js', 'MonarchTokenizer', 'tokenizeEncoded'); }
	if (part === 'decode') { const { decode } = TextDecoder.prototype; TextDecoder.prototype.decode = function (...values) { burn(amount); return decode.apply(this, values); }; }
	if (part === 'collect') { const { gc } = window; window.gc = () => { burn(amount); gc(); }; }
	if (part === 'late') { slow.late = () => { if (slow.on) { window.setTimeout(() => { const end = now() + amount; while (now() < end) { /* Busy. */ } }, 30); } }; }
	if (part === 'memory') { slow.memory = []; slow.megabytes = amount; }
	if (part === 'paint') {
		// An observer of sizes runs after the layout of the frame and before its paint.
		const box = document.body.appendChild(document.createElement('div'));
		box.style.cssText = 'position:absolute;top:0;left:0;width:1px;height:1px';
		new ResizeObserver(() => burn(amount)).observe(box);
		slow.paint = () => { box.style.width = box.style.width === '1px' ? '2px' : '1px'; };
	}
}

// ------------------------------------------------------------------------------------------- Pieces of a scenario

const placeNext = () => places[placesUsed++ % places.length];

// The cursor goes there, and the row is on the screen with its colours. Nothing of it is measured.
const goTo = ([line, column]) => unmeasured(async () => {
	editor.setPosition({ lineNumber: line + 1, column: column + 1 });
	editor.revealPositionInCenter(editor.getPosition());
	await frameWithColours();
	await turn();
});

const WORD = 'value = other(1);\n'; // The one of `bench/edit.c`.
const type = text => { editor.trigger('keyboard', 'type', { text }); slow.late?.(); };

async function burst(samples) {
	await goTo(placeNext());
	for (let index = 0; index < settings.counts.burstKeys; index += 1) {
		const text = WORD[index % WORD.length];
		const version = model.getVersionId();
		await measure(() => type(text), samples);
		// A `)` over the one that was closed changes nothing in the text, but it is a key too.
		if (text !== ')' && model.getVersionId() === version) { throw new Error('a key wrote nothing'); }
		if (index % 20 === 0) { samples.compare(); }
		await turn();
	}
	// What the keys left for later runs before the cursor goes to another place, or it would be taken for work of going there.
	await clock.quiet(settings.stillMs);
}

const median = list => list.toSorted((a, b) => a - b)[Math.floor(list.length / 2)];

// Until the middle of a block is within 5% of the one before, twice in a row.
async function warmUp(block) {
	const middles = [];
	let same = 0;
	while (same < 2 && middles.length < settings.counts.warmMax) {
		const samples = new Samples();
		await block(samples);
		middles.push(median(samples.of.work));
		const [before, last] = middles.slice(-2);
		same = middles.length > 1 && Math.abs(last - before) <= before * 0.05 ? same + 1 : 0;
	}
	return { middles, settled: same >= 2 };
}

const rowsScroll = () => editor.getScrollHeight() - editor.getLayoutInfo().height;

async function scrollBy(pixels, count, samples) {
	for (let index = 0; index < count; index += 1) {
		// A new start each hundred steps, and at the end of the text.
		if (index % 100 === 0 || editor.getScrollTop() + pixels > rowsScroll()) { await clock.quiet(settings.stillMs); await goTo(placeNext()); }
		if (editor.getScrollTop() + pixels > rowsScroll()) { await unmeasured(async () => { editor.setScrollTop(0); await frameWithColours(); await turn(); }); }
		await measure(() => editor.setScrollTop(editor.getScrollTop() + pixels), samples);
		if (index % 20 === 0) { samples.compare(); }
		await turn();
	}
	// What the keys left for later runs before the cursor goes to another place, or it would be taken for work of going there.
	await clock.quiet(settings.stillMs);
}

function close() {
	marks?.clear();
	editor.setModel(null);
	model?.dispose();
	model = undefined;
}

async function openOnce(samples, more) {
	close();
	await clock.quiet(settings.stillMs);
	window.gc();
	// The text is read before the command, so it takes the turn of the sample that comes.
	if (settings.slow) { slowNext(); slow.count -= 1; }
	const decodeStart = now();
	const text = decoder.decode(bytes);
	const decode = now() - decodeStart;
	const before = clock.work;
	const { start, call } = await measure(() => {
		model = monaco.editor.createModel(text, settings.language);
		editor.setModel(model);
	}, samples);
	while (!model.tokenization.hasAccurateTokensForLine(model.getLineCount())) { await new Promise(resolve => raw.setTimeout(resolve, 1)); }
	const wholeWork = call + clock.work - before, wholeAt = now() - start;
	await clock.quiet(settings.stillMs);
	samples?.compare();
	more?.decode.push(micro(decode));
	more?.wholeWork.push(micro(wholeWork));
	more?.whole.push(micro(wholeAt));
	more?.settledWork.push(micro(call + clock.work - before));
	more?.settled.push(micro(clock.last - start));
}

async function sha(text) {
	const digest = await crypto.subtle.digest('SHA-256', new TextEncoder().encode(text));
	return [...new Uint8Array(digest)].map(one => one.toString(16).padStart(2, '0')).join('');
}

const LINE_FEED = 1; // EndOfLinePreference.LF

const linesFrom = units => {
	let count = 0;
	for (let line = 1; line <= model.getLineCount(); line += 1) { count += model.getLineLength(line) >= units ? 1 : 0; }
	return count;
};

// ------------------------------------------------------------------------------------------- Steps

const steps = {
	async start(given) {
		settings = given;
		document.body.style.margin = 0;
		const { conf, language } = await import('/definitions/cpp/cpp.js');
		monaco.languages.register({ id: settings.language });
		monaco.languages.setLanguageConfiguration(settings.language, conf);
		monaco.languages.setMonarchTokensProvider(settings.language, language);
		await slowDown(settings.slow ?? {});
		const { columns, rows, rowPixels, fontPixels, fontFamily } = settings.frame;
		container.style.height = `${rows * rowPixels}px`;
		container.style.width = '1200px';
		editor = monaco.editor.create(container, {
			...settings.options, model: null, fontFamily, fontSize: fontPixels, lineHeight: rowPixels, lineNumbersMinChars: 9,
			wordWrap: settings.wrap, scrollbar: { alwaysConsumeMouseWheel: false },
		});
		marks = editor.createDecorationsCollection();
		// Another document that stays, as in an app with tabs. Without any, Monaco ends its worker, and each opening would pay for
		// a new one.
		monaco.editor.createModel('', 'plaintext');
		// As wide as the columns of the plan.
		const info = () => editor.getLayoutInfo();
		const letter = () => editor.getOption(monaco.editor.EditorOption.fontInfo).typicalHalfwidthCharacterWidth;
		model = monaco.editor.createModel('int main(void) { return 0; }\n', settings.language);
		editor.setModel(model);
		await clock.quiet(settings.stillMs);
		container.style.width = `${1200 + Math.ceil((columns - info().viewportColumn) * letter())}px`;
		editor.layout();
		for (let pixels = 0; info().viewportColumn < columns && pixels < 40; pixels += 1) {
			container.style.width = `${parseInt(container.style.width) + 1}px`;
			editor.layout();
		}
		editor.focus();
		await clock.quiet(settings.stillMs);
		const { fontInfo, wrappingInfo } = monaco.editor.EditorOption;
		const font = editor.getOption(fontInfo);
		// How fine this clock is: the smallest step in a while.
		let step = Infinity;
		for (let index = 0, last = now(); index < 200000; index += 1) { const at = now(); if (at > last) { step = Math.min(step, at - last); last = at; } }
		return {
			clockStep: micro(step), isIsolated: window.crossOriginIsolated, hasFocus: document.hasFocus(), columns: info().viewportColumn,
			wrappingColumn: editor.getOption(wrappingInfo).wrappingColumn, rows: info().height / rowPixels,
			letterPixels: font.typicalHalfwidthCharacterWidth, isMonospace: font.isMonospace,
		};
	},

	// The text of the file, its places by chance, and for the state `edited` the 50,000 edits.
	async load() {
		bytes = await ask('text');
		places = await askJson('places');
		return { bytes: bytes.byteLength };
	},

	async openText({ keepsText, compares }) {
		close();
		await clock.quiet(settings.stillMs);
		const text = decoder.decode(bytes);
		if (!keepsText) { bytes = undefined; }
		model = monaco.editor.createModel(text, settings.language);
		if (settings.state === 'edited') {
			const [edits, endings] = await askJson('edits');
			for (const [continues, line, column, lineEnd, columnEnd, replacement] of edits) {
				if (!continues) { model.pushStackElement(); }
				model.pushEditOperations(null, [{ range: new monaco.Range(line + 1, column + 1, lineEnd + 1, columnEnd + 1), text: replacement }], () => null);
			}
			if (endings !== edits.length) { throw new Error('edits were lost'); }
			model.pushStackElement();
		}
		const isSame = compares ? await sha(model.getValue(LINE_FEED)) === settings.sha : undefined;
		if (isSame === false) { throw new Error('the text of Monaco is not the one of Blinky'); }
		editor.setModel(model);
		if (slow.memory) { for (let index = 0; index < slow.megabytes; index += 1) { slow.memory.push(new Array(131072).fill(index + 0.5)); } }
		while (!model.tokenization.hasAccurateTokensForLine(model.getLineCount())) { await new Promise(resolve => raw.setTimeout(resolve, 5)); }
		await clock.quiet(settings.stillMs);
		return { isSame };
	},

	// Before the memory is read for the first time: the code that everything needs is ready, and the file is not there.
	async memoryWarm() {
		const text = decoder.decode(bytes.slice(0, 65536));
		bytes = undefined;
		close();
		model = monaco.editor.createModel(text, settings.language);
		editor.setModel(model);
		await clock.quiet(settings.stillMs);
		await steps.decorate();
		await steps.close();
		return {};
	},

	async open() {
		for (let index = 0; index < settings.counts.openWarm; index += 1) { await openOnce(); }
		const samples = new Samples();
		const more = { decode: [], wholeWork: [], whole: [], settledWork: [], settled: [] };
		for (let index = 0; index < settings.counts.open; index += 1) { await openOnce(samples, more); }
		Object.assign(samples.of, more);
		return { ...await samples.result(), outside: undefined }; // It is `settledWork`.
	},

	async typing() {
		const warm = await warmUp(burst);
		const samples = new Samples();
		for (let index = 0; index < settings.counts.typingBursts; index += 1) { await burst(samples); }
		return samples.result({ warm });
	},

	// One letter at the start of the text, for a picture of it.
	async letter() { editor.setPosition({ lineNumber: 1, column: 1 }); await measure(() => type('a')); return {}; },

	// Each letter in another place, and then undo.
	async placed() {
		const one = async samples => {
			await goTo(placeNext());
			await measure(() => type('a'), samples);
			if (samples.count % 10 === 1) { samples.compare(); }
			await unmeasured(async () => { editor.trigger('e6', 'undo'); await frameWithColours(); await turn(); });
		};
		const warm = await warmUp(async samples => { for (let index = 0; index < 40; index += 1) { await one(samples); } });
		const samples = new Samples();
		for (let index = 0; index < settings.counts.placed; index += 1) { await one(samples); }
		return samples.result({ warm });
	},

	async scroll({ rows }) {
		const pixels = rows * settings.frame.rowPixels;
		if (rowsScroll() < pixels) { return { skipped: `all the text is on the screen: ${rowsScroll()} pixels to scroll` }; }
		const warm = await warmUp(samples => scrollBy(pixels, 60, samples));
		const samples = new Samples();
		await scrollBy(pixels, settings.counts.scroll, samples);
		return samples.result({ warm });
	},

	// To a row by chance, far from the last one.
	async jump() {
		if (rowsScroll() < settings.frame.rowPixels) { return { skipped: 'all the text is on the screen' }; }
		let last = -1;
		const one = async samples => {
			let top = Math.floor(rowsScroll() * placeNext()[3] / settings.frame.rowPixels) * settings.frame.rowPixels;
			if (top === last) { top = top === 0 ? settings.frame.rowPixels : 0; }
			last = top;
			if (editor.getScrollTop() === top) { return; }
			await measure(() => editor.setScrollTop(top), samples);
			if (samples.count % 20 === 1) { samples.compare(); }
			await turn();
		};
		const warm = await warmUp(async samples => { for (let index = 0; index < 60; index += 1) { await one(samples); } });
		const samples = new Samples();
		for (let index = 0; index < settings.counts.scroll; index += 1) { await one(samples); }
		return samples.result({ warm });
	},

	// Two lists of 10,000: in one half the text changes how it looks, and in the other what is behind it.
	async decorate() {
		const whole = await askJson('marks');
		const list = half => whole[half].map(([line, column, units], index) => ({
			range: new monaco.Range(line + 1, column + 1, line + 1, column + 1 + units),
			options: { description: 'e6', stickiness: 1, ...(index % 2 === 0 ? { inlineClassName: 'e6-inside' } : { className: 'e6-behind' }) },
		}));
		const lists = [list(0), list(1)];
		const parts = { add: new Samples(), replace: new Samples(), remove: new Samples() };
		const total = settings.counts.decorate + 10;
		// The first line of the lists is on the screen, so there is something to paint.
		await goTo([whole[0][0][0], whole[0][0][1]]);
		let seen = 0;
		for (let index = 0; index < total; index += 1) {
			const of = index < 10 ? {} : parts;
			await measure(() => marks.set(lists[0]), of.add);
			seen = container.querySelectorAll('.e6-inside, .e6-behind').length;
			if (seen === 0) { throw new Error('no decoration was painted'); }
			await turn();
			await measure(() => marks.set(lists[1]), of.replace);
			await turn();
			await measure(() => marks.clear(), of.remove);
			if (container.querySelector('.e6-inside, .e6-behind')) { throw new Error('a decoration stayed'); }
			await turn();
		}
		marks.set(lists[0]);
		await clock.quiet(settings.stillMs);
		const results = {};
		// The three take turns, so what is left between them is of nobody.
		for (const [name, samples] of Object.entries(parts)) { results[name] = { ...await samples.result({ seen, decorations: marks.length }), outside: undefined }; }
		return results;
	},

	// Garbage is collected on purpose, and saved apart (point 7 of the protocol).
	async collect() {
		const times = [];
		const turns = [];
		for (let index = 0; index < 10; index += 1) {
			if (settings.slow) { slowNext(); turns.push(slow.on ? 1 : 0); }
			const start = now(); window.gc(); times.push(micro(now() - start));
		}
		return { count: times.length, slow: turns, of: { work: times } };
	},

	async close() { close(); await clock.quiet(settings.stillMs); return {}; },

	// What was really on. A function that Monaco turned off by itself is seen here, and the table says it.
	async saw() {
		const regions = (await editor.getContribution('editor.contrib.folding')?.getFoldingModel())?.regions;
		const count = selector => container.querySelectorAll(selector).length;
		const view = editor._getViewModel();
		return {
			lines: model.getLineCount(), units: model.getValueLength(), rows: view.getLineCount(), newline: model.getEOL().length,
			tokens: !model.isTooLargeForTokenization() && model.tokenization.hasTokens, brackets: model.bracketPairs.canBuildAST,
			worker: !model.isTooLargeForSyncing(), longLines: linesFrom(settings.options.maxTokenizationLineLength),
			// A text with nothing to fold or to wrap is not Monaco doing less, so it is asked whether it would.
			folds: regions?.length ?? 0, canFold: regions !== undefined, canWrap: view._lines.constructor.name === 'ViewModelLinesFromProjectedModel',
			wraps: view.getLineCount() > model.getLineCount(), decorations: marks.length,
			page: {
				colours: new Set([...container.querySelectorAll('.view-line span[class*=mtk]')].map(one => one.className)).size,
				brackets: count('[class*=bracket-highlighting-]'), guides: count('.core-guide'), sticky: count('.sticky-line-content'),
				unicode: count('.unicode-highlight'), rows: count('.view-lines > .view-line'),
			},
			workers: clock.workers, by: Object.fromEntries(Object.entries(clock.by).map(([kind, time]) => [kind, Math.round(time)])),
		};
	},
};

window.e6 = async (name, given) => {
	try { return JSON.stringify({ result: await steps[name](given) }); } catch (error) { return JSON.stringify({ error: String(error.stack ?? error) }); }
};
window.e6Ready = true;
