// Writes `parity/recorded/given.jsonl`: the tokens that come from outside of Monaco, as the semantic ones, after edits and
// answers made by chance. Usage: node oracle/given.mjs VSCODE OUTPUT [TEXTS] [FIRST_SEED]
//
// Each line of the output is one text with its `steps`. All the places are bytes, and the last item of each step is what
// there is after it:
//   ["edit", [[start, end, text], ...], tokens]
//   ["set", edits, start, end, given, tokens]   an answer about the text that there was so many edits before
//   ["merge", start, end, colours, found]       a line whose own colours start in those bytes of it
// `tokens` and `given` have the start, the end and the value of each one. `found` has the start of each colour of the line,
// which of `colours` it is, and the value of what is over it, or zero.
//
// Three mistakes of Monaco are mended here, and `docs/DIVERGENCES.md` has them:
//   a letter written just before a token leaves its last letter out, and if another token ends there both take the letter.
//   what is after a deletion of several lines goes to the first column, if the deletion starts before all the tokens.
//   with two answers in one line, only the tokens of one are seen. All of them are read here, one answer after another.
import fs from 'node:fs';
import './page.mjs';
import { monaco, random as seeded } from './lib.mjs';

const [vscode, output, count = '300', firstSeed = '1'] = process.argv.slice(2);
const { createTextModel } = await monaco(vscode, 'test/common/testTextModel.js');
const { SparseMultilineTokens } = await monaco(vscode, 'common/tokens/sparseMultilineTokens.js');
const { SparseTokensStore } = await monaco(vscode, 'common/tokens/sparseTokensStore.js');
const { LineTokens } = await monaco(vscode, 'common/tokens/lineTokens.js');
const { LanguageIdCodec } = await monaco(vscode, 'common/services/languagesRegistry.js');
const { MetadataConsts, TokenMetadata } = await monaco(vscode, 'common/encodedTokenAttributes.js');
const { Range } = await monaco(vscode, 'common/core/range.js');

const mended = { start: 0, twice: 0, column: 0 };
let isTaken = false;
const storage = Object.getPrototypeOf(SparseMultilineTokens.create(1, new Uint32Array(0))._tokens);
const { acceptInsertText, acceptDeleteRange } = storage;
storage.acceptInsertText = function (line, character, breaks, first, last, code) {
	const word = breaks === 0 && first === 1 && /[0-9A-Za-z]/.test(String.fromCharCode(code));
	let at = -1;
	for (let i = 0; word && i < this._tokenCount; i++) {
		const [delta, start, end] = this._tokens.subarray(4 * i, 4 * i + 3);
		if (delta === line && start === character) { at = i; }
		if (delta === line && end === character) { isTaken = true; }
	}
	acceptInsertText.call(this, line, character, breaks, first, last, code);
	if (at < 0) { return; }
	mended[isTaken ? 'twice' : 'start']++;
	if (isTaken) { this._tokens[4 * at + 1]++; }
	this._tokens[4 * at + 2]++;
};
storage.acceptDeleteRange = function (shift, startLine, startCharacter, endLine, endCharacter) {
	acceptDeleteRange.call(this, 0, startLine, startCharacter, endLine, endCharacter);
	for (let i = 0; shift && i < this._tokenCount && this._tokens[4 * i] === 0; i++) {
		if (endLine > 0) { mended.column++; }
		this._tokens[4 * i + 1] += shift;
		this._tokens[4 * i + 2] += shift;
	}
};
const { acceptEdit } = SparseTokensStore.prototype;
SparseTokensStore.prototype.acceptEdit = function (...change) {
	isTaken = false;
	acceptEdit.apply(this, change);
};

const words = ['a', 'word', '7', '_', ' ', '  ', '(', ', ', 'é', '漢', '😀', '\n', '\n', '\n\n', '\n    '];
const written = ['', '', '', 'a', 'Z', '7', '_', ' ', 'é', '漢', 'two words', '\n', 'x\ny', '\n\n  '];
const bytes = text => Buffer.byteLength(text);
const codec = new LanguageIdCodec();
const total = {};

