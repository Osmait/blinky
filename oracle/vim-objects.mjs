// Writes `parity/recorded/vim-objects.tsv`: what Neovim does with text objects in texts made by chance, as calls with
// strings, brackets that nobody closes and tags with attributes, with what is put and inserted from a register, and with
// words of several scripts together. `vim.mjs` says how the file is.
// Usage: node oracle/vim-objects.mjs [NVIM]
//
// The one of the repository is of Neovim 0.13.0. The cases of a group do not change when another group is added.
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

const nvim = process.argv[2] ?? 'nvim';
const TEXTS = 250; // Of each group.
const KEYS = 6; // For each text.

/** A xorshift, so the cases are always the same. */
function chance(seed) {
	let state = seed;
	return count => {
		state ^= state << 13;
		state ^= state >>> 17;
		state ^= state << 5;
		return (state >>> 0) % count;
	};
}

const BRACKETS = ['()', '{}', '[]', '<>'];
const OBJECTS = ['(', ')', 'b', '{', '}', 'B', '[', ']', '<lt>', '>'];

/** Code that is nearly right: some strings have brackets, and some brackets nobody closes. */
function code(pick) {
	const words = ['a', 'b c', ' ', ', ', '\n', '\n  ', '"', '"a b"', '"("', '"}"', '\'(\'', '\'"\'', '"\\""', '\\(', 'é', '(', ')', '{', '}'];
	const text = depth => {
		let made = '';
		for (let left = 1 + pick(4); left > 0; left -= 1) {
			const pair = BRACKETS[pick(BRACKETS.length)];
			made += depth > 0 && pick(2) === 0 ? pair[0] + (pick(4) === 0 ? '' : text(depth - 1)) + pair[1] : words[pick(words.length)];
		}
		return made;
	};
	return text(3);
}

/**
 * Elements that are closed, with values that have `<`, `>` and `=>`, and names with capitals. No value has a whole tag, for Vim
 * finds it there.
 */
function page(pick) {
	const names = ['p', 'b', 'my-tag', 'Foo'];
	const attributes = ['', '', ' x', ' x="1"', ' a="b > c"', ' a = \'x<y\'', ' @click="() => go()"', '\n  v-if="a<b"',' d="/"'];
	const words = ['a', 'one two', ' ', '\n', '\n  ', 'é', '<x/>'];
	const element = depth => {
		const name = names[pick(names.length)];
		const inside = pick(6) === 0 ? '' : text(depth - 1);
		return `<${name}${attributes[pick(attributes.length)]}>${inside}</${pick(4) === 0 ? name.toUpperCase() : name}>`;
	};
	const text = depth => {
		let made = '';
		for (let left = 1 + pick(3); left > 0; left -= 1) { made += depth > 0 && pick(3) > 0 ? element(depth) : words[pick(words.length)]; }
		return made;
	};
	return text(3);
}

const one = (pick, list) => list[pick(list.length)];

/** Lines with any indentation, as the ones of `]p` have to be. */
const indented = pick => Array.from({ length: 1 + pick(4) }, () => one(pick, ['', '  ', '    ', '\t', '\t  ']) + one(pick, ['a b', 'é', 'one two', 'x']))
	.join('\n');
/** A register that is put with the indentation of the line, and where that leaves the marks and the cursor. */
function put(pick) {
	const register = Array.from({ length: 1 + pick(3) }, () => one(pick, ['', '', '  ', '      ', '\\t']) + one(pick, ['m', 'nop q', 'é', ''])).join('\\n') || 'm'; // An empty one is no register here.
	const after = one(pick, ['', '`]iX<Esc>', '`[iX<Esc>', '`[v`]d', '`[v`]y', 'j.']);
	const typed = `${one(pick, ['i', 'A', 'o', 'O'])}<C-r>${one(pick, ['<C-p>', '<C-p>', '<C-o>'])}aZ<Esc>${one(pick, ['', '', 'j.', '.'])}`;
	const plain = `"a${one(pick, ['', '', '2'])}${one(pick, [']p', '[p', ']P', 'p', 'P', 'gp', 'gP'])}${after}`;
	return `:let @a="${register}${one(pick, ['', '\\n'])}"<CR>${pick(2) === 0 ? typed : plain}`;
}
/**
 * The last insert, with its corrections, put as if it was typed again. Where undo leaves the cursor is not of the put: Neovim
 * 0.13 has another place for it than the one that wrote `vim.tsv`.
 */
