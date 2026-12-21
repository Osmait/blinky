// What Monaco puts in the variables of a snippet: random templates over random texts, selections, clipboards and times,
// and the names of random paths.
//
// Usage: node oracle/snippet-variables.mjs VSCODE OUTPUT
//
// Places are bytes of UTF-8, and a line break is one byte in all of them. What is random by itself, as `$UUID`, is not here: a test of C looks at its shape.
import fs from 'node:fs';
import { monaco, random } from './lib.mjs';

const [vscode, output] = process.argv.slice(2);
const { SnippetParser } = await monaco(vscode, 'contrib/snippet/browser/snippetParser.js');
const variables = await monaco(vscode, 'contrib/snippet/browser/snippetVariables.js');
const { createTextModel } = await monaco(vscode, 'test/common/testTextModel.js');
const { Selection } = await monaco(vscode, 'common/core/selection.js');
const { URI } = await monaco(vscode, '../base/common/uri.js');
const { posix, win32 } = await monaco(vscode, '../base/common/path.js');
const bytes = text => Buffer.byteLength(text);
const next = random(20261222);
const pick = list => list[next(list.length)];
const many = (most, make) => Array.from({ length: next(most + 1) }, make).join('');

// Paths --------------------------------------------------------------------------------------------------------------

const parts = ['/', '/', '\\', '\\', 'a', 'foo.txt', '.git', 'x.', '..', '.', 'C:', 'c:', ':', 'é'];
const paths = ['', '/', '//', '\\', '\\\\', 'C:', 'C:\\', 'C:/x', '//server/share', '\\\\server\\share\\', '\\\\server\\share\\x',
	'/foo/files/text.txt', 'c:\\foo\\bar.c'];
while (paths.length < 3000) { paths.push(many(8, () => pick(parts))); }
const pathLines = paths.map(path => ({
	path, posix: [posix.basename(path), posix.dirname(path)], win32: [win32.basename(path), win32.dirname(path)],
}));

// Variables ----------------------------------------------------------------------------------------------------------

const names = Object.keys(variables.KnownSnippetVariableNames).filter(x => !['RANDOM', 'RANDOM_HEX', 'UUID'].includes(x));
const words = ['foo', 'Bar_1', '-1.5', '.5x', '3.', '$', 'é', '😀', 'ñandú', ' ', '  ', '\t', '\t', '.', '-', '(', '\u00a0', '\u2028', 'x'.repeat(40), '\u0001'];
const zones = ['UTC', 'America/New_York', 'Asia/Kolkata', 'Asia/Kathmandu', 'America/St_Johns', 'Pacific/Kiritimati'];
const RealDate = Date;
let now = 0;
const setDate = isFixed => {
	globalThis.Date = isFixed ? class extends RealDate { constructor(...x) { super(...(x.length ? x : [now])); } static now() { return now; } } : RealDate;
};
const labels = { getUriLabel: (uri, options) => options?.relative ? 'files/text.txt' : uri.fsPath };

function text() {
	const eol = pick(['\n', '\n', '\r\n']);
	const lines = Array.from({ length: 1 + next(6) }, () => many(3, () => pick([' ', '\t', '  '])) + many(6, () => pick(words)));
	if (next(60) === 0) { lines[0] = many(3, () => pick(words)) + 'word '.repeat(300) + 'y'.repeat(next(700)); }
	return lines.join(eol);
}
function place(model) {
	const line = 1 + next(model.getLineCount());
	return model.validatePosition({ lineNumber: line, column: 1 + next(model.getLineMaxColumn(line)) });
}
function template() {
	const variable = () => next(6) === 0
		? `\${${pick(names)}/(.*)/${pick(['$1', '[${1:/upcase}]', '${1:-none}'])}/${pick(['', 'g'])}}`
		: next(4) === 0 ? `\${${pick(names)}:${pick(['def', ' \t', '\n\t', '$TM_LINE_NUMBER', '$0'])}}` : `$${pick(names)}`;
	return many(4, () => pick([variable, variable, () => pick([' ', '\n', '\n\t', '\t  ', '{', '${1:\n  }', '${2|\n\t,b|}', '$SELECTION', '\r'])])());
}
const clipboard = () => pick([undefined, '', 'one', 'a\nb', 'a\r\nb\r\n', '\n x \r\r\n\u00a0\ny', 'one\ntwo\nthree', ' \n\t', many(8, () => pick(['a', '\n', '\r', ' ', '\u3000']))]);

function record() {
	const value = text();
	const model = createTextModel(value, null, undefined, URI.parse('file:///foo/files/text.txt'));
	const [a, b] = [place(model), next(3) === 0 ? null : place(model)];
	const selection = new Selection(a.lineNumber, a.column, (b ?? a).lineNumber, (b ?? a).column);
	const at = p => bytes(model.getValueInRange({ startLineNumber: 1, startColumn: 1, endLineNumber: p.lineNumber, endColumn: p.column }, 1));
	const [index, count, spread] = [next(3), 1 + next(3), next(3) > 0];
	const clip = clipboard();
	process.env.TZ = pick(zones);
	now = pick([0, -1, 951782400000, 1709208000123, RealDate.UTC(2024, 3, 15, 12, 34, 56, 7), next(2 ** 32) * 1000 + next(1000), -next(2 ** 32) * 20000 + next(1000), -62167219200001 - next(2 ** 32)]);
	setDate(true);
	const source = template();
	const snippet = new SnippetParser().parse(source, true);
	snippet.resolveVariables(new variables.CompositeSnippetVariableResolver([
		new variables.ModelBasedVariableResolver(labels, model),
		new variables.ClipboardBasedVariableResolver(() => clip, index, count, spread),
		new variables.SelectionBasedVariableResolver(model, selection, index, undefined),
		new variables.TimeBasedVariableResolver(),
		new variables.WorkspaceBasedVariableResolver({ getWorkspace: () => ({ id: 'x', uri: URI.file('/home/work'), folders: [] }) }),
	]));
	// A zone of long ago was some seconds from a whole minute, which `getTimezoneOffset` does not say.
	const local = new RealDate(now);
	const offset = local.getTimezoneOffset();
	const isWhole = local.getUTCSeconds() === local.getSeconds();
	setDate(false);
	const made = {
		text: model.getValue(), selection: [at(selection.getSelectionStart()), at(selection.getPosition())], index, count, spread,
		clipboard: clip ?? null, time: now, offset: isWhole ? offset : null, zone: Intl.DateTimeFormat().resolvedOptions().timeZone, template: source, result: snippet.toString(),
	};
	model.dispose();
	return made;
}
const out = [];
while (out.length < 6000) {
	const made = record();
	if (made.offset !== null) { out.push(made); }
}
fs.writeFileSync(output, [...pathLines, ...out].map(x => JSON.stringify(x)).join('\n') + '\n');
console.log(`${pathLines.length} paths, ${out.length} snippets`);