function record(seed) {
	const random = seeded(seed), pick = list => list[random(list.length)];
	const text = Array.from({ length: 5 + random(pick([20, 60, 120])) }, () => pick(words)).join('');
	const model = createTextModel(text), store = model.tokenization._semanticTokens, steps = [];
	const byte = p => bytes(model.getValueInRange(new Range(1, 1, p.lineNumber, p.column)));
	const at = (low, high) => model.validatePosition(model.getPositionAt(low + random(high - low + 1)));
	const place = (line, character) => {
		const content = model.getLineContent(line), start = model.getOffsetAt({ lineNumber: line, column: 1 });
		return bytes(model.getValue().slice(0, start + Math.min(character, content.length)));
	};
	const all = () => store._pieces.flatMap(piece => {
		const list = [];
		for (let i = 0; i < piece._tokens._tokenCount; i++) {
			const [delta, start, end, value] = piece._tokens._tokens.subarray(4 * i, 4 * i + 4);
			list.push([piece.startLineNumber + delta, start, end, value]);
		}
		return list;
	});
	const tokens = () => all().flatMap(([line, start, end, value]) => [place(line, start), place(line, end), value]);
	let asked, value = 1;
	const ask = () => { asked = { text: model.getValue(), missed: [], edits: 0, model: createTextModel(model.getValue()) }; };
	const listener = model.onDidChangeContent(event => { asked.missed.push(...event.changes); });
	ask();
	for (let step = 0; step < 24; step++) {
		const kind = random(10), size = model.getValueLength();
		if (kind < 5) {
			const edits = [];
			for (let low = 0, i = 1 + random(3); i > 0 && low <= size; i--) {
				const start = at(low, size), from = model.getOffsetAt(start);
				const end = random(2) ? start : at(from, Math.min(size, from + pick([1, 3, 12, 40])));
				const to = model.getOffsetAt(end), text = pick(written);
				if (model.getValue().slice(from, to) !== text) { edits.push({ range: Range.fromPositions(start, end), text }); }
				low = to + 1;
			}
			if (!edits.length) { continue; }
			const made = edits.map(({ range, text }) => [byte(range.getStartPosition()), byte(range.getEndPosition()), text]);
			model.applyEdits(edits);
			asked.edits++;
			steps.push(['edit', made, tokens()]);
		} else if (kind < 8) {
			const isLate = asked.edits > 0 && random(2);
			if (!isLate) { ask(); }
			const old = asked.model, length = old.getValueLength(), isWhole = isLate || random(3) === 0;
			const from = isWhole ? 0 : random(length + 1), to = isWhole ? length : from + random(length - from + 1);
			const range = Range.fromPositions(old.getPositionAt(from), old.getPositionAt(to));
			const whole = Range.fromPositions(old.validatePosition(range.getStartPosition()), old.validatePosition(range.getEndPosition()));
			const oldByte = p => bytes(old.getValueInRange(new Range(1, 1, p.lineNumber, p.column)));
			const data = [], given = [];
			let base = 0;
			for (let line = whole.startLineNumber; line <= whole.endLineNumber; line++) {
				const letters = [...old.getLineContent(line)];
				for (let i = random(3), column = letters.slice(0, i).join('').length; i < letters.length;) {
					const wide = letters.slice(i, i + 1 + random(5)), end = column + wide.join('').length;
					const inside = whole.containsRange(new Range(line, column + 1, line, end + 1));
					if (inside && random(4)) {
						base = base || line, value++;
						data.push(line - base, column, end, value);
						given.push(oldByte({ lineNumber: line, column: column + 1 }), oldByte({ lineNumber: line, column: end + 1 }), value);
					}
					const gap = letters.slice(i + wide.length, i + wide.length + random(3)).join('').length;
					i += wide.length + [...letters.slice(i + wide.length).join('').slice(0, gap)].length;
					column = letters.slice(0, i).join('').length;
				}
			}
			const pieces = data.length ? [SparseMultilineTokens.create(base, new Uint32Array(data))] : [];
			for (const change of asked.missed) {
				isTaken = false;
				for (const piece of pieces) { piece.applyEdit(change.range, change.text); }
			}
			if (isWhole) {
				// Not complete, or it would take no answer about a part.
				model.tokenization.setSemanticTokens(pieces.filter(piece => !piece.isEmpty()), false);
			} else {
				model.tokenization.setPartialSemanticTokens(whole, pieces);
			}
			steps.push(['set', asked.edits, oldByte(whole.getStartPosition()), oldByte(whole.getEndPosition()), given, tokens()]);
		} else {
			const line = 1 + random(model.getLineCount()), content = model.getLineContent(line);
			if (!content.length) { continue; }
			const starts = [0], letters = [...content];
			for (let i = 1 + random(6); i < letters.length; i += 1 + random(6)) { starts.push(letters.slice(0, i).join('').length); }
			const own = starts.flatMap((start, i) => [starts[i + 1] ?? content.length, ((i + 1) << MetadataConsts.FOREGROUND_OFFSET) >>> 0]);
			const over = all().filter(token => token[0] === line);
			const values = [0], given = [];
			for (const [, start, end, value] of over) {
				given.push(0, start, end, ((values.length << MetadataConsts.FOREGROUND_OFFSET) | MetadataConsts.SEMANTIC_USE_FOREGROUND
					| MetadataConsts.SEMANTIC_USE_BOLD | (2 << MetadataConsts.FONT_STYLE_OFFSET)) >>> 0);
				values.push(value);
			}
			const one = new SparseTokensStore(codec);
			one.set(given.length ? [SparseMultilineTokens.create(1, new Uint32Array(given))] : [], true);
			const merged = one.addSparseTokens(1, new LineTokens(new Uint32Array(own), content, codec)), found = [];
			for (let i = 0; i < merged.getCount(); i++) {
				const start = merged.getStartOffset(i), data = merged.getMetadata(i), isOver = TokenMetadata.getFontStyle(data) !== 0;
				const which = starts.findLastIndex(from => from <= start);
				found.push(bytes(content.slice(0, start)), which, isOver ? values[TokenMetadata.getForeground(data)] : 0);
			}
			steps.push(['merge', place(line, 0), place(line, content.length), starts.map(start => bytes(content.slice(0, start))), found]);
		}
		total[steps.at(-1)[0]] = (total[steps.at(-1)[0]] ?? 0) + 1;
	}
	listener.dispose();
	model.dispose();
	return { seed, text, steps };
}

const out = [];
for (let i = 0; i < Number(count); i++) { out.push(JSON.stringify(record(Number(firstSeed) + i))); }
fs.writeFileSync(output, out.join('\n') + '\n');
console.log(`${count} texts`, total, 'mended', mended);
