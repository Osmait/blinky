// Monaco and Blinky side by side, from the JSON of `run.mjs` and the lines of `bench/scenarios.c`. It measures nothing.
//
// Usage: node oracle/speed/against.mjs MONACO.json BLINKY.jsonl
//
// Each line of the second file is one run: `round`, and `out`, which is what the program wrote. The time of Monaco is `work`, as the README says.
import fs from 'node:fs';

const [monacoFile, blinkyFile] = process.argv.slice(2);
if (!blinkyFile) { console.error('usage: against.mjs MONACO.json BLINKY.jsonl'); process.exit(2); }
const { about, runs } = JSON.parse(fs.readFileSync(monacoFile, 'utf8'));

// The same as `bench/report.c`.
const PERCENTS = [50, 95, 99];
const figures = samples => {
	const sorted = samples.toSorted((a, b) => a - b);
	return [...PERCENTS.map(percent => sorted[Math.floor(sorted.length * percent / 100)]), sorted.at(-1)];
};
const median = list => figures(list)[0];
const ofRounds = rounds => rounds[0].map((_, index) => median(rounds.map(one => one[index])));

// How `bench/scenarios.c` calls the ones that have another name here.
const sameName = {
	'scroll anywhere': 'scroll to any place',
	'10,000 decorations, put': 'add 10,000 decorations',
	'10,000 decorations, others': 'replace 10,000 decorations',
	'10,000 decorations, taken out': 'remove 10,000 decorations',
};

// Of Blinky: { 'code 52000l wrap off, new': { typing: [[p50, p95, p99, max] of each round] } }, in microseconds.
const blinky = {};
for (const line of fs.readFileSync(blinkyFile, 'utf8').split('\n').filter(Boolean)) {
	for (const row of JSON.parse(line).out.split('\n')) {
		const [what, text, , state, said, ...numbers] = row.split('\t');
		if (what !== 'time') { continue; }
		const name = sameName[said] ?? said;
		((blinky[`${text}, ${state}`] ??= {})[name] ??= []).push(numbers.map(number => Number(number) / 1000));
	}
}

const counted = runs.filter(run => run.counts && !run.failed && !run.broken);
const names = [...new Set(counted.flatMap(run => Object.keys(run.results)))];
const milliseconds = micro => (micro / 1000).toFixed(micro >= 100000 ? 0 : 2);
const known = new Set();
for (const name of names) {
	const rows = [];
	for (const [text, own] of Object.entries(blinky)) {
		if (!own[name]) { continue; }
		for (const limits of about.asked.limits) {
			const here = counted.filter(run => `${run.kind} ${run.size} wrap ${run.wrap}, ${run.state}` === text
				&& run.limits === limits && run.results[name]?.of?.work);
			if (here.length === 0) { continue; }
			known.add(name);
			const theirs = ofRounds(here.map(run => figures(run.results[name].of.work)));
			const ours = ofRounds(own[name]);
			const times = theirs.map((number, index) => `${(number / ours[index]).toFixed(1)}×`);
			const rounds = here.length === own[name].length ? '' : ` (${here.length} rounds against ${own[name].length})`;
			rows.push(`| ${text}, limits ${limits}${rounds} | ${theirs.slice(0, 3).map(milliseconds).join(' / ')} | `
				+ `${ours.slice(0, 3).map(milliseconds).join(' / ')} | ${times.slice(0, 3).join(' / ')} |`);
		}
	}
	if (rows.length === 0) { continue; }
	console.log(`\n### ${name[0].toUpperCase()}${name.slice(1)}\n`);
	console.log('| Text | Monaco, ms | Blinky, ms | Times faster |\n| --- | --- | --- | --- |');
	console.log(rows.join('\n'));
}
// A name that only one side has is not a comparison, and nobody should think that it was one.
const alone = [...new Set([...names, ...Object.values(blinky).flatMap(Object.keys)])].filter(name => !known.has(name));
if (alone.length > 0) { console.log(`\nOnly on one side: ${alone.join(', ')}.`); }
