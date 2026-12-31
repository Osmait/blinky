// Writes cases that nobody has seen: what Neovim does with commands made by chance. `cmake/night.cmake` plays them, and
// what is not the same is an error or a line of `docs/DIVERGENCES.md`. `vim.mjs` says how the file is.
// Usage: node oracle/vim-night.mjs FILE SEED CASES [NVIM]
//
// The same seed gives the same cases. A case that shows an error goes to `tests/vim/`, as a test of its own.
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { odd } from './odd.mjs';

const [file, seed, count, nvim = 'nvim'] = process.argv.slice(2);

/** A xorshift, so the cases of a seed are always the same. */
let state = Number(seed) * 2654435761 | 1;
const pick = limit => {
	state ^= state << 13;
	state ^= state >>> 17;
	state ^= state << 5;
	return (state >>> 0) % limit;
};
const one = list => list[pick(list.length)];
/** Most of the times nothing. */
const maybe = (times, make) => pick(times) === 0 ? make() : '';
const many = (most, make) => Array.from({ length: 1 + pick(most) }, make).join('');

// The text ---------------------------------------------------------------------------------------

const WORDS = ['one', 'two', 'a', 'foo_bar', 'x1', '-7', '09', '0x1f', 'é', 'ñandú', '日本', '...', '==', ';', ',', '"a b"', '\'c\'', '(', ')', '(a, b)',
	'{', '}', '[1]', '#define X(a)', '#if (a)', '<p>', '</p>', 'end.', 'Yes!', '\\', '/', '#', '*'];
/** A `\r` is part of how a line ends here, and a letter for Vim. */
const ODD = odd.map(({ text }) => text).filter(text => !text.includes('\r'));
const ODD_WORDS = ODD.filter(text => !text.includes('\n'));
const ODD_LINES = ODD.filter(text => text.includes('\n')).map(text => text.replace(/\n$/, '').split('\n'));
const word = () => one(pick(4) === 0 ? ODD_WORDS : WORDS);
const line = () => maybe(5, () => one(['  ', '\t', '    ', ' '])) + Array.from({ length: pick(6) }, word).join(one([' ', ' ', '', '  '])) +
	maybe(9, () => one([' ', '\t', '  ']));
/** An empty last line is the end of the file for Vim, and a line of its own here. */
const text = () => {
	const lines = Array.from({ length: 1 + pick(7) }, () => pick(6) === 0 ? '' : line());
	if (pick(5) === 0) { lines.splice(pick(lines.length + 1), 0, ...one(ODD_LINES)); }
	if (lines.at(-1) === '') { lines.push('end'); }
	return lines;
};

// The keys ---------------------------------------------------------------------------------------

const number = () => maybe(4, () => `${1 + pick(4)}`);
const letter = () => one(['a', 'o', 'e', ' ', '(', '"', 'é', ',', '1']);
const LONELY = ['h', 'l', 'j', 'k', 'w', 'b', 'e', 'ge', 'W', 'B', 'E', 'gE', '0', '^', '$', 'g_', '|', '+', '-', '_', 'G', 'gg', '{', '}', '(', ')', '%', ';', ',', 'n', 'N', '*', '#', 'g*', '[(', ']}', 'go', 'gj', 'gk', 'gm'];
/** `10` would be a count, and not a motion. */
const counted = make => { const to = make(); return to === '0' ? to : number() + to; };
/** Also one of several code points. Not for `r`: `letter-repeat`. */
const sought = () => pick(4) === 0 ? one(['e\u0301', '👍🏽', '👍', '🇪🇸', '👨\u200d👩\u200d👧']) : letter();
const motion = () => pick(5) === 0 ? one(['f', 'F', 't', 'T']) + sought() : pick(14) === 0 ? one(['/', '?']) + pattern() + '<CR>' :
	pick(20) === 0 ? one(['`', '\'']) + one(['a', '`', '[', ']', '<lt>', '>', '{', '}', '(', ')']) : one(LONELY);
const object = () => one(['i', 'a']) + one(['w', 'W', 's', 'p', '"', '\'', '`', '(', ')', 'b', '{', 'B', '[', '<lt>', 't']);
/** With a sign of the command inside of brackets, a `[` that nobody closes, and what says of the case anywhere. */
const SIGNED = ['[^/]*$', '[/a]', '[]/]', '[^]/?]\\+', '[a-/]', '[[:punct:]/]', 'a[1', 'a[x-1', '[o-a\\|e', '\\_[z-a', '[1-\\]]', 'e$\\c', '\\cO', 'one\\C$', '\\V\\[/]', '\\M[/'];
/** The letter 10 is in all of these, and none takes a line break. */
const CONTROLS = ['[[:cntrl:]]', '[\\x00-\\x1f]', '[\\t- ]', '[^\\x0a]\\+', '\\%x0a', '[^[:cntrl:]]', '[\\d10a]'];
const pattern = () => one(['a', 'o', 'one', '\\w\\+', '^', '$', '\\<lt>\\w', '[aeo]', '.', '\\s*$', 'x*', '\\d\\+', '\\(o\\)\\(.\\)', 'é', ',', '^\\s*',
	'\\v', '\\c', '\\g', '\\j\\|\\0', '\\%#=1o', 'o\\%C', 'o\\{,2000}', '.\\{1001,}',
	...SIGNED, ...CONTROLS]);
/** What takes the end of a line, or sees the line before, beside what is only at the start of something: it is of the text as it is written. */
const joining = () => one(['\\n\\|^ *', '^\\n', '^\\s*\\n', '^\\w\\n\\|^o', '\\n\\|\\<lt>o', '\\<lt>\\w\\|\\n', 'e\\n\\|\\<lt>', '\\(^o.*\\)\\@<lt>=e\\|\\n', '\\(Z\\)\\@<lt>!o\\|\\n',
	'o\\|\\(Z.*\\n\\)\\@<lt>=[ae]', 'o\\|\\(o.*\\n\\)\\@<lt>!a']);
/** Several words, each one whole or up to one of its ends. */
const whole = () => Array.from({ length: 1 + pick(4) }, () => one(['\\<lt>', '\\<lt>', '']) + one(['one', 'two', 'a', '\\w\\+', '日本', 'é', '\\k\\+', '.']) + one(['\\>', '\\>', '']))
	.join(one(['\\|', '\\|', '\\s*', '\\s\\+', '.']));
const broken = () => one(['\\n', '.\\n', '^.*\\n', '\\w\\+\\n', 'e\\_s*', '\\n\\n', '\\w\\_.', 'o\\n\\ze', '\\w\\+\\ze\\n', '\\_.\\+', '^\\n', '\\w\\n\\=', '\\w\\zs\\W*\\n']);
/** For `:s`. What `gn` takes may end in a line break too, and that is below. */
const replaced = () => maybe(12, () => '\\n') || pattern();
const other = () => pick(6) === 0 ? one(['\\U&', '\\L&', '\\u&', '\\l&', '\\L\\u&', '\\U&\\E&']) :
	one(['', 'Z', '&&', '\\r', '<lt>&>', 'é', '~', '-']);
const typed = () => many(4, () => pick(5) === 0 ? one(['<BS>', '<C-w>', '<C-u>', '<CR>', '<Tab>', '<C-t>', '<C-d>', '<Left>', '<Right>', '<Up>', '<Down>', '<Del>',
	'<C-r>"', '<C-r>a', '<C-y>', '<C-e>', '<C-o>x', '<C-o>w', '<Home>', '<End>', '<C-g>j', '<C-g>k', '<C-g>j', '<C-Home>', '<C-End>']) : one(['Z', 'one two', '(', ')', ' ', 'é', '9', ','])) + '<Esc>';
/** Words for a line that is broken. */
const worded = () => pick(4) === 0 ? one(['<BS>', '<C-w>', '<C-u>', '<CR>', '<Tab>', '<Left>', '<C-r>"', '<C-t>', '/']) :
	one([' one two', ' é ñandú x', 'three four ', ' 日本 a', 'a  b', ' foo(a, b) ', ' ', ' // x yy', ' */ z ']);
