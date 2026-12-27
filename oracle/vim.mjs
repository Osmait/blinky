// Writes `parity/recorded/vim.tsv` and `parity/recorded/vim-codemirror.tsv`: what Neovim 0.12.5 does with some keys.
// Usage: node oracle/vim.mjs LIBEDITOR [ANSWERS]
//
// Neovim is not asked here. `tests/vim/diff` of libeditor, of the same owner, has what it answered: `oracle.lua` made
// the cases, over texts and commands taken by chance, and `cm5_extract.py` took the ones of the tests of CodeMirror 5, which
// has the MIT license, as `THIRD_PARTY_NOTICES.md` says. Nobody kept what Neovim answers to those: `oracle.sh` asks it,
// ANSWERS is what it wrote, and only then the second file is written. The one of the repository is of Neovim 0.13.0.
//
// Since 0.13 an undo goes back to where the command was typed. The 102 cases of the first file that end in another way for it
// were asked to 0.13.0 again, on December 27, 2026, and have its answer, and so do 26 with a `.` after an arrow of an insert
// or after an area, whose keys it types again: who writes the file from libeditor loses them.
//
// Fields are between tabs. In them `\t`, `\n`, `\r`, `\\` and `\xNN` are a letter. A line is one of these:
//
//   text   LINES...                 A text. They are numbered as they come, from 0.
//   setup  LINES...                 Lines of `:` that go first.
//   case   GROUP TEXT ROW COLUMN SETUP WINDOW KEYS... | MODE TOP ROW COLUMN VISUAL_ROW VISUAL_COLUMN LINE AFTER REGISTERS...
//
// WINDOW is `80x24`, or `-` if there is none. After `|` comes how it all is at the end. AFTER is a text, or `=`. Each
// register is its name, what it has (`v`, `V`, or CTRL-V and a width), `:` and its text. The ones that nobody wrote
// are not there. `:` is only there if the keys typed it, because Neovim does not empty it between two cases.
import fs from 'node:fs';
import path from 'node:path';

const [source, answers] = process.argv.slice(2);
const folder = path.join(source, 'tests/vim/diff');
const NEVER = '\\%^\\%$x'; // What the search has before each case. It matches nothing.

const escaped = text => text.replace(/[\\\t\n\r\x00-\x1f]/g, letter => ({ '\\': '\\\\', '\t': '\\t', '\n': '\\n', '\r': '\\r' })[letter] ??
	`\\x${letter.charCodeAt(0).toString(16).padStart(2, '0')}`);

/** What a case is about: the first one that it has. */
function group({ keys, setup = [], layout }) {
	const all = setup.join('\n');
	if (all.includes('surroundstyle')) { return 'surround'; }
	if (all.includes('(comment)')) { return 'comment'; }
	if (layout || all.includes('so=')) { return 'screen'; }
	if (/map /.test(all) || /:\w*map /.test(keys)) { return 'mapping'; }
	if (/:/.test(keys)) { return 'ex'; }
	if (/[/?]|gn|gN|[*#nN]/.test(keys)) { return 'search'; }
	if (/q|@/.test(keys)) { return 'macro'; }
	if (/v|V|<C-v>/.test(keys)) { return 'visual'; }
	if (/[iaoIAOcCsSR]/.test(keys)) { return 'insert'; }
	return 'normal';
}

function registers({ keys }, { regs }) {
	const written = [];
	for (const name of ['"', '0', '1', '2', '3', '-', 'a', 'b', 'q', '.', '/', ':']) {
		let [text, kind] = regs[name] ?? ['', ''];
		if (name === ':') {
			const colon = keys.indexOf(':');
			if (colon < 0 || !keys.slice(colon).includes('<CR>') || !keys.includes(text)) { continue; }
		} else if (text === '' && !kind.startsWith('V') && !kind.startsWith('\x16') || name === '/' && text === NEVER) {
			continue;
		}
		written.push(`${name}${escaped(kind)}:${escaped(text)}`);
	}
	return written;
}

function write(name, cases, window) {
	const lines = [];
	const known = { text: new Map(), setup: new Map() };
	const number = (kind, list) => {
		const key = list.map(escaped).join('\t');
		if (!known[kind].has(key)) {
			known[kind].set(key, known[kind].size);
			lines.push(`${kind}\t${key}`);
		}
		return known[kind].get(key);
	};
	for (const { case: asked, want } of cases) {
		const { setup = [], steps = [], layout } = asked;
		const text = number('text', asked.lines);
		const after = number('text', want.lines);
		const keys = steps.length > 1 ? steps : [asked.keys];
		const place = [text, asked.row, asked.col, number('setup', setup), layout ? `${layout.cols}x${layout.rows}` : window];
		const end = [escaped(want.mode), want.top ?? '-', want.row, want.col, want.vrow, want.vcol, escaped(want.cmdline ?? '')];
		lines.push(['case', group(asked), ...place, ...keys.map(one => one === '|' ? '\\x7c' : escaped(one)), '|', ...end, after === text ? '=' : after,
			...registers(asked, want)].join('\t'));
	}
	fs.writeFileSync(`parity/recorded/${name}`, lines.join('\n') + '\n');
	console.log(`${name}: ${cases.length} cases`);
}

const read = name => JSON.parse(fs.readFileSync(path.join(folder, name), 'utf8')).cases;
write('vim.tsv', read('corpus.json'), '-');
if (answers) {
	const { results } = JSON.parse(fs.readFileSync(answers, 'utf8'));
	const cases = read('cm5_corpus.json').map((asked, index) => ({ case: asked, want: results[index] }));
	// Neovim had its own window of 80 columns and 24 lines, and two are not of the text.
	write('vim-codemirror.tsv', cases.filter(({ want }) => !want.error), '80x22');
}
