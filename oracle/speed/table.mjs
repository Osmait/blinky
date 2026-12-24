// The tables of E6, from the JSON that `run.mjs` wrote. It measures nothing.
//
// Usage: node oracle/speed/table.mjs INPUT.json [PART]
//
// PART is which time the tables show: `work` if nothing is said, which is the model and the view. The README has the others.
import fs from 'node:fs';

const [input, part = 'work'] = process.argv.slice(2);
if (!input) { console.error('usage: table.mjs INPUT.json [PART]'); process.exit(2); }
const { about, monaco, runs } = JSON.parse(fs.readFileSync(input, 'utf8'));

// The same as `bench/report.c`, so that both sides mean the same.
const PERCENTS = [50, 95, 99];
export function figures(samples) {
	const sorted = samples.toSorted((a, b) => a - b);
	return [...PERCENTS.map(percent => sorted[Math.floor(sorted.length * percent / 100)]), sorted.at(-1)];
}
const median = list => figures(list)[0];
// Each figure is the median of the rounds, as in `docs/benchmarks/`.
const ofRounds = rounds => rounds[0].map((_, index) => median(rounds.map(one => one[index])));

const time = micro => micro === undefined ? '' : micro >= 100000 ? `${(micro / 1e6).toFixed(2)} s` : micro >= 1000 ? `${(micro / 1000).toFixed(1)} ms` : `${micro} µs`;
const size = bytes => `${(bytes / 1048576).toFixed(1)} MiB`;
const unique = list => [...new Set(list)];

const counted = runs.filter(run => (run.counts || about.asked.small) && !run.failed && !run.broken);
const wanted = about.asked.rounds;
const rowOf = run => [run.kind, run.size, run.state, `wrap ${run.wrap}`].join(', ');

// What Monaco did not do in a run, as it was seen and not as its options say. No figure goes without it.
function less(run, result) {
	const { saw } = run;
	const list = [];
	if (!saw.tokens) { list.push('no colours'); }
	if (!saw.brackets) { list.push('no tree of brackets'); }
	if (!saw.worker) { list.push('no links and no marks of Unicode'); }
	if (saw.tokens && saw.longLines > 0) { list.push(`${saw.longLines} lines without colours`); }
	if (!saw.canFold) { list.push('no folds'); }
	const { foldingMaximumRegions } = about.settings.LIMITS[run.limits];
	if (saw.folds >= foldingMaximumRegions) { list.push(`only ${saw.folds} folds`); }
	if (run.wrap === 'on' && !saw.canWrap) { list.push('no wrapping'); }
	if (result?.cut > 0) { list.push('cut lines'); }
	return list;
}

function timesWrite(name) {
	const own = counted.filter(run => run.results[name]);
	console.log(`\n### ${name[0].toUpperCase()}${name.slice(1)}\n`);
	console.log(`| Text | ${about.asked.limits.map(one => `Limits ${one} | Monaco does less`).join(' | ')} |`);
	console.log(`| --- |${about.asked.limits.map(() => ' --- | --- |').join('')}`);
	for (const row of unique(own.map(rowOf))) {
		const cells = about.asked.limits.flatMap(limits => {
			const here = own.filter(run => rowOf(run) === row && run.limits === limits);
			if (here.length === 0) { return ['', '']; }
			const skipped = here.find(run => run.results[name].skipped);
			if (skipped) { return [skipped.results[name].skipped, '']; }
			const samples = here.map(run => run.results[name].of[part] ?? run.results[name].of.work);
			const notes = unique(here.flatMap(run => less(run, run.results[name])));
			if (here.length < wanted) { notes.push(`${here.length} rounds of ${wanted}`); }
			if (here.some(run => run.results[name].wrong > 0)) { notes.push('**the page showed something else**'); }
			if (here.some(run => run.results[name].warm?.settled === false)) { notes.push('still getting faster'); }
			const worst = Math.min(...samples.map(one => one.length)) < 100 ? ' (p99 is the worst sample)' : '';
			return [`${ofRounds(samples.map(figures)).map(time).join(' / ')}${worst}`, notes.join(', ')];
		});
		console.log(`| ${row} | ${cells.join(' | ')} |`);
	}
}