/** Without the keys of `block-insert-live`, and without a dot in both: after `ca[` where there is none, these are commands. */
const plain = () => many(3, () => one(['Z', 'one two', '(', ' ', 'é', '9', '<BS>'])) + '<Esc>';
const register = () => maybe(6, () => `"${one(['a', 'A', 'b', '_', '0', '1', '-', '"'])}`);
const operator = () => one(['d', 'd', 'c', 'y', 'g~', 'gu', 'gU', '>', '<lt>', 'g?', 'gJ', 'J']);
const TWICE = { 'g~': 'g~~', gu: 'guu', gU: 'gUU', 'g?': 'g??' };
/** What Vim skips after a range, as in `:'<,'>%d`, and a comment, also with a `|` in it. */
const skipped = () => one(['', '', '', '', '', '', '', '%', '.,$', '3', '\'a', '%,2']);
const note = () => one(['', '', '', '', '', '', '', ' "x', ' "x | d', '"x|d']);
const range = () => one(['', '', '%', '1,2', '.,$', '2', '$', '.,.+1', '\'a,.', '2,$', '\'{,\'}', '.,\')']);
/** Before the sign of a pattern. */
const blanks = () => maybe(4, () => one([' ', '  ']));
const small = () => one(['d', 'x', 'dw', 'A;<Esc>', 'I-<Esc>', '~', 'J', 'yyp', 'dd', '>>', 'D', 'rZ']);

