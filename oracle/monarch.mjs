// What Monarch does with small grammars: the ones of the tests of VS Code, and others made by chance.
//
// Usage: node oracle/monarch.mjs VSCODE OUTPUT [GRAMMARS] [SEED]
//
// Each line has its grammars already converted, so the C tests can load them. The first one colours the text. The ones made
// by chance use all that Monarch has, in ways that nobody would write.
import fs from 'node:fs';
import { registerHooks } from 'node:module';
import vm from 'node:vm';
import { convert } from './convert.mjs';
import { monaco, random } from './lib.mjs';

const [vscode, output, count = '150', seed = '1'] = process.argv.slice(2);

// The grammar is gone after it is compiled, so it is kept here.
const sources = new WeakMap();
globalThis.grammarCompiled = (lexer, json) => { sources.set(lexer, json); return lexer; };
const settings = `export class StandaloneConfigurationService {
	values = new Map([['editor.maxTokenizationLineLength', 20000]]);
	getValue(name) { return this.values.get(name); }
	updateValue(name, value) { this.values.set(name, value); }
	onDidChangeConfiguration() { return { dispose() { } }; }
}`;
registerHooks({
	// The tests only want the settings from here, and the rest of it is for a browser.
	resolve: (specifier, context, next) => specifier.endsWith('/standaloneServices.js')
		? { url: `data:text/javascript,${encodeURIComponent(settings)}`, shortCircuit: true } : next(specifier, context),
	load(url, context, next) {
		const loaded = next(url, context);
		if (!url.endsWith('/monarchCompile.js')) { return loaded; }
		const source = String(loaded.source).replace('function compile(', 'function compileInside(')
			.replace(/export \{\s*compile\s*\};/, 'export const compile = (id, json) => globalThis.grammarCompiled(compileInside(id, json), json);');
		return { ...loaded, source };
	},
});
const { compile } = await monaco(vscode, 'standalone/common/monarch/monarchCompile.js');
const { MonarchTokenizer } = await monaco(vscode, 'standalone/common/monarch/monarchLexer.js');
const { TokenizationRegistry } = await monaco(vscode, 'common/languages.js');

// What each tokenizer is asked, but not what it asks to the ones inside.
let session, depth = 0;
const { tokenize } = MonarchTokenizer.prototype;
MonarchTokenizer.prototype.tokenize = function (line, hasNewline, state) {
	depth++;
	let result;
	try {
		result = tokenize.call(this, line, hasNewline, state);
	} catch (error) {
		// As the editor does: no colours, and the state of before. A mistake of a language inside is of the whole line.
		if (depth > 1) { throw error; }
		result = { tokens: [{ offset: 0, type: '', language: this._languageId }], endState: state };
	} finally { depth--; }
	if (depth === 0) {
		if (session.main !== this) {
			session = { ...session, main: this, lines: [], answers: [] };
			session.all.push(session);
		}
		session.lines.push(line);
		session.answers.push(result.tokens);
	}
	return result;
};

const out = [];
function write({ title, main, lines, answers, others }) {
	const types = [], languages = [];
	const index = (list, value) => list.includes(value) ? list.indexOf(value) : list.push(value) - 1;
	const tokens = answers.map((answer, at) => answer.flatMap(x =>
		[Buffer.byteLength(lines[at].slice(0, x.offset)), index(types, x.type), index(languages, x.language)]));
	const grammars = [main, ...others.filter(x => x._languageId !== main._languageId)].map(x => {
		const { numbers, text } = convert({ name: x._languageId, language: sources.get(x._lexer) });
		return { numbers, text: text.toString() };
	});
	out.push(JSON.stringify({ title, limit: main._maxTokenizationLineLength, grammars, types, languages, lines, tokens }));
}

// The tests of VS Code ---------------------------------------------------------------------------

const tests = [];
globalThis.suite = (name, body) => body();
globalThis.test = (title, body) => tests.push([title, body]);
globalThis.setup = globalThis.teardown = globalThis.suiteSetup = globalThis.suiteTeardown = () => { };
await monaco(vscode, 'standalone/test/browser/monarch.test.js');
for (const [title, body] of tests) {
	const others = [], { register } = TokenizationRegistry;
	TokenizationRegistry.register = (id, support) => { others.push(support); return register.call(TokenizationRegistry, id, support); };
	session = { title, others, all: [] };
	const { all } = session;
	await body();
	TokenizationRegistry.register = register;
	all.forEach(write);
}

// The ones made by chance ------------------------------------------------------------------------

