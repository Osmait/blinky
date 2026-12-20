// What every tool of the oracle needs.
import path from 'node:path';

// What the C side compares: bytes of UTF-8, and never half a letter.
export function difference(before, after) {
	const [a, b] = [Buffer.from(before), Buffer.from(after)];
	const inside = (text, at) => at < text.length && (text[at] & 0xC0) === 0x80;
	let start = 0;
	while (start < a.length && start < b.length && a[start] === b[start]) { start++; }
	while (inside(a, start) || inside(b, start)) { start--; }
	let end = 0;
	while (end < a.length - start && end < b.length - start && a[a.length - 1 - end] === b[b.length - 1 - end]) { end++; }
	while (inside(a, a.length - end) || inside(b, b.length - end)) { end--; }
	return [start, a.length - start - end, b.subarray(start, b.length - end).toString()];
}

// A module of Monaco, from a compiled copy of VS Code.
export const monaco = (vscode, file) => import(path.resolve(vscode, 'out/vs/editor', file));

// The same numbers for the same seed, below a limit.
export function random(seed) {
	let state = seed >>> 0;
	return limit => {
		state = (state + 0x6D2B79F5) >>> 0;
		let mixed = Math.imul(state ^ (state >>> 15), state | 1);
		mixed ^= mixed + Math.imul(mixed ^ (mixed >>> 7), mixed | 61);
		return ((mixed ^ (mixed >>> 14)) >>> 0) % limit;
	};
}
