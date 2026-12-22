// E6 of PLAN.md: how fast Monaco is with the data of Blinky, and how much memory it takes. The README says what each figure
// is, and how it is known.
//
// Usage: node oracle/speed/run.mjs VSCODE DEFINITIONS OUTPUT.json --confirmed [options]
//        node oracle/speed/run.mjs VSCODE DEFINITIONS OUTPUT.json --small [options]
//
// VSCODE is a compiled copy at the commit of PLAN.md, and DEFINITIONS the folder `esm/vs/languages/definitions` of
// monaco-editor 0.57.0. CHROMIUM is the Chromium without a window that Playwright downloads.
//
// `--confirmed` is for after the owner answers O8, which PLAN.md asks for before E6 runs. `--small` only shows that it works:
// its table says that it is not a result. `--list` shows the runs without doing them. If it stops, the same command goes on.
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { parseArgs } from 'node:util';
import { Browser } from './browser.mjs';
import { serve } from './server.mjs';
import * as settings from './settings.mjs';

const root = path.resolve(import.meta.dirname, '../..');

export const SCENARIOS = ['open', 'edit', 'decorations', 'memory'];

export function options(values) {
	const { values: given, positionals } = parseArgs({
		args: values, allowPositionals: true, options: {
			small: { type: 'boolean' }, confirmed: { type: 'boolean' }, list: { type: 'boolean' },
			kinds: { type: 'string' }, sizes: { type: 'string' }, states: { type: 'string', default: 'new,edited' },
			limits: { type: 'string', default: 'on,off' }, wrap: { type: 'string', default: 'off,on' },
			scenarios: { type: 'string', default: SCENARIOS.join(',') }, rounds: { type: 'string', default: String(settings.ROUNDS) },
			// `one` is the protocol to the letter. `apart` gives the main thread of the page a core of its own, and two to the rest.
			cores: { type: 'string', default: 'one' }, core: { type: 'string', default: '4' },
		},
	});
	const list = (name, allowed) => {
		const chosen = given[name].split(',');
		for (const one of chosen) { if (!allowed.includes(one)) { throw new Error(`--${name} is of ${allowed}, and not ${one}`); } }
		return chosen;
	};
	return {
		positionals, given, small: given.small === true,
		states: list('states', ['new', 'edited']), limits: list('limits', ['on', 'off']), wraps: list('wrap', ['off', 'on']),
		scenarios: list('scenarios', SCENARIOS), rounds: Number(given.rounds), cores: list('cores', ['one', 'apart'])[0], core: Number(given.core),
		files: given.kinds || given.sizes || given.small
			? (given.kinds?.split(',') ?? settings.KINDS).flatMap(kind => (given.sizes ?? (given.small ? '64k' : settings.SIZES.join(','))).split(',').map(size => ({ kind, size })))
			: [...settings.KINDS.flatMap(kind => settings.SIZES.map(size => ({ kind, size }))), settings.FILE_OF_THE_GOAL],
	};
}

// Every run, in order. A round has each variant once, and the next one goes backwards, so no variant is always the first.
export function plan({ files, states, limits, wraps, scenarios, rounds }) {
	const variants = [];
	for (const file of files) {
		for (const state of states) {
			for (const scenario of scenarios) {
				// A file is opened before anybody edits it.
				if (scenario === 'open' && state === 'edited') { continue; }
				for (const wrap of wraps) { for (const limit of limits) { variants.push({ ...file, state, scenario, wrap, limits: limit }); } }
			}
		}
	}
	return Array.from({ length: rounds }, (_, round) => (round % 2 === 0 ? variants : variants.toReversed()).map(one => ({ round, ...one }))).flat();
}

// ------------------------------------------------------------------------------------------------ Data

// The program is built from `bench/`, so Monaco gets the bytes that Blinky is measured with.
function dataBuild() {
	const quiet = { cwd: root, stdio: ['ignore', 'ignore', 'inherit'] };
	execFileSync('cmake', ['--preset', 'gcc'], quiet);
	execFileSync('cmake', ['--build', 'build/gcc', '--target', 'monaco_data', '-j', '2'], quiet);
	return path.join(root, 'build/gcc/monaco_data');
}

