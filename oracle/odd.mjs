// The strange texts of `tests/odd_texts.h`, which every generator tries.
import fs from 'node:fs';

/** `"\\xC3\\xA9\\n"` of C, as a text. The bytes are UTF-8, and there is no other escape in that file. */
const read = literal => Buffer.from(literal.replace(/\\(x[0-9A-F]{2}|.)/g, (_, escape) => {
	const known = { n: '\n', r: '\r', t: '\t', '"': '"', '\\': '\\' };
	if (escape.length === 1 && known[escape] === undefined) { throw new Error(`\\${escape} is not read here`); }
	return escape.length > 1 ? String.fromCharCode(parseInt(escape.slice(1), 16)) : known[escape];
}), 'latin1').toString('utf8');

const source = fs.readFileSync(new URL('../tests/odd_texts.h', import.meta.url), 'utf8');
export const odd = [...source.matchAll(/^ODD\("([^"]+)", "((?:[^"\\]|\\.)*)"\)$/gm)].map(([, name, text]) => ({ name, text: read(text) }));
if (odd.length === 0 || odd.length !== source.match(/^ODD\(/gm).length) { throw new Error('tests/odd_texts.h is not as this reads it'); }
