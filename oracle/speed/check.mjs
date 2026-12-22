// Proves the harness of E6 with small texts, and measures nothing. Run it after any change here:
//
// Usage: node oracle/speed/check.mjs VSCODE DEFINITIONS [open|edit|decorations|memory|trace ...]
//
// - Each scenario runs twice, and the two have to agree.
// - Then something is made slower on purpose, inside of Monaco or of the frame, by a known time. The part that has to notice it
//   must grow by that time, and the parts that have nothing to do with it must not.
// - A trace of Chromium has to say that a sample ends after the paint of its frame, and two pictures that the letter is there.
import { Harness } from './run.mjs';
import { BUSY_PERCENT_MAX } from './settings.mjs';

const [vscode, definitions, ...asked] = process.argv.slice(2);
const wants = name => asked.length === 0 || asked.includes(name);
const harness = await Harness.open({ vscode, definitions, small: true, core: Number(process.env.E6_CORE ?? 4) });
const median = list => list.toSorted((a, b) => a - b)[Math.floor(list.length / 2)];
const sum = list => list.reduce((total, one) => total + one, 0);
let wrong = 0;
let unjudged = 0;
let busy = 0; // The most that everything else used of the computer in the runs that are compared.
const say = (good, text) => { console.log(`${good ? 'good ' : 'WRONG'} ${text}`); wrong += good ? 0 : 1; };

const variant = (scenario, more) => ({ round: 0, kind: 'code', size: '64k', state: 'new', wrap: 'on', limits: 'on', scenario, ...more });
async function run(scenario, slow) {
	const record = await harness.run(variant(scenario), slow ? { slow } : {});
	const fault = record.failed ?? record.broken;
	if (fault) { say(false, `${scenario} ${JSON.stringify(slow ?? 'as it is')}: ${fault}`); return undefined; }
	for (const [name, one] of Object.entries(record.results)) { if (one.wrong > 0) { say(false, `${name}: ${one.wrong} rows of the page are not the ones of the text`); } }
	busy = Math.max(busy, record.during ?? 100);
	return record.results;
}

// Of a list in order: what else runs in this computer only makes samples slower, so the fast ones say more.
const low = list => list.toSorted((a, b) => a - b)[Math.floor(list.length / 10)] / 1000;

// Of one scenario: what is slower, by how many milliseconds, in which results, which parts notice it and which ones do not.
const EDIT = ['typing', 'key in another place'];
const SCROLL = ['scroll of 3 rows', 'scroll of a page', 'scroll to any place'];
const DECORATE = ['add 10,000 decorations', 'replace 10,000 decorations', 'remove 10,000 decorations'];
const CASES = {
	// Few openings, and each one is long: only a lot is seen among what the computer adds.
	open: [
		{ part: 'decode', amount: 200, in: ['open'], notices: ['decode'], not: ['paint'] },
		{ part: 'open', amount: 500, in: ['open'], notices: ['call', 'work', 'shown'], not: ['paint'] },
		// Monaco paints once inside of the command, and again in the frame.
		{ part: 'view', amount: 500, in: ['open'], notices: ['work', 'shown'], not: ['paint'] },
		{ part: 'paint', amount: 500, in: ['open'], notices: ['paint', 'shown'], not: ['call'] },
		// Each line of the 1,051 of this text, once. All of it grows by more: Monaco gives its colours to the page after each
		// millisecond, so now it does that for each line.
		{ part: 'tokens', amount: 1, in: ['open'], notices: ['wholeWork', 'whole', 'settledWork', 'settled'], by: 1000, not: ['paint'] },
	],
	edit: [
		{ part: 'model', amount: 100, in: EDIT, notices: ['call', 'work', 'shown'], not: ['paint'] },
		{ part: 'view', amount: 100, in: [...EDIT, ...SCROLL], notices: ['frame', 'work', 'shown'], not: ['call', 'paint'] },
		{ part: 'paint', amount: 100, in: [...EDIT, ...SCROLL], notices: ['paint', 'shown'], not: ['call', 'frame'] },
		{ part: 'tokens', amount: 100, in: EDIT, notices: ['work', 'ready'], not: ['paint'] },
		// It can only be seen against another run, so it has to be much more than what the computer adds.
		{ part: 'late', amount: 500, in: ['typing'], notices: ['total'], not: ['call'] },
		{ part: 'scroll', amount: 100, in: SCROLL, notices: ['call', 'work', 'shown'], not: ['paint'] },
		{ part: 'collect', amount: 100, in: ['collect'], notices: ['work'], not: [] },
	],
	// Few of these too.
	decorations: [
		{ part: 'decorations', amount: 500, in: DECORATE, notices: ['call', 'work', 'shown'], not: ['paint'] },
		{ part: 'view', amount: 500, in: [...DECORATE, 'typing with 10,000 decorations', 'scroll of 3 rows with 10,000 decorations'], notices: ['frame', 'work'], not: ['paint'] },
	],
};

// All that Monaco ran in a result, also between the samples, in milliseconds.
const total = one => (sum(one.of.work) + one.outside) / 1000;