function again(pick, made) {
	const keys = Array.from({ length: 1 + pick(4) }, () => one(pick, ['ab', 'one two', ' ', 'é', '<BS>', '<BS>', '<C-w>', '<C-u>', '<CR>', '<Tab>', '<C-t>',
		'<C-d>', '<C-v>065', '('])).join('');
	const areas = ['', '', '', '', 'v', 'viw', 'vj', 'v$', 'V', 'Vj'];
	const area = one(pick, made.includes('\t') ? areas : [...areas, '<C-v>j', '<C-v>l']);
	const puts = area === '' ? ['p', 'P', 'gp', 'gP', ']p', '[p'] : ['p', 'P'];
	const ends = one(pick, ['', '', '', 'iX<Esc>', '.', 'ugg0', 'u<C-r>gg0']);
	// These differ in the insert, also when they are typed by hand: CTRL-U and CTRL-W after another key that deletes, as
	// the ones of the second time with a count, and in a block, tabs, `.` and the keys of lines and of indentation.
	const isBlock = area.startsWith('<C-v>');
	const typed = (isBlock ? keys.replace(/<(CR|Tab|C-t|C-d|C-u)>/g, 'x') : keys).replace(/(?<=<(?:BS|C-w|C-u)>.*)<C-[uw]>/g, '');
	const times = /<C-[uw]>/.test(typed) ? '' : one(pick, ['', '', '2']);
	return `${one(pick, ['i', 'A', 'o'])}${typed}Z<Esc>${one(pick, ['', '', '0', 'gg0', 'G'])}${area}".${times}${one(pick, puts)}` +
		(isBlock && ends === '.' ? '' : ends);
}

/** Words of several scripts with nothing between them, and with signs of each one. */
const SCRIPTS = ['foo', 'foo', 'x', 'é', '変数', '変', 'カタ', 'ひら', '한글', 'αβ', '😀', 'x²', '¹', '⁵', '、', '「', ' ', ' ', '-', '_1'];
const scripts = pick => Array.from({ length: 1 + pick(3) }, () => Array.from({ length: 1 + pick(7) }, () => one(pick, SCRIPTS)).join('') || 'x').join('\n');
function border(pick) {
	const word = one(pick, ['foo', 'x', '変数', 'カタ', '한글', '😀', 'é', '.', '\\w\\+', '\\k\\+', '..']);
	const pattern = one(pick, [`\\<lt>${word}`, `${word}\\>`, `\\<lt>${word}\\>`, '\\<lt>', '\\>']);
	return one(pick, ['*', '*', '#', 'g*', '2*', '3*', `:%s/${pattern}/|/ge<CR>`, `:%s/${pattern}/|/ge<CR>`, `:%s/${pattern}/|/ge<CR>`]);
}

const operator = (pick, object) => ['d', 'y', 'c'].map(name => `${name}${['', '', '', '2'][pick(4)]}${object}${name === 'c' ? 'Z<Esc>' : ''}`)[pick(3)];
const around = (pick, names) => 'ia'[pick(2)] + names[pick(names.length)];
const area = (pick, names) => ['v', 'v', 'v', 'vl', 'vh', 'vj', 'V', '<C-v>'][pick(8)] + ['', '', '', '2'][pick(4)] + around(pick, names) +
	(pick(3) === 0 ? around(pick, names) : '') + ['', '', 'd', 'cZ<Esc>'][pick(4)];

const groups = {
	bracket: { seed: 523, text: code, keys: pick => operator(pick, around(pick, OBJECTS)) },
	area: { seed: 525, text: code, keys: pick => area(pick, OBJECTS) },
	tag: { seed: 524, text: page, keys: (pick, made) => {
		const keys = pick(2) === 0 ? operator(pick, around(pick, ['t'])) : area(pick, ['t']);
		// With a count Vim takes the `<y'>` of `'x<y'>` for one that is open. `docs/DIVERGENCES.md` says it.
		return /[xa]<[yb]/.test(made) ? keys.replace('2', '') : keys;
	} },
	put: { seed: 654, text: indented, keys: put },
	again: { seed: 655, text: indented, keys: again },
	border: { seed: 659, text: scripts, keys: border },
};

const cases = [];
for (const [group, { seed, text, keys }] of Object.entries(groups)) {
	const pick = chance(seed);
	for (let left = TEXTS; left > 0; left -= 1) {
		const made = text(pick);
		const lines = made.split('\n');
		for (let index = 0; index < KEYS; index += 1) {
			const row = pick(lines.length);
			const letters = [...lines[row]];
			const col = Buffer.byteLength(letters.slice(0, pick(Math.max(1, letters.length))).join(''));
			cases.push({ group, lines, row, col, keys: keys(pick, made) });
		}
	}
}