const below = random(Number(seed));
let endless = 0;
const pick = list => list[below(list.length)];
const service = {
	languageIdCodec: { encodeLanguageId: () => 1, decodeLanguageId: () => '' },
	isRegisteredLanguageId: id => id === 'one' || id === 'two',
	getLanguageIdByLanguageName: name => ['one', 'two'].includes(name.toLowerCase()) ? name.toLowerCase() : null,
	getLanguageIdByMimeType: type => type === 'text/x-two' ? 'two' : null,
	requestBasicLanguageFeatures() { },
};
const configuration = { getValue: () => 20000, onDidChangeConfiguration: () => ({ dispose() { } }) };
const states = ['root', 's', 't', 's.x'];
const patterns = [/a/, /b+/, /[a-c]/, /(a)(b?)/, /(a+)(\()(b*)/, /\(/, /\)/, /[{}()]/, /^a/, /^\s*b/, /$/, /c$/, /./, /\s+/, /\w+/, /(\w)(\w*)/, /"/, /'[^']*'/, /@word/,
	/$S2/, /x$S1/, /a(?=b)/, /(?:)/, /[^a]/, /(.)\1/, /B/, /ñ|€/, /(a)|(b)/];
const tokens = ['', 'a', 'b.c', 'a_b', 'x.$1', '$0', 't$S1', 'string', '@rematch', '@brackets', '@brackets.z', '$$', 'k.$S2'];
const nexts = ['@push', '@pop', '@popall', '@s', 't', '@s.x', 's.$1', '@t.$0', 't.$S2', '$S0', '@root'];
const inside = ['two', 'one', 'TWO', 'text/x-two', 'nobody', '@pop', '@pop', '$1'];
const guards = ['@default', '@eos', 'a', 'a|b', '@words', '!@words', '$1==a', '$1!=a', '$S2==x', '$1~a+', '$0!~b.*', '$S1@words', '$#==(', '$1==$S2', '$2', '~a.*', '$0~$S2.*', '@default'];

function action(level) {
	const kind = below(level > 1 ? 4 : 9);
	if (kind < 3) { return pick(tokens); }
	if (kind < 7) {
		const made = { token: pick(tokens) };
		const way = below(8);
		if (way < 4) { made.next = pick(nexts); } else if (way === 4) { made.switchTo = pick(nexts.slice(3)); }
		if (below(5) === 0) { made.nextEmbedded = pick(inside); }
		// Together they may go to before the start of the line, and then Monaco reads its end.
		if (below(9) === 0 && made.token !== '@rematch') { made.goBack = 1 + below(2); }
		return made;
	}
	if (kind === 7) { return Array.from({ length: 1 + below(3) }, () => action(level + 1)); }
	return { cases: Object.fromEntries(Array.from({ length: 1 + below(3) }, () => [pick(guards), action(level + 1)])) };
}
function grammar() {
	const rule = () => {
		if (below(12) === 0) { return { include: '@more' }; }
		const then = action(0);
		return below(6) === 0 && !Array.isArray(then) ? [pick(patterns), then, pick(nexts)] : [pick(patterns), then];
	};
	const rules = most => Array.from({ length: 1 + below(most) }, rule);
	const made = {
		words: ['a', 'bb', 'x', 'B'], word: /[ab]c|bb/,
		tokenizer: { root: rules(6), s: rules(5), t: rules(5), more: [[pick(patterns), pick(tokens)]] },
	};
	if (below(3) === 0) { made.defaultToken = pick(['', 'invalid', 'a_b']); }
	if (below(3) === 0) { made.tokenPostfix = pick(['', '.p']); }
	if (below(4) === 0) { made.ignoreCase = true; }
	if (below(4) === 0) { made.includeLF = true; }
	if (below(5) === 0) { made.unicode = true; }
	if (below(4) === 0) { made.brackets = [{ open: '(', close: ')', token: 'par' }, ['{', 'B', 'mixed']]; }
	return made;
}
const letters = ['a', 'a', 'b', 'b', 'c', ' ', '(', ')', '{', '}', '"', '\'', 'x', 'B', 'ñ', '€', '<', '\t']; // Half an emoji is a letter there, and not here.;
for (let turn = 0; turn < Number(count); turn++) {
	const made = {};
	try {
		for (const id of ['one', 'two']) {
			const json = grammar();
			// A pattern that only means something with the name of a state is refused by Monaco in some places.
			made[id] = new MonarchTokenizer(service, null, id, compile(id, json), configuration);
			TokenizationRegistry.register(id, made[id]);
		}
	} catch { continue; }
	session = { title: `made by chance ${turn}`, others: [made.two], all: [] };
	const { all } = session;
	const lines = Array.from({ length: 10 }, (_, line) => Array.from({ length: below(line % 3 === 2 ? 3 : 14) }, () => pick(letters)).join(''));
	globalThis.play = () => {
		let state = made.one.getInitialState();
		for (const line of lines) { state = made.one.tokenize(line, true, state).endState; }
	};
	// With `goBack` some never end, because Monaco has no limit of steps. Those are left out.
	try { vm.runInThisContext('play()', { timeout: 1000 }); } catch { endless++; depth = 0; continue; }
	all.forEach(write);
}
fs.writeFileSync(output, out.join('\n') + '\n');
console.log(`${tests.length} tests, ${out.length} texts, ${endless} without an end`);