const kinds = [
	[14, () => counted(motion)],
	[14, () => {
		const name = operator();
		if (name === 'J' || name === 'gJ') { return number() + name; }
		const to = pick(4) === 0 ? TWICE[name]?.slice(name.length) ?? name : pick(2) === 0 ? object() : counted(motion);
		// `g??` is of the line, and the pattern of a search after it would be an insert that nobody ends.
		const apart = name === 'g?' ? to.replace(/^(\d*)\?(?=.)/, '$1/') : to;
		return register() + number() + name + maybe(9, () => one(['v', 'V', '<C-v>'])) + apart + (name === 'c' ? typed() : '');
	}],
	[8, () => register() + number() + one(['x', 'X', 'D', 'Y', 'p', 'P', 'gp', 'gP', ']p', '~', `r${letter()}`, '<C-a>', '<C-x>', '.', '.', '&'])],
	[8, () => number() + one(['i', 'a', 'I', 'A', 'o', 'O', 'gI', 'gi', 's', 'S', 'C', 'R']) + typed()],
	[8, () => {
		const area = one(['v', 'V', '<C-v>']) + many(3, () => pick(4) === 0 ? object() : pick(8) === 0 ? one(['o', 'O']) : counted(motion));
		return area + pick(8) === 0 ? area : area + register() + one(['d', 'y', 'x', 'p', 'P', '~', 'u', 'U', '>', '<lt>', 'J', 'gJ', `r${letter()}`, 'D', 'X', 'Y', '<Esc>', '<Esc>gvd',
			'<C-a>', 'g<C-a>', `c${typed()}`, `I${plain()}`, `A${plain()}`, `s${typed()}`]);
	}],
	// In Visual mode `$` goes after the last letter, and the next motion starts there.
	[2, () => `${one(['', '', 'j'])}${one(['v', 'V', '<C-v>'])}$${pick(2) === 0 ? one(['%', '%', '%%', 'l%']) : pick(4) === 0 ? object() : counted(motion)}${one(['d', 'y', 'd', '~', 'J', '<Esc>x'])}`],
	// What `.` types again: the keys of an area, and the arrows of an insert.
	[4, () => (pick(2) === 0 ? one(['v', 'V', '<C-v>']) + many(2, () => pick(3) === 0 ? object() : counted(motion)) +
		register() + one(['d', 'x', 'D', 'X', 'p', '~', 'U', '>', 'J', `r${letter()}`, 'g<C-a>', `c${typed()}`, `S${plain()}`, `R${plain()}`, `C${plain()}`]) :
		number() + one(['i', 'a', 'A', 'o', 'cw', 'R']) + typed()) + maybe(2, () => counted(motion)) + one(['.', '.', '..', '.u'])],
	[4, () => one(['u', 'u', '<C-r>', 'uu', 'uu<C-r>', 'u<C-r>', '2u', 'ugg<C-r>', 'uG<C-r>'])],
	[2, () => one(['U', 'U', 'UU', '3U', 'GU', 'Uu', 'U.', 'g-', 'g+', '2g-', 'g-g+', 'g-g-g+', ':earlier<CR>', ':later<CR>', ':earlier 2<CR>', ':later 2|earlier<CR>', ':earlier 1d<CR>', ':later 1h<CR>'])],
	[6, () => {
		const what = replaced();
		const by = what === '\\n' ? other().replaceAll('&', 'Z') : other(); // `last-break`.
		return `:${range()}s${blanks()}/${what}/${by}/${one(['', 'g', '', 'g', 'gi', 'n'])}${note()}<CR>`;
	}],
	[3, () => `:${range()}s/${whole()}/${other()}/${one(['', 'g'])}<CR>`],
	[2, () => `:${range()}s/${joining()}/${one(['Z', '', '-', '\\r', 'Z\\r', 'o'])}/${one(['', 'g', 'g', 'g'])}<CR>`],
	[1, () => `:${range()}s/${joining()}/${one(['Z', '', '-', '\\r'])}/${one(['c', 'gc', 'gc'])}<CR>${many(3, () => 'y')}a<Esc>`],
	[1, () => `${one(['/', '?'])}${whole()}<CR>${one(['', 'x', 'dgn', 'n'])}`],
	[3, () => `:${one(['1,2', '2,3', '1,$'])}${skipped()}${one(['d', 's/o/X/', 'g/o/d', '>', 'j', 't.'])}${note()}<CR>`],
	[3, () => `:${range()}${one(['d', 'y', 'j', '>', '<lt>', 't.', 't0', 'm0', 'm$', 'sort', 'sort!', 'sort u', 'sort n', 'sort /o\\|a/', 'sort! #o\\|\\d# r', 'sort ,o,u', 'j!', 'd a', 'y b', 'normal! x'])}${note()}<CR>`],
	[3, () => `:${one(['g', 'v', 'g'])}/${pattern()}/${one(['d', 't.', 'm0', 's/o/0/', 'j', 'normal! A;', 'normal! A ', 'normal! I# ', 's/$/ ', 'd ', 'y A', '>', 'put', 'put! a', 'iput b'])}<CR>`],
	// Tabs of another width. The indentation of the next cases is not of it: each one has its options.
	[2, () => `:${one(['', '', '1,2', '.', '.,$', '3'])}ret${one(['', 'ab', 'ab!', 'ab!'])}${one(['', ' 4', ' 2', ' 3', ' -indentonly', ' -indentonly 4', ' 0', ' 4x'])}<CR>`],
	[1, () => `:${one(['s/ /\\t/g', 's/^/\\t /', '%s/ /\\t/', '%s/^/  \\t/'])}<CR>`],
	[3, () => `${maybe(2, () => `/${one(['a', 'e', 'two', '\\w'])}<CR>`)}:${one(['', '%'])}s/${one(['o', 'a', 'n'])}/${one(['Z', '', '[~]', '\\0~'])}/<CR>${many(3, () => one([
		':&&<CR>', 'j&', 'g&', ':%s/~/Q/<CR>', ':s/[~]/=/<CR>', ':s/e/<lt>~>/<CR>', ':%s\\/Z/<CR>', ':%s\\&-&<CR>', ':g\\/d<CR>', ':g\\&s//~/<CR>', 'gg:\\/d<CR>',
		'gg:\\&d<CR>', ':s~e~\\~~<CR>', ':s&e&\\&&<CR>', ':s \\e\\Q\\<CR>', 'u']))}`],
	[1, () => `:%s/${one(['a', 'o', 'e'])}/${other()}/gc<CR>${many(3, () => one(['n', 'y']))}<C-\\>${one(['<C-n>', '<C-g>', 'y', 'n'])}${one(['x', ''])}<Esc>`],
	[1, () => `:let @/=${one([`'o\\|a'`, '"o\\\\|a"', `'a|b'`])}<CR>${one(['n', 'nx', ':s//X/<CR>'])}`],
	// Values that a dot joins, alone and in the place of a match. Without what ours refuses: that is E15 and no change.
	[2, () => {
		const value = ofMatch => one([`'x'`, `'a''b'`, `'x\\'`, `"a\\"b"`, `"\\x41\\t"`, `'o|a'`, `''`, `'7'`, '-5', '@a', '@"', '@@', ...ofMatch ? ['submatch(0)', 'submatch(0)', 'submatch(1)'] : []]);
		const joined = ofMatch => value(ofMatch) + many(2, () => one([' . ', '..', ' .. ']) + value(ofMatch));
		return pick(2) === 0 ?
			`:let @${one(['a', 'b', '"'])}${one(['=', ' = ', '.='])}${joined(false)}${one(['', '', ' "o', '|d', '|s/o/Z/'])}<CR>${one(['"aP', '"bp', 'P', ''])}` :
			`:${range()}s/${one(['o', '\\(\\w\\)', '\\w\\+', 'e'])}/\\=${joined(true)}/${one(['', 'g'])}<CR>${one(['', '', ':s/e/[~]/<CR>', ':s/~/Q/<CR>', ':s/t/~/<CR>:&&<CR>'])}`;
	}],
	// Keys of two parts: what CTRL-X completes, without the ones that find names of files and lines, and CTRL-\ CTRL-N, which leaves any mode.
	[2, () => `${one(['A', 'i', 'o', 'cw', 'R', '2A'])}${one(['one', ' x', ''])}<C-x>${one(['<C-o>', '<C-u>', '<C-t>', '<C-d>', '<C-k>', '<C-e>', '<C-w>', '<BS>', 's', 'a'])}${typed()}${one(['', '.', 'j.'])}`],
	[2, () => `${one(['ione', 'A;', '2ix', 'Rab', 'v', 'vw', 'Vj', '<C-v>j', 'd', '3', '"ay', 'f', 'r', ':s/o/Z/', '/one', 'ix<C-o>', 'gg', ''])}<C-\\>${one(['<C-n>', '<C-n>', '<C-g>'])}${one(['x', 'dd', '.', 'p'])}`],
	// An indented line that is opened and left with nothing, and then the line of `U`.
	[1, () => `:s/^/${one(['\\t', '  '])}/<CR>${maybe(2, () => 'x')}${one(['o', 'O', 'A<CR>', '2o'])}${one(['', '', 'x', 'x<BS>'])}<Esc>${one(['', 'j', 'k'])}${one(['U', 'UU'])}`],
	[1, () => `:set ${one(['ts=4', 'ts=3', 'et', 'noet', 'nowrap', 'nu'])}<CR>`],
	// Lines that are broken while they are typed. The width stays for the next keys, and `///` is not in the texts.
	[3, () => `:set tw=${one(['5', '9', '12', '20'])}${one(['', '', ' fo+=r', ' fo+=ro', ' fo+=l', ' fo-=t', ' fo=c', ' noai', ' et sw=2'])}<CR>${maybe(3, small)}` +
		`${number()}${one(['A', 'i', 'a', 'o', 'O', 'I', 'cw', 'cc', 'S'])}${maybe(3, () => one(['// ', '/* ', '  * ', '(']))}${many(3, worded)}<Esc>${maybe(3, () => one(['.', 'j.', 'ugg0.', '`[', '`]', 'gi<Esc>']))}`],
	// Paragraphs that are joined and broken again. All of the lines are comments or none is: `wrap-comment`.
	[4, () => `:set tw=${one(['5', '9', '12', '20', '40'])}${one(['', '', '', ' fo-=q', ' js', ' noai', ' et sw=2', ' noet ts=4'])}<CR>` +
		`${maybe(4, () => one([':%s/^/\\/\\/ /<CR>', ':%s/^/ * /<CR>', ':%s/^\\s*/  /<CR>', ':%s/^\\s*//<CR>']))}${number()}` +
		`${one(['gww', 'gwgw', 'gwip', 'gwap', 'gwG', 'gwj', 'gwk', 'gw}', 'gw{', 'gwgg', 'Vgw', 'vjgw', 'Vipgw', '<C-v>jgw'])}` +
		`${maybe(3, () => one(['`.', '`[', '`]', 'j', 'g;', 'x']))}`],
	// A register in lines of its own, and the last insert.
	[3, () => `:${one(['', '', '0', '$', '1', '.,$', '-', '2'])}${one(['put', 'put', 'iput', 'pu'])}${one(['', '', '!'])}${one(['', ' a', ' b', ' "', ' 0', ' 1', ' -', ' _', ' .', ' :', ' /'])}<CR>`],
	[2, () => `q${one(['a', 'b'])}${small()}${maybe(2, () => 'j')}q${maybe(4, () => '99') || number()}@${one(['a', 'b', '@'])}<Esc>`],
	// What runs again inside of another command, and the last insert as commands.
	[2, () => `:s/${one(['a', 'o', 'e', '\\w'])}/${one(['Z', '&&', '-'])}/<CR>${maybe(2, () => 'j')}${one(['@:', '2@:', '@:@@', ':norm @:<CR>', ':%norm @:<CR>', ':g/o/norm @:<CR>', ':.,$norm j@:<CR>', ':norm @:<CR>@:'])}` +
		maybe(3, () => 'G":p')],
	[1, () => `${one(['i', 'a', 'o', 'O'])}${one(['x', 'dw', '2x', 'j', 'x<BS>dw', 'p', '~'])}<Esc>${maybe(2, () => counted(motion))}${number()}@.${maybe(3, () => '@@')}<Esc>`],
	// A mapping of a digit is not for the ones of a count.
	[1, () => `:noremap ${one(['0', '0', '01', '1'])} ${one(['^', '$', 'x', 'w'])}<CR>${many(3, () => one(['10l', '20h', '0', 'd10l', '10x', 'V10jy', '2d0', '100G', 'f0', '10j', '"a10x', 'y0']))}<Esc>`],
	// After CTRL-O, keys that insert too, with a CTRL-O of their own: the insert around them goes on. With two inserts of
	// theirs, Neovim forgets now and then that the one around was at the end of its line.
	[4, () => {
		const moves = () => maybe(2, () => many(2, () => one(['x', 'w', 'D', '$', '0', 'j', 'gg', '~', 'dw', 'fo', 'p', 'yiw', 'J', 'ge', 'h', 'l', 'g~w'])));
		const insert = () => one(['i', 'a', 'A', 'I', 'o', 'O', 'cw', 's', 'C', 'R', 'cc']) + one(['x', 'xy', 'x ']) +
			one(['', '', '<C-v><Esc>', `<C-v><C-o>${one(['w', '', 'zz', 'xy', 'fZy', 'ly', '0', 'jx', 'x', '$', 'p', '~'])}`]);
		const outside = one(['i', 'i', 'a', 'A', 'I', 'R']);
		return `${outside}${maybe(3, () => one(['q', 'q ', 'é']))}<C-o>:${one(['', '', '', '.', '1', ...outside === 'A' ? [] : ['1,2', 'g/o/']])}normal ` +
			`${moves()}${insert()}<CR>${one(['Z', 'ZY', 'Z<Left>Y', '<BS>', '<CR>Z', '<C-w>', '<C-o>xZ', '<Down>Z'])}<Esc>`;
	}],
	// The text of a block for lines that are shorter, and what is left of it after some keys. Without CTRL-T, for `block-indent-shift`.
	[2, () => `${maybe(2, () => ':set ts=4 sw=2 et<CR>')}<C-v>${one(['j', '2j', '3j', 'G'])}${one(['', 'l', 'll', '3l', 'e'])}${one(['A', 'A', 'I', 'c', 'I', 'I<Right>', 'I<End>', 'I<C-Right>', 'I<Right><Right>', 'A<Home>'])}` +
		`${many(3, () => one(['x', 'yz', 'é', ' ', 'x<BS>', 'xyz<BS><BS>', 'é <BS><BS>', 'xyz<C-w>']))}<Esc>${one(['', '', 'j.', 'u', 'u<C-r>'])}`],
	// Places that are repeated, what is put over a text of nothing, a shift that comes back and moves something, and marks in their own line.
	[1, () => `:${range()}s/${one(['\\_^', '\\_$', '\\%^', '\\<lt>', '\\>'])}${one(['*', '\\+', '\\=', '\\{-1,}', '\\{2}'])}${one(['', 'o', '\\w'])}/Z/${one(['', 'g'])}<CR>`],
	[1, () => `gg0${one(['dG', 'dG', 'cG<Esc>', 'cG<C-o>', 'dGi<C-o>'])}${one(['v', 'V', '<C-v>'])}${one(['p', 'P', '2p', 'gp', 'gP'])}${one(['', 'x'])}<Esc>`],
	[1, () => `Go one<Esc>k${one(['2', '2', '3'])}${one(['>>', '<lt><lt>', 'g~~', 'gUU'])}${one(['', 'j', 'G'])}u${one(['', 'G', 'gg'])}<C-r>`],
	[1, () => `ma${one(['w', 'b', '$', '0', 'e'])}d${one(['v', '', 'V'])}${one(["'a", '\`a'])}${one(['"1P', '"-P', 'p'])}`],
	// Brackets that may be in a comment or in a string, and `%` between them.
	[3, () => {
		const code = many(9, () => one(['{', '}', '(', ')', '{', '}', '//', '/*', '*/', '"', 'a', ' ', '<CR>']));
		return `${one(['O', 'o'])}${code}<Esc>${one(['', '0', 'k0', '?[({]<CR>', '?[)}]<CR>'])}${one(['%', '%', 'd%', 'v%d', '%x', 'c%Z<Esc>', '[/', '2[/', 'd[/', ']/', 'd]*'])}`;
	}],
	// A yank that may have nothing, and a put of it, in a macro that goes on.
	[3, () => {
		const name = one(['', '', '"a', '"b']);
		const yank = one(['y$', 'yi"', 'yi(', 'yiw', 'yi[', 'y0', 'yl', 'd0', 'yi\'']);
		const put = one(['p', 'P', 'gp', 'gP', ']p', 'viwp', 'viwP', 'Vp', 'v$p', '2p', '"_p']);
		return `:${one(['', '%', '.,$'])}normal ${name}${yank}${one(['', '$', '0', 'w'])}${/^[v2V]|_p/.test(put) ? '' : name}${put}${one(['x', 'ix', 'A;', 'jx'])}<CR>`;
	}],
	// What is only looked at, with a limit and without one.
	[2, () => {
		const seen = one(['a', '.', 'o', 'one', 'é', '\\w', '\\w*', '^.*', '^\\s*', 'n\\n', '\\n', '[(,]', ' .*', '(.*']);
		const sign = one([one(['', '1', '2', '3', '4', '9', '0']) + one(['<lt>=', '<lt>=', '<lt>!']), one(['=', '!'])]);
		return `:${range()}s/\\(${seen}\\)\\@${sign}${one(['.', 'n', 'e', '\\w', '\\W', ' ', 'two', '$', 'a*'])}/${one(['Z', '<lt>&>', '-'])}/${one(['', 'g'])}<CR>`;
	}],
	// The question of a substitution. There may be more answers than questions, and Escape ends both.
	[2, () => `:${range()}s/${one(['a', 'o', '\\w\\+', ',', 'one'])}/${other()}/${one(['c', 'gc'])}<CR>${many(5, () => one(['n', 'n', 'y']))}${one(['q', 'l', 'a', ''])}<Esc>`],
	// One that ends in a blank: a key of an insert, or the letter that `f` waits for.
	[1, () => `:nnoremap Q ${one(['iZ ', 'f ', 'A é  ', 'r ', 'dt '])}<CR>${one(['', '<Esc>'])}Q${one(['<Esc>', ' <Esc>', 'x<Esc>'])}`],
	// The leader of the mappings that come after it, as in a `vimrc`.
	[1, () => {
		const [value, keys] = one([['" "', ' '], ['","', ','], ["'g'", 'g'], ['"\\<lt>Space>"', ' '], ['"\\<lt>C-k>"', '<C-k>'], ['",".";"', ',;'], ["''", '\\']]);
		const [name, written] = one([['mapleader', 'leader'], ['g:mapleader', 'Leader'], ['maplocalleader', 'localleader'], ['g:maplocalleader', 'LocalLeader']]);
		return `:let ${name}${one(['=', ' = '])}${value}${one(['<CR>:', ' | '])}nnoremap <lt>${written}>x ${one(['x', 'dw', 'iZ<lt>Esc>'])}<CR>${keys}x${one(['', '.', `${keys}x`])}`;
	}],
	// A mapping that leaves the line open, and what is typed after it.
	[1, () => `:nnoremap Q :${range()}s/${pattern()}/<CR>Q${other()}/${one(['', 'g'])}<CR>`],
	[2, () => `m${one(['a', 'b', 'A'])}`],
	// The place before, with a jump and without one: the mapping that changes a word and leaves `.` ready for the next one.
	[2, () => one([`:nnoremap Q ${one(['*', '#', 'g*', '/\\<lt><lt>C-r><lt>C-w>\\><lt>CR>'])}\`\`${one(['cgn', 'cgN', 'dgn'])}<CR>Q${one(['Z', 'one two'])}<Esc>${one(['', '.'])}`,
		`${one(['j', 'dd', 'O<Esc>j', ':1m$<CR>'])}${one(['', '*', 'd', 'y', 'G'])}${one(['\`\`', "''"])}${one(['', 'x', 'P'])}<Esc>`])],
	// A command that jumps, and may end where it started: then the place before is the one that it was.
	[3, () => {
		const does = one([() => `y${counted(motion)}`, () => `c${counted(motion)}${one(['', 'Z', 'Z<CR>é'])}<Esc>`, () => `gU${counted(motion)}`, () => `:${one(['', '', '1', '$', '1,2'])}s/${one(['\\w', 'o', '$'])}/Z/${one(['', '', 'e'])}<CR>`,
			() => `:${one(['', '1', '2', 'g/o/', 'v/o/', '%'])}normal ${one(['yG', 'G', 'ggG', 'Gx', 'x', '2k', 'yGk', 'vG', 'cGa'])}<CR>`, () => `:g/${one(['o', 'e', '^'])}/${one(['d', 't.', 'm0', 's/\\w/Z/', 'y', '-1j'])}<CR>`,
			() => `i<C-o>${one(['yG', 'G', 'gg', ':s/o/Z/<CR>'])}<Esc>`, () => `:${one(['1', '$', '2|1', '1|$', '.|'])}${one(['', 'd', 'p', '>'])}<CR>`, () => `v${counted(motion)}${one(['y', '<Esc>', 'oy'])}`]);
		return `${one(['j', 'G', 'w', ''])}m\`${one(['gg', 'G', 'k', '$', ''])}${does()}${one(['\`\`', "''", 'k\`\`', '<C-o>'])}${one(['', 'x'])}<Esc>`;
	}],
	// Going back to another text is a jump, once for each step, and with nothing to undo it is none.
	[2, () => `${one(['j', 'G', 'w', ''])}m\`${many(2, () => `${one(['j', 'k', 'G', ''])}${one(['dd', 'yyp', 'yyP', 'A;<Esc>', 'I-<Esc>', 'o-<Esc>'])}`)}${one(['gg', 'G', 'k', '$', ''])}${one(['u', 'u', 'uu', '2u', '9u', 'ugg<C-r>', 'uGg-',
		'u<C-r>u', '<C-r>', 'ukU', ':undo<CR>', 'uG:redo<CR>', 'g-', ':earlier 2<CR>', ':normal u<CR>'])}${one(['\`\`', "''", '<C-o>', 'gg\`\`', '<C-o><C-o>', '<C-o><C-i>'])}iZ<Esc>`],
	// An undo with a count is one command, for the insert, the line or the mapping that it is in.
	[2, () => {
		const undo = one(['2u', '2u', '3u', '9u', 'u2<C-r>', '2u2<C-r>', '9u9<C-r>', '2g-', ':earlier 2<CR>']);
		return `${many(3, () => one(['I-<Esc>', 'o-<Esc>', 'A;<Esc>', 'dd', 'yyp']))}${one([() => `${one(['i', 'A', 'R', 'ixy'])}<C-o>${undo}Z`, () => `${undo}iZ`, () => `:normal ${undo.replace(/<C-r>/g, '<C-v><C-r>').replace(/:.*/, '2u')}AZ<CR>`, () => `:nmap Q ${undo.replace(/</g, '<lt>')}AZ<lt>Esc><CR>Q`])()}<Esc>`;
	}],
	// A mark that is after the last letter of its line, and an operator up to it.
	[2, () => `A;;<Esc>m${one(['a', 'a', 'A'])}${one(['x', 'x', 'D', 'X$x', ''])}${one(['0', 'gg0', 'G0', '', 'h'])}${one(['d', 'y', 'c', 'gU', 'g~', '>', 'v', 'dv', 'dV', 'd<C-v>', 'y'])}\`a${one(['', 'x', 'd'])}<Esc>`.replace(/mA(.*)`a/, 'mA$1`A')],
	// An Escape in the line that a mapping or a `:normal` opens is an Enter.
	[1, () => {
		const line = `${one([':', ':', ':', '/', '?'])}${one(['d', 's/o/x/', '2', 'foo', '', 'm0', 'normal ~'])}`;
		return one([() => `:nmap Q ${line}${one(['<lt>Esc>', '<lt>Esc>', '<lt>C-[>', '<lt>C-c>'])}${one(['', 'x', 'iZ<lt>Esc>'])}<CR>Q`, () => `:normal ${line}<C-v><Esc>${one(['', 'x'])}<CR>`])();
	}],
	// The line of such an area leaves none when `.` types it, so the operator waits, with the count of the `.`.
	[1, () => `:normal! ${one(['v', 'v', 'V', 'wv', 'vl'])}<CR>${one(['d', 'y', '>', '~', 'gU', 'd'])}${one(['', '', 'j0', 'w'])}${one(['2', '3', '2', ''])}.${one(['j', 'w', 'l', 'G'])}<Esc>`],
	// `*` over an area, also where there is no word, and all of it again.
	[1, () => `${one(['', 'w', '0', 'gg0'])}v${one(['*', '#', 'g*', 'g#', '2*'])}${one(['d', '~', 'gU', '>'])}${one(['', 'j', 'gg', 'w'])}.`],
	// Where the insert goes on after a command of CTRL-O, and what CTRL-W and CTRL-U take there.
	[2, () => `${one(['i', 'a', 'A', 'I', '$i', 'maA', 'A;<Esc>max0i'])}x<C-o>${one(['$', '$', '~', 'rZ', 'x', 'D', 'zz', ':<CR>', 'yl', 'h', '"ap', '"agp', '"aP', '"agP', '"bgp', '0', 'dd', '5~', '\`a'])}` +
		`${one(['<C-w>', '<C-u>', 'Z', 'Z<C-w>', '<C-w><C-w>', '<BS>', ';<C-y>', '<C-r>z', ''])}<Esc>${one(['', '', '".P'])}`],
	// Where the insert started, after an arrow that takes away the indentation of its line: to its column with CTRL-G `j` and `k`.
	[1, () => `${one(['', 'j', 'G'])}${one(['>>', '>>', '2>>', ''])}${one(['cc', 'S', 'o', 'O', 'A<CR>'])}${one(['', '', '', 'Z', 'é<BS>'])}${one(['<Up>', '<Down>', '<C-Home>', '<C-End>', '<End>'])}` +
		`${one(['', '', '', 'Z', '<C-u>', '<C-w>'])}${many(3, () => one(['<C-g>j', '<C-g>k']))}X<Esc>`],
	// The pattern that somebody writes in `@/`, after a search to any side.
	[1, () => `:s/^/ab /<CR>${one(['/a<CR>', '/b/e<CR>', '?a<CR>', '?b?e<CR>', '?a?+1<CR>', '#', '*'])}:let @/${one(['=', '=', ' = ', '.='])}'${one(['a', 'b', 'b ', 'o'])}'<CR>${one(['n', 'N', '2n', 'dn', 'dgn', '/<CR>', '?<CR>', '/<C-p><CR>'])}`],
	// Letters of control that are written as themselves in a mapping, as many a `vimrc` has them.
	[1, () => {
		const key = () => one(['<C-v><CR>', '<C-v><Esc>', '<C-v><C-w>', '<C-v><Tab>', '<C-v><C-h>', '<C-v><C-u>', '<C-v><C-v>', '<lt>CR>']);
		return `:imap Q ${one(['a', 'ab ', ''])}${key()}${one(['x', 'x ', ''])}${maybe(2, key)}b<CR>${one(['i', 'A', 'o'])}${one(['', 'é ', 'one'])}Q<Esc>`;
	}],
	[1, () => `:nmap Q ${one([':d<C-v><CR>', 'iZ<C-v><Esc>', '<C-v><C-a>', ':s/o/x/e<C-v><CR>', 'A;<C-v><Esc>:-1t.<C-v><CR>', 'm\`<C-v><C-o>'])}${one(['', 'x', '~'])}<CR>Q`],
	// A number in every line that has letters, changed by a macro, a mapping or a `:normal`: an empty line is no error for them, and one without a number is.
	[1, () => {
		const change = () => `${one(['', '', '5'])}${one(['<C-a>', '<C-x>'])}`;
		return `:g/${one(['.', '.', 'o', '^$'])}/s/^/${one(['7 ', '-1 ', ''])}/<CR>gg0` + one([() => `qa${change()}jq9@a`, () => `:nnoremap Q ${change().replace('<', '<lt>')}${one(['iX<lt>Esc>', 'j', 'A;<lt>Esc>j'])}<CR>QQQ`,
			() => `:%normal ${change().replace('<', '<C-v><')}A;<CR>`, () => `${change()}j.j.${one(['', 'x'])}`])();
	}],
	// Mappings that call each other and start with the same letters. The Escape says that none of them is longer.
	[1, () => {
		const from = () => `,${many(2, () => one(['a', 'b']))}`;
		const does = () => one(['x', 'dd', 'w', 'iZ<lt>Esc>']);
		return `:nmap ${from()} ${from()}${maybe(3, does)}<CR>:nnoremap ${from()} ${does()}<CR>${from()}<Esc>${maybe(2, () => `${from()}<Esc>`)}`;
	}],
	// A search that Up gives back, with its offset, after the same sign or after the other one.
	[2, () => {
		const sign = one(['/', '?']);
		return `${sign}${one(['a', 'o', 'e', '"', '[/]', '\\w\\+'])}${one(['', `${sign}e`, `${sign}+1`, `${sign}-1`, `${sign}b+1`])}<CR>${one(['', 'gg', 'G', '0'])}${one(['/', '?'])}<C-p>${one(['', '', '<C-p>'])}<CR>`;
	}],
	// The sign of a pattern, with a backslash, is of the pattern: for `:g`, `:s`, a range and a search.
	[2, () => {
		const sign = one(['.', '+', '*', '=', '?', '?']);
		return `:s/$/ a?b a.b a+b a*b/<CR>${one([`:g${sign}a\\${sign}b${sign}s/$/Z/`, `:%s${sign}a\\${sign}b${sign}X${sign}`, `:%s${sign}a[\\${sign}]b${sign}X${sign}`, ':?a\\?b?d', '?a\\?b', '?a\\?b?e', 'd?a\\?b', 'gg/a\\?b', ':1/a\\/b\\|a.b/d'])}<CR>`;
	}],
	// The list of the jumps, from its end and from its middle, with more of them than there are, and with nothing in it.
	[3, () => `${many(4, () => one(['jm\`', 'jm\`', 'm\`', 'G', 'gg', 'j', 'k', '2j', '<C-o>', 'dd']))}<C-o>${many(4, () => one(['jm\`', 'm\`', 'G', 'j', 'k', '<C-o>', '<C-o>', '2<C-o>', '5<C-o>', '<C-i>', '2<C-i>', '\`\`']))}x`],
	[2, () => `:${one(['', '$', '2', '.,$', 'g/a/'])}${one(['k', 'mark ', 'k ', 'ma '])}a<CR>${maybe(2, () => one(['gg', 'G']))}${maybe(2, () => one(['d', 'y']))}\`a${maybe(2, () => 'x')}<Esc>`],
	// Numbers at the end of what fits, and after it.
	[1, () => `:s/^/${one(['', '-', '0', '000'])}${one(['99999999999999999999', '18446744073709551615', '18446744073709551616', '0x1ffffffffffffffff', '0xFFFFFFFFFFFFFFFF', '9223372036854775807', '0b' + '1'.repeat(65)])} /<CR>0${one(['', 'V', 'Vj', 'Vjg'])}${maybe(2, () => 1 + pick(9))}${one(['<C-a>', '<C-x>'])}${maybe(2, () => one(['<C-a>', '<C-x>', '.', 'u']))}<Esc>`],
	// There is one file, so this one is always in it.
	[2, () => one(['`A', '\'A', 'd`A', 'd\'A', 'y`A', 'v`Ad', 'g`A'])],
	// Its line goes away, also when it is the only one, and it is still a column (#776).
	[1, () => `${one(['w', '$', 'e', 'b'])}mA${one(['dd', 'Vd', ':d<CR>', ':g/./d<CR>', 'cc<Esc>', 'dG', 'dip', ':%d<CR>', 'dgg'])}${one(['', '', 'ione two three<Esc>'])}\`A${one(['', 'x', 'ix<Esc>'])}`],
	[4, () => number() + one(['g;', 'g;', 'g,'])],
	// No file has the name of a word here, and so it does nothing. A folder may.
	[1, () => one(['gf', 'gF', '<C-w>f', '<C-w>gF'])],
	// What takes the end of a line, also of the last one: the lines of a `:g` that are joined, and what `gn` selects.
	[2, () => `:${one(['g', 'g', 'v'])}${blanks()}/${one(['.', '^', 'o', '\\w', 'e\\n', 'two'])}/${one(['', '', '', '.,+1', '+1', '-1'])}s/${broken()}/${one(['', 'Z', 'Z\\r', '-'])}/${one(['', 'g', 'e'])}<CR>`],
	[3, () => `${one(['/', '/', '?'])}${broken()}<CR>${one(['', 'G$', 'gg'])}${one(['dgn', 'dgN', 'vgnd', 'vgNd', 'cgnZ<Esc>', 'vgnj<Esc>', 'vgny', 'vgnJ', 'gUgn', 'vgnd.', 'd2gn', 'gnrx'])}`],
	// A mark beside lines that go in, also where a line is empty: before it and after it are one place then.
	[2, () => `${maybe(2, () => 'O<Esc>')}ma${one(['yyp', 'yyP', 'yy2p', 'yyjp', 'yykP', 'o<Esc>', 'O<Esc>', ':t.<CR>', ':t-1<CR>', ':t$<CR>', ':m0<CR>', ':m$<CR>', 'Vyp', 'yypyyP'])}${one(['`ax', '`aiX<Esc>', 'd`a', 'y\'aP'])}`],
	// An operator that waits for a `:normal`, which finds what it looks for or not, as a text object of a mapping.
	[2, () => `${one(['d', 'c', 'y', 'gU', '>'])}:${one(['', '', 'silent! '])}normal! ${one(['', 'l', 'j', 'w', 'vl'])}${one(['f(', 'fo', 'lf(', 'vi(', 'vi"', '9j', 'n', ':noh<C-v><CR>', ':2<C-v><CR>',
		':s/o/0/<C-v><CR>', ':g/zz/d<C-v><CR>', ':foo<C-v><CR>'])}<CR>${one(['', '', 'x', 'zx<Esc>', 'zx<Esc>j.', 'j.', 'P'])}<Esc>`],
	// The range that `:` writes from an area, and what is typed after it.
	[2, () => `${one(['v', 'vj', 'Vj', 'v$', 'vl', '<C-v>jl'])}:${one(['', '', 'silent! ', 'keepjumps ', ' ', ':'])}${one(['', '', '1', '2', '+1', ',$', '<C-u>', '<C-u>2', '<C-u>2|'])}${one([
		'', 'd', 'y', 't.', 'm0', 'p', 'noh', 'set sw=3', 'nnoremap Q x', 'normal! x', 'normal! j', 's/a/X/', 'let @a="Z"', '>', 'k b', 'd!', 'redo', 'noh|d', 'silent! noh|d', 'j'])}<CR>${one(['', 'j', 'x', 'k'])}`],
	// After `:silent!` a key that fails ends only its own command, and what comes after it goes on.
	[2, () => {
		const fails = () => one(['f(', 'dvi(', '9k', '`q', "d'q", 'fQx', 'd9k', 'vi"', '99l', '/QQ<C-v><CR>', ':s/QQ/x/<C-v><CR>', ':foo<C-v><CR>', ':/QQ/d<C-v><CR>', '<C-v><Esc>', 'ci"', '%', '@z']);
		const does = () => one(['x', 'A;<C-v><Esc>', 'dw', 'j', 'l', '~', 'iZ<C-v><Esc>', 'w', 'v', 'yyp']);
		const line = `silent! ${one(['', '', '', '%', '1,2', 'g/./', 'g/o/', 'keepjumps '])}normal! ${fails()}${does()}${maybe(2, () => fails() + does())}`;
		return one([`:${line}<CR>`, `:${line}<CR>x`, `:g/./${line.replace('silent! g/o/', 'silent! ').replace('silent! g/./', 'silent! ')}<CR>`,
			`:nnoremap Q :silent! ${one(['s/QQ/x/', 'foo', '/QQ/d', "'qd", 'normal! f('])}<lt>CR>${one(['x', 'dw', 'iZ<lt>Esc>'])}<CR>Q`]);
	}],
	// And without it, an error with a message ends the `:g` that it is in. One that only rings does not.
	[2, () => `:${one(['g/o/', 'g/./', 'v/o/', 'g/o/s/$/;/|', '%', ''])}${one(['', '', 'silent! '])}normal${one(['', '!'])} ${one(['~', 'x', 'A;<C-v><Esc>', ''])}${one(['"zp', "'q", "d'q", ':foo<C-v><CR>', '/QQ<C-v><CR>',
		'i<C-r>z', 'fQ', 'd9k', '@z', ':s/QQ/x/<C-v><CR>', '99J', ':/QQ/d<C-v><CR>', 'ci"'])}${one(['', 'x', 'A-'])}<CR>`],
	// What `:normal` leaves open for its next line, and the lines that a `:g` still has to go to.
	[2, () => `:${one(['%', '1,2', '2,3', '.,$', 'g/./', 'g/o/', 'v/\\w/'])}normal ${one(['vl', 'v', 'V', 'lv', 'vlo', 'vd', 'vj', 'Vj', 'V<C-v><Esc>', 'v$'])}<CR>${one(['', 'd<Esc>', 'x', 'y<Esc>'])}`],
	// The last area again, with the column that it wanted, and over the one that is there.
	[2, () => `${one(['', '$', 'w', '3l'])}${one(['v', 'V', '<C-v>'])}${one(['j', 'jj', 'k', '$', '$j', 'jl', 'w'])}${one(['<Esc>', '<Esc>gg', '<Esc>j$', 'y', '~', '>', '<Esc>vl'])}gv${one(['', 'j', 'k', 'jj', 'gvj', 'oj', 'Vj'])}${one(['d', '~', 'rZ', 'y', '<Esc>rZ', 'AZ'])}<Esc>`],
	// And with each step of undo: the one of before comes back, also if another one was selected since then (#799).
	[2, () => {
		const area = `${one(['', 'w', 'j', '3l'])}${one(['v', 'V', '<C-v>'])}${one(['j', 'jj', 'jw', 'iw', '$', 'j$', 'e'])}`;
		const change = one(['d', 'd', 'c<Esc>', 'cZ<Esc>', '"ap', '"bp', 'J', '>', 'rZ', ':d<CR>', ':t.<CR>', ':s/o/ZZ/<CR>']);
		const undo = one([() => `${one(['', '', 'Gvh<Esc>', 'ggVj<Esc>'])}${one(['u', 'u', 'u<C-r>u', ':undo<CR>'])}`, () => `${one(['dd', 'Gvhx', 'yyp'])}${one(['uu', '2u', 'uu<C-r>u', 'uu2<C-r>uu'])}`])();
		return `${area}${change}${undo}gv${one(['d', 'rZ', '~', 'y', 'jd', '<Esc>`>x', '<Esc>:\'<lt>,\'>s/a/Z/<CR>'])}<Esc>`;
	}],
	// The area when its lines go away: each end stays in its column. There are lines enough for it to be before the end of the text.
	[2, () => {
		const mode = one(['v', 'V', '<C-v>']);
		const area = `${one(['', 'w', '3l', '$', 'j', 'jw'])}${mode}${one(['', 'l', 'e', 'j', 'jl', 'w'])}`;
		const gone = one(['<Esc>dd', '<Esc>ggdd', '<Esc>:1d<CR>', '<Esc>:2d<CR>', '<Esc>kddp', mode === 'V' ? 'd' : 'Vd', '<Esc>Vjd']);
		return `yyPPPgg${area}${gone}${one(['', 'P', 'u'])}gv${one(['rZ', '~', 'd', 'IZ<Esc>', 'AZ<Esc>', '<Esc>`>rZ', '<Esc>`<lt>rZ'])}<Esc>`;
	}],
	// Where `g;` goes after an older change and another one. The rows of a block say two places (#806).
	[2, () => {
		const older = one(['jA5<Esc>', 'jA5<Esc>', 'x', 'jx', 'A5<Esc>', 'jjrq', 'Gx', 'jyyp', 'jO<Esc>']);
		const block = () => `${one(['0l', '0'])}<C-v>${one(['j', 'jj', 'jj', 'jl'])}${one(['Iz<Esc>', 'I <Esc>', '$Az<Esc>', 'Az<Esc>', 'cz<Esc>', 'sz<Esc>', 'I<Esc>'])}`;
		const newer = one([block, block, () => one(['Iz<Esc>', 'Az<Esc>', 'oz<Esc>', '2oz<Esc>', 'Oz<Esc>', 'yyp', 'x', ':2,3s/$/z/<CR>', ':%s/^/z/<CR>'])])();
		return `${older}${one(['gg', 'gg', 'k', ''])}${newer}${one(['g;', '2g;', '2g;', '3g;', 'g;g;g,', '`.', "'."])}rZ`;
	}],
	// A jump whose line got shorter than its column, and grew again (#805).
	[2, () => `${one(['5|', '3l', '$', '9|'])}${one(['G', '2G', '/$<CR>', 'G``G``'])}gg0${one(['D', 'D', 'dw', '2x'])}${one(['', 'j:s/o/xx/<CR>k', 'G:%s/a/bb/<CR>gg', 'jyypgg'])}${
		one(['i', 'A'])}${one(['0123456789xyz', 'ab', 'é0123'])}<Esc>${one(['j', 'G', ''])}${one(['``', '<C-o>', '<C-o><C-o>', '<C-o><C-o><C-i>'])}rZ`],
	// Two jumps in one line, as the lines between them went away or are one now. An undo is `jump-undo`.
	[2, () => `yyPPPgg${one(['jm`jm`jm`', 'm`jlm`jlm`', 'jm`jjm`j', 'lm`Gggjm`', 'jm`jm`Gm`'])}${one(['', '', '<C-o>', '<C-o><C-o>'])}${
		one([':1d<CR>', ':2d<CR>', ':3d<CR>', ':1,2d<CR>', ':2,3d<CR>', ':1,2j<CR>', ':2,3j<CR>', ':2,4j<CR>', 'kJ', 'kdd'])}${one(['', '``'])}${
		one(['', 'G', 'gg'])}${one(['<C-o>', '<C-o><C-o>', '3<C-o>', '<C-o><C-o><C-i>', '<C-i>'])}rZ`],
	// An area that a line left: `.` types the line again, with its range or its count.
	[2, () => `${one(['', '', '', '2'])}:${one(['', '', '<C-u>'])}normal! ${one(['wv', '2lv', 'viw', '\`[v\`]', 'gg0v', 'wviwywv', 'V', 'Vj', 'wvl'])}<CR>${one(['', '', 'e', 'l', 'j'])}${one(['d', '~', 'rZ', 'cZ<Esc>', '>'])}${one(['', 'j0', 'w', 'gg', '$'])}${one(['.', '.', '..', '2.', '4.'])}<Esc>`],
	// The column after an operator over whole lines is the one of before the line that selects them.
	[2, () => `${one(['3l', '$', 'w'])}${one(['>', '<lt>', 'd', 'y', 'gU'])}:normal! ${one(['kll', 'k$', 'gg0', 'k', 'j', '2h'])}${one(['V', 'Vj', 'Vk'])}<CR>${one(['', 'j', 'x', 'jx'])}`],
	[2, () => `:${one(['g/^$/', 'v/\\w/', 'v/o/'])}${one(['', '', '1,2', '-1'])}normal ${one(['gJ', 'J', 'yyp', 'yyP', 'yyjp', 'jo', 'kO', 'dd', 'ddp', '2gJ'])}<CR>`],
	[1, () => `ma:delm${one(['!', '! a', ' a', '', '!a', ' b'])}<CR>${one(['`ax', '\'ax'])}`],
	[1, () => `/${pattern()}${maybe(5, () => '\\n')}<CR>${one(['n', 'N', 'cgnZ<Esc>.', 'dgn', 'vgnd', 'dgN', 'gnyP'])}`],
];
/** What Neovim only does for keys that somebody types: `.` types again the line of a `:` that left an area. Each one is alone in its case. */
const BY_A_PERSON = /^\d*:(<C-u>)?normal! .*\.[jwlG]?<Esc>$/;
const all = kinds.reduce((sum, [weight]) => sum + weight, 0);
const command = () => {
	let left = pick(all);
	return kinds.find(([weight]) => (left -= weight) < 0)[1]();
};

const cases = Array.from({ length: Number(count) }, () => {
	const lines = text();
	const row = pick(lines.length);
	const letters = [...lines[row]];
	const col = Buffer.byteLength(letters.slice(0, pick(Math.max(1, letters.length))).join(''));
	// The registers have something, as what an error leaves for `.` is of nobody.
	const first = ':let @a="two" | let @b="x\\ny\\n" | let @"="-1 z"<CR>';
	const made = Array.from({ length: 1 + pick(4) }, command);
	const person = made.find(one => BY_A_PERSON.test(one));
	const typed = person === undefined ? made : [person];
	// After a `:` of a CTRL-O, where an undo leaves the cursor depends on which keys Neovim saw at once.
	const inside = typed.findIndex(one => one.includes('<C-o>:'));
	const keys = typed.filter((one, index) => inside < 0 || index < inside || !/^\d*U?(u|<C-r>)|\.u$|^\d*g[-+]|^:(earlier|later)/.test(one));
	// `repeat-count`: after an area whose size is all that is known, or that had a count.
	const has = keys.findIndex(one => /gv|\.p|^(v|V|<C-v>)\d/i.test(one));
	// What is typed at once is one change for Neovim, and a letter at a time it is where the last one went. After an undo the
	// place is `changes-undo`, and the mark `A` is `mark-undo`.
	const firstUndo = keys.findIndex(one => /^\d*U?(u|<C-r>)|\.u$|^\d*g[-+]|^:(earlier|later)/.test(one));
	const types = keys.findIndex(one => /<Esc>|normal/.test(one));
	const placed = (one, index) => !/^\d*g[;,]$|(g[;,]|[`']\.)rZ$|[`']A/.test(one) ? one : firstUndo >= 0 && firstUndo < index ? '' : /[`']A/.test(one) ? one :
		types >= 0 && types < index ? one.replace(/(rZ)?$/, '0$1') : one;
	const dotted = (one, index) => has < 0 || index <= has ? one : one.replace(/^\d+\.$/, '.');
	const moments = keys.some(one => /g[-+]|:(earlier|later)/.test(one)); // Also in the middle of a line or a mapping.
	const undoes = moments || keys.some(one => /^\d*U?(u|<C-r>)|\.u$|(u|:undo<CR>)gv/.test(one));
	return { lines, row, col, undoes, moments, person: person !== undefined, keys: [first, ...keys.map(placed).map(dotted).filter(one => one !== '')] };
});

// Neovim -----------------------------------------------------------------------------------------

// Each command is typed by itself: after an error Neovim takes no more of what was typed together. And each case has a
// Neovim of its own, as the last search, substitution, change and area would go on to the next one.
const ASKS = `
local case = vim.json.decode(vim.env.CASE)
-- With an \`x\` they are as the ones of a \`:normal\`, and without it Neovim goes on by itself until it waits for a key.
local go_on
local function type_keys(keys)
  vim.api.nvim_feedkeys(vim.api.nvim_replace_termcodes(keys, true, true, true), case.person and 't' or 'xt', false)
  if case.person then coroutine.yield() end
end
vim.cmd('set nosmarttab nohlsearch noincsearch commentstring=//\\\\ %s nrformats=bin,octal,hex')
vim.cmd('mapclear | mapclear!') -- Y, and * over an area, are mappings of Neovim.
-- A text of no bytes has no line break either. And nobody waits for the disk.
vim.fn.writefile(vim.deep_equal(case.lines, { '' }) and {} or case.lines, vim.env.TEXT, 'S')
vim.cmd('edit ' .. vim.fn.fnameescape(vim.env.TEXT))
-- The file type of a \`.txt\` leaves no comments. These are the ones that the module knows.
vim.cmd('setlocal comments=s1:/*,mb:*,ex:*/,:///,:// commentstring=//\\\\ %s')
-- What opening a file leaves: the previous place, and what was changed last.
vim.cmd('clearjumps | delmarks []')
vim.api.nvim_win_set_cursor(0, { case.row + 1, case.col })
local opened = vim.api.nvim_buf_get_name(0)
go_on = coroutine.wrap(function()
for at, keys in ipairs(case.keys) do
  type_keys(keys)
  vim.cmd('mode') -- An error that is still seen makes the next insert wait for a second.
  if vim.v.errmsg:find('E19:', 1, true) then vim.cmd('qa!') end -- \`changes-end\` of docs/DIVERGENCES.md.
  -- \`gf\` over a \`/\`, which is a folder, is in another file now.
  if vim.api.nvim_buf_get_name(0) ~= opened then vim.cmd('qa!') end
  -- See text(). It is one more line for the ranges of the next commands, and for nothing else.
  local count = vim.api.nvim_buf_line_count(0)
  local has_range = table.concat(case.keys, ' ', at + 1):find(':', 1, true) ~= nil
  if has_range and count > 1 and vim.fn.getline(count) == '' then vim.cmd('qa!') end
end
local cursor, area, regs = vim.api.nvim_win_get_cursor(0), vim.fn.getpos('v'), {}
for name in ('"0123-ab./'):gmatch('.') do regs[name] = { vim.fn.getreg(name), vim.fn.getregtype(name) } end
local lines, mode = vim.api.nvim_buf_get_lines(0, 0, -1, false), vim.api.nvim_get_mode().mode
-- A command that changes nothing, as CTRL-A without a number, is a step of undo there and none here.
if case.undoes then
  type_keys('<Esc>')
  -- The undo is a tree there: after an undo and a change, \`g-\` goes to the branch that was left.
  local branches = false
  for _, entry in ipairs(vim.fn.undotree().entries) do branches = branches or entry.alt ~= nil end
  if case.moments and branches then vim.cmd('qa!') end
  for step = 1, vim.fn.undotree().seq_last do
    vim.cmd('silent undo ' .. step)
    local after = vim.fn.getline(1, '$')
    vim.cmd('silent undo')
    if vim.deep_equal(after, vim.fn.getline(1, '$')) then vim.cmd('qa!') end
  end
end
io.stdout:write(vim.json.encode({ lines = lines, mode = mode,
  row = cursor[1] - 1, col = cursor[2], vrow = area[2] - 1, vcol = area[3] - 1, regs = regs }))
vim.cmd('qa!')
end)
if case.person then vim.api.nvim_create_autocmd('SafeState', { callback = function() go_on() end }) else go_on() end
`;
const TOGETHER = 8; // With 24 of them, each one waits seconds for the others to start.

/** Keys as `<Del>` are bytes that are not UTF-8 in a register, and Vim shows them as `<80>`. One that Neovim adds by itself, `<Ignore>`, is not a key. */
const decoded = bytes => {
	const own = Buffer.from(bytes.replace(/\x80\xfd./g, ''), 'latin1');
	return own.toString().includes('\ufffd') ? own.toString('latin1').replace(/([\xc2-\xdf][\x80-\xbf]|[\xe0-\xef][\x80-\xbf]{2})|[\x80-\xff]/g,
		(one, letter) => letter ? Buffer.from(letter, 'latin1').toString() : `<${one.charCodeAt(0).toString(16)}>`) : own.toString();
};

function askOne(asks, asked, text) {
	return new Promise((resolve, reject) => {
		const child = spawn(nvim, ['--clean', '--noplugin', '--headless', '-n', '-i', 'NONE', '-S', asks], {
			env: { ...process.env, CASE: JSON.stringify(asked), TEXT: text }, stdio: ['ignore', 'pipe', 'ignore'], timeout: 5000
		});
		const parts = [];
		child.stdout.on('data', part => parts.push(part));
		child.on('error', reject);
		child.on('close', () => {
			const said = Buffer.concat(parts).toString('latin1');
			// One that asks something and waits forever has no answer, nor one that leaves an empty last line.
			try { const read = JSON.parse(said.slice(said.indexOf('{"')), (_, value) => typeof value === 'string' ? decoded(value) : value); resolve(/<[89a-f][0-9a-f]>/.test(read.lines.join()) ? null : read); } catch { resolve(null); }
		});
	});
}

async function ask() {
	const folder = fs.mkdtempSync(path.join(process.env.ORACLE_FOLDER ?? os.tmpdir(), 'vim-night-'));
	try {
		const asks = path.join(folder, 'asks.lua');
		fs.writeFileSync(asks, ASKS);
		const answers = [];
		let next = 0;
		await Promise.all(Array.from({ length: TOGETHER }, async () => {
			while (next < cases.length) {
				const index = next++;
				answers[index] = await askOne(asks, cases[index], path.join(folder, `${index}.txt`));
			}
		}));
		return answers;
	} finally {
		fs.rmSync(folder, { recursive: true });
	}
}

const escaped = text => text.replace(/[\\\x00-\x1f]/g, letter => ({ '\\': '\\\\', '\t': '\\t', '\n': '\\n', '\r': '\\r' })[letter] ??
	`\\x${letter.charCodeAt(0).toString(16).padStart(2, '0')}`);
const lines = ['setup\t'];
const texts = new Map();
const numbered = text => {
	const key = text.map(escaped).join('\t');
	if (!texts.has(key)) {
		texts.set(key, texts.size);
		lines.push(`text\t${key}`);
	}
	return texts.get(key);
};
/** The window of a Neovim without a screen, for CTRL-D where an insert did not start: 24 lines, and two of them are below it. */
const WINDOW = '80x22';
let asked = 0;
for (const [index, want] of (await ask()).entries()) {
	if (want === null) { continue; }
	asked += 1;
	const { lines: first, row, col, keys } = cases[index];
	const before = numbered(first);
	const after = numbered(want.lines);
	const registers = Object.entries(want.regs).filter(([, [has, kind]]) => has !== '' || kind.startsWith('V') || kind.startsWith('\x16'));
	lines.push(['case', 'night', before, row, col, 0, WINDOW, ...keys.map(one => one === '|' ? '\\x7c' : escaped(one)), '|', escaped(want.mode), '-', want.row, want.col,
		want.vrow, want.vcol, '', after === before ? '=' : after, ...registers.map(([name, [has, kind]]) => `${name}${escaped(kind)}:${escaped(has)}`).sort()].join('\t'));
}
fs.writeFileSync(file, lines.join('\n') + '\n');
console.log(`${asked} cases of seed ${seed}, and ${cases.length - asked} that are not compared`);
if (asked < cases.length * 0.7) { throw new Error('too many have no answer'); }