const ASKS = `
local cases = vim.json.decode(table.concat(vim.fn.readfile(vim.env.CASES), '\\n'))
local answers = {}
local function type_keys(keys) vim.api.nvim_feedkeys(vim.api.nvim_replace_termcodes(keys, true, true, true), 'xt', false) end
vim.cmd('set nosmarttab nohlsearch noincsearch commentstring=//\\\\ %s nrformats=bin,octal,hex')
vim.cmd('set nomore cmdheight=8 report=9999 shortmess+=s messagesopt=wait:0,history:500') -- No message waits for a key.
for index, case in ipairs(cases) do
  vim.cmd('enew!')
  type_keys('i<Esc>')
  -- An empty text has no lines, as an empty file. The one that this would put is a line for dd.
  if not vim.deep_equal(case.lines, { '' }) then vim.api.nvim_buf_set_lines(0, 0, -1, false, case.lines) end
  vim.api.nvim_win_set_cursor(0, { case.row + 1, case.col })
  for name in ('0123456789-abq/'):gmatch('.') do vim.fn.setreg(name, '') end
  vim.fn.setreg('"', '')
  type_keys(case.keys)
  local cursor, area, regs = vim.api.nvim_win_get_cursor(0), vim.fn.getpos('v'), {}
  for name in ('"0123-abq./'):gmatch('.') do regs[name] = { vim.fn.getreg(name), vim.fn.getregtype(name) } end
  answers[index] = { lines = vim.api.nvim_buf_get_lines(0, 0, -1, false), mode = vim.api.nvim_get_mode().mode,
    row = cursor[1] - 1, col = cursor[2], vrow = area[2] - 1, vcol = area[3] - 1, regs = regs }
  type_keys('<Esc>')
  vim.cmd('mode') -- An error that is still seen makes the next insert wait for a second.
end
vim.fn.writefile({ vim.json.encode(answers) }, vim.env.ANSWERS)
vim.cmd('qa!')
`;

function ask() {
	const folder = fs.mkdtempSync(path.join(process.env.ORACLE_FOLDER ?? os.tmpdir(), 'vim-objects-'));
	const file = name => path.join(folder, name);
	try {
		fs.writeFileSync(file('asks.lua'), ASKS);
		fs.writeFileSync(file('cases.json'), JSON.stringify(cases));
		spawnSync(nvim, ['--clean', '--noplugin', '--headless', '-n', '-i', 'NONE', '-S', file('asks.lua')], {
			env: { ...process.env, CASES: file('cases.json'), ANSWERS: file('answers.json') }, stdio: 'ignore', timeout: 180000
		});
		// A special key is a byte that starts no letter. It is written as in `vim.mjs`.
		const answers = fs.readFileSync(file('answers.json'), 'latin1').replace(/[\xc2-\xdf].|[\xe0-\xef]..|[\xf0-\xf4]...|\x80/g, letter => (letter === '\x80' ? '<80>' : letter));
		return JSON.parse(Buffer.from(answers, 'latin1').toString('utf8'));
	} finally {
		fs.rmSync(folder, { recursive: true });
	}
}

const escaped = text => text.replace(/[\\\t\n\r\x00-\x1f]/g, letter => ({ '\\': '\\\\', '\t': '\\t', '\n': '\\n', '\r': '\\r' })[letter] ??
	`\\x${letter.charCodeAt(0).toString(16).padStart(2, '0')}`);

const lines = ['setup\t'];
const texts = new Map();
const number = text => {
	const key = text.map(escaped).join('\t');
	if (!texts.has(key)) {
		texts.set(key, texts.size);
		lines.push(`text\t${key}`);
	}
	return texts.get(key);
};
for (const [index, want] of ask().entries()) {
	const one = cases[index];
	const text = number(one.lines);
	const after = number(want.lines);
	const registers = Object.entries(want.regs).filter(([, [has, kind]]) => has !== '' || kind.startsWith('V') || kind.startsWith('\x16'));
	lines.push(['case', one.group, text, one.row, one.col, 0, '-', escaped(one.keys), '|', escaped(want.mode), '-', want.row, want.col, want.vrow, want.vcol, '',
		after === text ? '=' : after, ...registers.map(([name, [has, kind]]) => `${name}${escaped(kind)}:${escaped(has)}`).sort()].join('\t'));
}
fs.writeFileSync('parity/recorded/vim-objects.tsv', lines.join('\n') + '\n');
console.log(`vim-objects.tsv: ${cases.length} cases`);