// What Monaco left for later, shared between the steps that left it.
function outsideWrite() {
	const own = counted.flatMap(run => Object.entries(run.results).filter(([, one]) => one.outside !== undefined && one.count > 0).map(([name, one]) => ({ run, name, one })));
	if (own.length === 0) { return; }
	console.log('\n### Work between the steps\n\nWhat Monaco ran after a step was over, divided by the steps. It is not in the tables of above.\n');
	console.log('| Text | Limits | Step | Work |\n| --- | --- | --- | --- |');
	for (const key of unique(own.map(({ run, name }) => `${rowOf(run)} | ${run.limits} | ${name}`))) {
		const here = own.filter(({ run, name }) => `${rowOf(run)} | ${run.limits} | ${name}` === key);
		console.log(`| ${key} | ${time(Math.round(median(here.map(({ one }) => one.outside / one.count))))} |`);
	}
}

function memoryWrite() {
	const own = counted.filter(run => run.results.memory);
	if (own.length === 0) { return; }
	console.log('\n### Memory with everything on\n');
	console.log('In use is the heap of JavaScript with its arrays, after collecting the garbage, without what the same page takes with');
	console.log('an empty document. The process also has the code of Chromium and what it paints.\n');
	if (own.some(run => !run.results.memory.forgets)) { console.log('A peak that is "not only of opening" could not start from zero when the file was opened.\n'); }
	console.log('| Text | Limits | In use | Of the text | With 10,000 decorations | Reserved | Process | Peak while opening | Monaco does less |');
	console.log('| --- | --- | --- | --- | --- | --- | --- | --- | --- |');
	for (const row of unique(own.map(run => `${rowOf(run)} | ${run.limits}`))) {
		const here = own.filter(run => `${rowOf(run)} | ${run.limits}` === row);
		const middle = value => median(here.map(run => value(run.results.memory, run)));
		console.log(`| ${row} | ${[
			size(middle(one => one.opened.used - one.empty.used)), `${middle((one, run) => (one.opened.used - one.empty.used) / run.bytes).toFixed(1)}×`,
			size(middle(one => one.full.used - one.empty.used)), size(middle(one => one.full.reserved - one.empty.reserved)),
			size(middle(one => one.full.process.pss - one.empty.process.pss)), (here.every(run => run.results.memory.forgets) ? '' : 'not only of opening: ') + size(middle(one => one.opened.process.peak - one.empty.process.resident)),
			unique(here.flatMap(run => less(run))).join(', ')].join(' | ')} |`);
	}
}

console.log('# Monaco with the data of Blinky\n');
if (about.asked.small) { console.log('**THIS IS NOT A RESULT.** It ran with `--small`, only to see that it works.\n'); }
const { versions } = about;
console.log(`VS Code ${versions.vscode} (${monaco.files} files, sha256 ${monaco.sha256.slice(0, 16)}), ${versions.chromium}, Linux ${versions.linux}, ${versions.processor}.`);
console.log(`Blinky ${versions.blinky.slice(0, 7)}${versions.changed ? ' with changes that are not committed' : ''}. ${wanted} rounds, pinned to ${about.asked.cores === 'one' ? 'one core' : 'one core for the page and two for the rest'}.`);
console.log(`Each cell is p50 / p95 / p99 / maximum of \`${part}\`, and each figure is the median of the rounds.`);
const names = unique(counted.flatMap(run => Object.keys(run.results))).filter(name => name !== 'memory');
for (const name of names) { timesWrite(name); }
outsideWrite();
memoryWrite();

const failed = runs.filter(run => run.failed);
if (failed.length > 0) {
	console.log('\n### What Monaco could not finish\n\n| Round | Text | Scenario | Limits | Why |\n| --- | --- | --- | --- | --- |');
	for (const run of failed) { console.log(`| ${run.round + 1} | ${rowOf(run)} | ${run.scenario} | ${run.limits} | ${run.failed} |`); }
}
const broken = runs.filter(run => run.broken);
if (broken.length > 0) {
	console.log('\n### Runs that never started\n\nA fault of this harness, and not of Monaco. Each one was tried again.\n\n| Round | Text | Scenario | Limits | Why |\n| --- | --- | --- | --- | --- |');
	for (const run of broken) { console.log(`| ${run.round + 1} | ${rowOf(run)} | ${run.scenario} | ${run.limits} | ${run.broken} |`); }
}
const busy = runs.filter(run => !run.counts && !run.broken);
if (busy.length > 0) { console.log(`\n${busy.length} runs ${about.asked.small ? 'would not count' : 'are not counted'}, because the computer was more than ${about.settings.BUSY_PERCENT_MAX}% busy.`); }