for (const [scenario, cases] of Object.entries(CASES)) {
	if (!wants(scenario)) { continue; }
	busy = 0;
	const [first, second] = [await run(scenario), await run(scenario)];
	if (!first || !second) { continue; }
	const quiet = busy < BUSY_PERCENT_MAX;
	for (const name of Object.keys(first)) {
		const apart = ([a, b]) => Math.max(a, b) / Math.min(a, b);
		const twice = [first[name], second[name]];
		say(twice[0].count === twice[1].count, `${name}: twice, ${twice.map(one => one.count).join(' and ')} samples`);
		// What the thread of the page used of its processor, by the count of Chromium. Waiting for a core is not in it.
		if (twice[0].thread) {
			const times = apart(twice.map(one => one.thread.TaskDuration));
			say(times < 1.5, `${name}: by the processor, one is ${times.toFixed(2)} times the other`);
		}
		// By the clock too, but it has the waits for a core. The protocol does not count a run in a busy computer, and nor does this.
		const times = apart(twice.map(one => low(one.of.work)));
		const text = `${name}: by the clock, one is ${times.toFixed(2)} times the other`;
		if (quiet) { say(times < 1.5, text); } else { console.log(`  ?   ${text}, NOT JUDGED: the computer was ${busy}% busy`); unjudged += 1; }
	}
	for (const one of cases) {
		const slower = await run(scenario, { part: one.part, amount: one.amount });
		if (!slower) { continue; }
		const by = one.by ?? one.amount;
		for (const name of one.in) {
			const { slow, of } = slower[name];
			const half = (part, turn) => median(of[part].filter((_, index) => slow[index] === turn)) / 1000;
			const grew = part => half(part, 1) - half(part, 0);
			for (const part of one.notices) {
				if (part === 'total') {
					const [grown, expected] = [total(slower[name]) - Math.max(total(first[name]), total(second[name])), by * sum(slow)];
					say(grown > expected * 0.7, `${name}: ${sum(slow)} times ${by} ms left for later, and all of it together grew ${grown.toFixed(0)} ms`);
				} else {
					// What happens once in a step cannot be seen twice. The rest may be: one opening writes the rows several times.
					const isOnce = ['decode', 'call', 'paint'].includes(part);
					say(grew(part) > by * 0.75 && (!isOnce || grew(part) < by * 1.6), `${name}: ${one.part} slower by ${by} ms, ${part} grew ${grew(part).toFixed(1)} ms`);
				}
			}
			for (const part of one.not) { say(Math.abs(grew(part)) < by * 0.4, `${name}: ${one.part} slower by ${by} ms, and ${part} did not notice (${grew(part).toFixed(1)} ms)`); }
		}
	}
}

if (wants('memory')) {
	const MIB = 1048576;
	const opened = results => (results.memory.opened.used - results.memory.empty.used) / MIB;
	const [first, second] = [await run('memory'), await run('memory')];
	const larger = await run('memory', { part: 'memory', amount: 40 });
	if (first && second && larger) {
		say(Math.abs(opened(first) - opened(second)) < 1, `memory: twice, ${Math.abs(opened(first) - opened(second)).toFixed(2)} MiB apart`);
		const grew = opened(larger) - opened(first);
		say(Math.abs(grew - 40) < 2, `memory: 40 MiB more, and it sees ${grew.toFixed(1)}`);
		const process = (larger.memory.opened.process.pss - first.memory.opened.process.pss) / MIB;
		say(process > 30, `memory: 40 MiB more, and the process grew ${process.toFixed(1)}`);
	}
}

if (wants('trace')) {
	const browser = await harness.page(variant('edit'), { marks: true });
	try {
		await browser.step('load');
		await browser.step('openText', { keepsText: false, compares: true });
		const picture = async () => (await browser.tell('Page.captureScreenshot', { format: 'png' })).data;
		const events = [];
		browser.on('Tracing.dataCollected', ({ value }) => events.push(...value));
		await browser.send('Tracing.start', { transferMode: 'ReportEvents', traceConfig: { includedCategories: ['devtools.timeline', 'disabled-by-default-devtools.timeline', 'blink.user_timing', 'toplevel'] } });
		const result = await browser.step('typing');
		const complete = new Promise(resolve => browser.on('Tracing.tracingComplete', resolve));
		await browser.send('Tracing.end');
		await complete;
		const marks = events.filter(({ name }) => name.startsWith('e6 ')).sort((a, b) => a.ts - b.ts);
		const { pid, tid } = marks[0];
		const own = events.filter(one => one.pid === pid && one.tid === tid && one.ph === 'X').map(one => ({ name: one.name, start: one.ts, end: one.ts + (one.dur ?? 0) }));
		let keys = 0, painted = 0, late = 0;
		let start;
		for (const { name, ts } of marks) {
			if (name === 'e6 start') { start = ts; }
			if (name !== 'e6 shown') { continue; }
			keys += 1;
			const inside = own.filter(one => one.start >= start && one.start < ts);
			const has = event => inside.some(one => one.name === event && one.end <= ts);
			painted += has('FireAnimationFrame') && has('Layout') && has('Paint') && has('Commit') ? 1 : 0;
			late += inside.some(one => ['Paint', 'Commit', 'Layout', 'UpdateLayoutTree'].includes(one.name) && one.end > ts) ? 1 : 0;
		}
		say(keys >= result.count, `trace: ${keys} keys were traced`);
		say(painted === keys, `trace: in ${painted} of ${keys}, the frame, its layout, its paint and its commit are inside of the sample`);
		say(late === 0, `trace: in ${late} of ${keys}, a paint ends after the sample`);
		// The same letter by hand, with a picture before and after.
		await browser.step('close');
		await browser.step('load');
		await browser.step('openText', { keepsText: true, compares: true });
		const before = await picture();
		const again = await picture();
		await browser.step('letter');
		say(before === again && before !== await picture(), 'pictures: two before a letter are the same, and the one after it is not');
	} finally { await browser.close(); }
}

harness.close();
if (unjudged > 0) { console.log(`${unjudged} comparisons were not judged, because the computer was busy. Run this again when it is not.`); }
console.log(wrong > 0 ? `${wrong} things are wrong.` : unjudged > 0 ? 'Nothing is wrong in the rest.' : 'Everything is as it has to be.');
process.exit(wrong > 0 ? 1 : unjudged > 0 ? 3 : 0);