class Data {
	#program; #cache = new Map(); #key;
	constructor(program) { this.#program = program; }
	// One file at a time, and never on the disk.
	choose({ kind, size, state }) {
		const key = [kind, size, state].join(' ');
		if (key !== this.#key) { this.#cache.clear(); this.#key = key; }
		const { bytes, lines } = settings.sizeOf(size);
		this.values = [kind, String(bytes), String(lines), state];
	}
	get(what) {
		if (!/^(text|edits|places|marks)$/.test(what)) { throw new Error(`no data ${what}`); }
		if (!this.#cache.has(what)) { this.#cache.set(what, this.#write(what)); }
		return this.#cache.get(what);
	}
	#write(what) { return execFileSync(this.#program, [...this.values, what], { maxBuffer: 2 ** 31 - 1 }); }
	// Of the text that the document of Blinky ends with.
	sha() {
		if (!this.#cache.has('sha')) { this.#cache.set('sha', createHash('sha256').update(this.#write('end')).digest('hex')); }
		return this.#cache.get('sha');
	}
}

// --------------------------------------------------------------------------------------------- Machine

const processor = () => fs.readFileSync('/proc/stat', 'utf8').split('\n')[0].trim().split(/\s+/).slice(1, 9).map(Number);
const HERTZ = 100; // Of the figures of /proc/stat.

// How much of the whole computer is busy, without what this harness itself uses.
class Load {
	constructor(own = () => 0) { this.own = own; this.start = processor(); this.used = own() + process.cpuUsage().user + process.cpuUsage().system; }
	percent() {
		const delta = processor().map((value, index) => value - this.start[index]);
		const total = delta.reduce((sum, value) => sum + value, 0);
		const busy = total - delta[3] - delta[4];
		const { user, system } = process.cpuUsage();
		const own = (this.own() + user + system - this.used) / 1e6 * HERTZ;
		return total === 0 ? 0 : Math.max(0, Math.round((busy - own) / total * 1000) / 10);
	}
}
const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
async function loadNow() { const load = new Load(); await wait(1000); return load.percent(); }

const say = (program, ...values) => { try { return execFileSync(program, values, { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'] }).trim(); } catch { return 'unknown'; } };
function versions(vscode, chromium) {
	const product = JSON.parse(fs.readFileSync(path.join(vscode, 'package.json'), 'utf8'));
	return {
		vscode: product.version, commit: say('cat', path.join(vscode, '.git/HEAD')), chromium: say(chromium, '--version'), node: process.version,
		blinky: say('git', '-C', root, 'rev-parse', 'HEAD'), changed: say('git', '-C', root, 'status', '--porcelain') !== '',
		compiler: say('gcc', '--version').split('\n')[0], linux: os.release(), processor: os.cpus()[0].model,
		governor: say('cat', '/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor'), font: say('fc-match', settings.FRAME.fontFamily),
	};
}

// ------------------------------------------------------------------------------------------------- Run

export class Harness {
	static async open({ vscode, definitions, cores = 'one', core = 4, small = false }) {
		const self = new Harness();
		const chromium = process.env.CHROMIUM;
		if (!chromium || !fs.existsSync(chromium)) { throw new Error('CHROMIUM has to be the path of a Chromium without a window'); }
		Object.assign(self, { vscode: path.resolve(vscode), chromium, cores, core, small, data: new Data(dataBuild()) });
		self.server = await serve({ vscode: self.vscode, definitions: path.resolve(definitions), data: what => self.data.get(what) });
		self.versions = versions(self.vscode, chromium);
		return self;
	}
	close() { this.server.close(); }

	settingsOf({ size, state, wrap, limits }) {
		const counts = settings.COUNTS[this.small ? 'small' : 'full'];
		return {
			options: { ...settings.FUNCTIONS, ...settings.LIMITS[limits] }, frame: settings.FRAME, language: settings.LANGUAGE, wrap, state,
			counts: { ...counts, open: counts.open[size] ?? 3 }, stillMs: 100, sha: this.data.sha(),
		};
	}

	// The network of the computer may change while a page loads, and then Chromium loses a file of Monaco. Nothing is measured until
	// the page started, so it is opened again. How many times it took is saved.
	async page(run, more = {}) {
		for (let loads = 1; ; loads += 1) {
			try {
				const browser = await this.pageOnce(run, more);
				browser.about.loads = loads;
				return browser;
			} catch (error) { if (loads === 5) { throw error; } }
		}
	}

	// A page with Monaco and an editor without a document.
	async pageOnce(run, more) {
		this.data.choose(run);
		const others = [this.core + 1, (this.core + 2) % os.cpus().length];
		const browser = await Browser.open({ chromium: this.chromium, memoryMax: settings.MEMORY_MAX, cores: this.cores === 'one' ? [this.core] : [this.core, ...others] });
		try {
			await browser.tell('Page.enable');
			await browser.tell('Page.navigate', { url: this.server.address });
			const start = Date.now();
			while (!await browser.evaluate('window.e6Ready === true').catch(() => false)) {
				const error = await browser.evaluate('window.e6Error').catch(() => undefined);
				if (error || Date.now() - start > 180000) { throw new Error(`the page did not load: ${error ?? 'three minutes'}`); }
				await wait(50);
			}
			const loadSeconds = (Date.now() - start) / 1000; // Of no figure. It says how slow this computer was.
			browser.about = { ...await browser.step('start', { ...this.settingsOf(run), ...more }), loadSeconds };
			if (!browser.about.isIsolated || browser.about.clockStep > 10) { throw new Error(`its clock goes in steps of ${browser.about.clockStep} µs`); }
			if (this.cores === 'apart') { await browser.separate(this.core, others); }
			return browser;
		} catch (error) { await browser.close(); throw error; }
	}

	// The steps of one scenario, and what Chromium says that its main thread did in each one.
	async steps(browser, { scenario }) {
		const results = {};
		const step = async (label, name, given) => {
			const before = await browser.metrics();
			const result = await browser.step(name, given);
			const after = await browser.metrics();
			result.thread = Object.fromEntries(Object.keys(after).map(key => [key, Math.round((after[key] - before[key]) * 1e6)]));
			results[label] = result;
		};
		if (scenario === 'memory') {
			// The same page after a small text was opened, decorated and closed, so that the code of Monaco is not counted.
			await browser.step('load');
			await browser.step('memoryWarm');
			const empty = await browser.memory();
			const forgets = await browser.peakForget();
			await browser.step('load');
			await browser.step('openText', { keepsText: false, compares: false });
			const opened = { ...await browser.memory() };
			await browser.step('decorate');
			const full = await browser.memory();
			const saw = await browser.step('saw');
			const collect = await browser.step('collect');
			await browser.step('close');
			return { results: { memory: { empty, opened, full, closed: await browser.memory(), forgets }, collect }, saw };
		}
		await browser.step('load');
		if (scenario === 'open') {
			await step('open', 'open');
			return { results, saw: await browser.step('saw') };
		}
		await browser.step('openText', { keepsText: false, compares: true });
		if (scenario === 'edit') {
			await step('typing', 'typing');
			await step('key in another place', 'placed');
			await step('scroll of 3 rows', 'scroll', { rows: 3 });
			await step('scroll of a page', 'scroll', { rows: settings.FRAME.rows });
			await step('scroll to any place', 'jump');
			await step('collect', 'collect');
			return { results, saw: await browser.step('saw') };
		}
		const { add, replace, remove } = await browser.step('decorate');
		Object.assign(results, { 'add 10,000 decorations': add, 'replace 10,000 decorations': replace, 'remove 10,000 decorations': remove });
		await step('typing with 10,000 decorations', 'typing');
		await step('scroll of 3 rows with 10,000 decorations', 'scroll', { rows: 3 });
		return { results, saw: await browser.step('saw') };
	}

	async run(run, more) {
		this.data.choose(run);
		const record = { ...run, bytes: this.data.get('text').length, start: new Date().toISOString() };
		let browser;
		let clock;
		try {
			browser = await this.page(run, more);
			record.page = browser.about;
			const load = new Load(() => browser.processorTime());
			const late = new Promise((_, reject) => { clock = setTimeout(() => reject(new Error(`gave up after ${settings.MINUTES_MAX} minutes`)), settings.MINUTES_MAX * 60000); });
			Object.assign(record, await Promise.race([this.steps(browser, run), late]));
			record.during = load.percent();
		} catch (error) {
			// That Monaco cannot do something is a result too. That its page never started is a fault of this harness, and says
			// nothing about Monaco: it had no text yet.
			record[record.page ? 'failed' : 'broken'] = String(error.message).split('\n').slice(0, 3).join(' | ');
		} finally {
			clearTimeout(clock);
			await browser?.close();
		}
		record.seconds = Math.round((Date.now() - Date.parse(record.start)) / 1000);
		return record;
	}
}

// ------------------------------------------------------------------------------------------------ File

const nameOf = ({ round, kind, size, state, scenario, wrap, limits }) => [round, kind, size, state, scenario, `wrap ${wrap}`, `limits ${limits}`].join(', ');

async function main() {
	const chosen = options(process.argv.slice(2));
	const [vscode, definitions, output] = chosen.positionals;
	const runs = plan(chosen);
	if (chosen.given.list) { for (const run of runs) { console.log(nameOf(run)); } console.log(`${runs.length} runs`); return; }
	if (!output || chosen.small === (chosen.given.confirmed === true)) {
		console.error('usage: run.mjs VSCODE DEFINITIONS OUTPUT.json (--small | --confirmed)\nPLAN.md asks for the answer of the owner to O8 before E6 runs: --confirmed says that there is one.');
		process.exit(2);
	}
	const harness = await Harness.open({ vscode, definitions, cores: chosen.cores, core: chosen.core, small: chosen.small });
	const asked = { small: chosen.small, files: chosen.files, states: chosen.states, limits: chosen.limits, wraps: chosen.wraps, scenarios: chosen.scenarios, rounds: chosen.rounds, cores: chosen.cores, core: chosen.core };
	const about = { what: 'E6', asked, versions: harness.versions, settings: { ...settings, sizeOf: undefined } };
	// One line for each run, so what is done stays if this stops.
	const partial = `${output}.partial`;
	let done = [];
	if (fs.existsSync(partial)) {
		const [first, ...lines] = fs.readFileSync(partial, 'utf8').split('\n').filter(Boolean).map(line => { try { return JSON.parse(line); } catch { return undefined; } });
		if (JSON.stringify(first) !== JSON.stringify(about)) { console.error(`${partial} is of another command, version or setting. Delete it to start again.`); harness.close(); process.exit(2); }
		done = lines.filter(Boolean);
	}
	fs.writeFileSync(partial, [about, ...done].map(one => `${JSON.stringify(one)}\n`).join(''));
	// To see that it works there is no need of a quiet computer. The table does not take it for a result.
	const [tries, waits] = chosen.small ? [1, 0] : [3, 60];
	const finished = new Set(done.filter(one => !one.broken && (one.counts || one.attempt === tries)).map(nameOf));
	for (const [index, run] of runs.entries()) {
		if (finished.has(nameOf(run))) { continue; }
		for (let attempt = 1; attempt <= tries; attempt += 1) {
			let before = await loadNow();
			for (let turn = 0; turn < waits && before > settings.BUSY_PERCENT_MAX; turn += 1) { await wait(5000); before = await loadNow(); }
			const record = await harness.run(run);
			const after = await loadNow();
			record.busy = { before, during: record.during, after };
			delete record.during;
			record.attempt = attempt;
			record.counts = !record.broken && [before, record.busy.during ?? 0, after].every(percent => percent < settings.BUSY_PERCENT_MAX);
			fs.appendFileSync(partial, `${JSON.stringify(record)}\n`);
			const wrong = Object.entries(record.results ?? {}).filter(([, one]) => one.wrong > 0).map(([name, one]) => `, AND ${one.wrong} ROWS ARE NOT THE ONES OF THE TEXT IN ${name}`).join('');
			console.log(`${index + 1}/${runs.length} ${nameOf(run)}: ${record.failed ?? record.broken ?? 'done'}, ${record.seconds} s${record.counts || record.broken ? '' : ', but the computer was busy'}${wrong}`);
			if (record.counts) { break; }
		}
	}
	const all = fs.readFileSync(partial, 'utf8').split('\n').filter(Boolean);
	const records = all.slice(1).map(line => JSON.parse(line));
	const started = new Set(records.filter(one => !one.broken).map(nameOf));
	const missing = runs.filter(run => !started.has(nameOf(run)));
	if (missing.length > 0) {
		console.error(`${missing.length} runs never started, so there is no ${output} yet. The same command tries them again.`);
		harness.close();
		process.exit(1);
	}
	const monaco = JSON.stringify(harness.server.monaco());
	fs.writeFileSync(output, `{"about":${all[0]},\n"monaco":${monaco},\n"runs":[\n${all.slice(1).join(',\n')}\n]}\n`);
	fs.rmSync(partial);
	harness.close();
}

if (import.meta.main) { await main(); }
