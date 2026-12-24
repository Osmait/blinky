// Runs the tests of Monaco about the cursor in Chromium without a window, and saves all that they do to an editor. The
// recorder is `cursor-page.js`; `cursor-steps.mjs` turns what it saves into steps for C.
//
// Usage: node oracle/cursor.mjs VSCODE OUTPUT [TEST_FILE...]
//
// A TEST_FILE that starts with `own:` is one of ours in this folder, such as `own:cursor-own` for `cursor-own.test.js`.
// `own:snippet-own?2/6` is the third part of six, for a file that looks at its address: the parts run at the same time.
//
// VSCODE is a compiled copy at the commit of PLAN.md. Nothing in it changes: the hooks are added while it is served. A
// file that has a copy ending in `.original` is served from that copy.
import fs from 'node:fs';
import http from 'node:http';
import { createRequire } from 'node:module';
import path from 'node:path';

const [vscode, output, ...asked] = process.argv.slice(2);
const root = path.resolve(vscode);
const files = asked.length > 0 ? asked : [
	'vs/editor/test/browser/controller/cursor.test',
	'vs/editor/test/browser/controller/cursorMoveCommand.test',
	'vs/editor/test/browser/controller/columnSelectionPaste.test',
	'vs/editor/test/browser/commands/shiftCommand.test',
	'vs/editor/test/common/controller/cursorAtomicMoveOperations.test',
];

// --------------------------------------------------------------------------------------------- Hooks

const added = {
	'vs/editor/test/common/testTextModel.js': 'instantiateTextModel = __cursor.model(instantiateTextModel);',
	'vs/editor/test/browser/testCodeEditor.js':
		'instantiateTestCodeEditor = __cursor.editor(instantiateTestCodeEditor); __cursor.testEditor(TestCodeEditor.prototype);',
	'vs/base/common/errors.js': 'errorHandler.setUnexpectedErrorHandler(error => __cursor.unexpected(error));',
	'vs/editor/common/viewModel/viewModelImpl.js': '__cursor.viewModel(ViewModel.prototype);',
	'vs/editor/common/inputMode.js': '__cursor.inputMode(InputMode);',
	'vs/editor/browser/widget/codeEditor/codeEditorWidget.js': '__cursor.editorWidget(CodeEditorWidget.prototype);',
	'vs/editor/common/model/textModel.js': '__cursor.textModel(TextModel.prototype);',
	'vs/editor/browser/coreCommands.js': '__cursor.commands(CoreNavigationCommands); __cursor.commands(CoreEditingCommands);',
	'vs/editor/common/languages.js': '__cursor.tokenizers(TokenizationRegistry);',
	'vs/editor/contrib/wordOperations/browser/wordOperations.js': `__cursor.commandClass(MoveWordCommand.prototype, 'runEditorCommand');
		__cursor.commandClass(DeleteWordCommand.prototype, 'runEditorCommand'); __cursor.commandClass(DeleteInsideWord.prototype, 'run');`,
	'vs/editor/contrib/linesOperations/browser/linesOperations.js': `__cursor.commandClass(AbstractCopyLinesAction.prototype, 'run'); __cursor.commandClass(DuplicateSelectionAction.prototype, 'run'); __cursor.commandClass(AbstractMoveLinesAction.prototype, 'run'); __cursor.commandClass(AbstractSortLinesAction.prototype, 'run'); __cursor.commandClass(DeleteDuplicateLinesAction.prototype, 'run'); __cursor.commandClass(ReverseLinesAction.prototype, 'run'); __cursor.commandClass(TrimTrailingWhitespaceAction.prototype, 'run'); __cursor.commandClass(DeleteLinesAction.prototype, 'run'); __cursor.commandClass(IndentLinesAction.prototype, 'run'); __cursor.commandClass(OutdentLinesAction.prototype, 'run'); __cursor.commandClass(InsertLineBeforeAction.prototype, 'run'); __cursor.commandClass(InsertLineAfterAction.prototype, 'run'); __cursor.commandClass(AbstractDeleteAllToBoundaryAction.prototype, 'run'); __cursor.commandClass(JoinLinesAction.prototype, 'run'); __cursor.commandClass(TransposeAction.prototype, 'run'); __cursor.commandClass(AbstractCaseAction.prototype, 'run');`,
	'vs/editor/contrib/caretOperations/browser/caretOperations.js': `__cursor.commandClass(MoveCaretAction.prototype, 'run');`,
	'vs/editor/contrib/caretOperations/browser/transpose.js': `__cursor.commandClass(TransposeLettersAction.prototype, 'run');`,
	'vs/editor/contrib/lineSelection/browser/lineSelection.js': `__cursor.commandClass(ExpandLineSelectionAction.prototype, 'run');`,
	'vs/editor/contrib/cursorUndo/browser/cursorUndo.js': `__cursor.commandClass(CursorUndo.prototype, 'run'); __cursor.commandClass(CursorRedo.prototype, 'run');`,
	'vs/editor/contrib/comment/browser/comment.js': `__cursor.commandClass(CommentLineAction.prototype, 'run'); __cursor.commandClass(BlockCommentAction.prototype, 'run');`,
	'vs/editor/contrib/indentation/browser/indentation.js':
		`__cursor.commandClass(ReindentLinesAction.prototype, 'run'); __cursor.commandClass(ReindentSelectedLinesAction.prototype, 'run'); `
		+ `__cursor.contribution(AutoIndentOnPaste.prototype, 'trigger', 'autoIndentOnPaste');`,
	'vs/editor/contrib/multicursor/browser/multicursor.js': `__cursor.commandClass(MultiCursorSelectionControllerAction.prototype, 'run'); `
		+ `__cursor.commandClass(InsertCursorAbove.prototype, 'run'); __cursor.commandClass(InsertCursorBelow.prototype, 'run'); `
		+ ['InsertCursorAtEndOfEachLineSelected', 'InsertCursorAtEndOfLineSelected', 'InsertCursorAtTopOfLineSelected',
			'FocusNextCursor', 'FocusPreviousCursor'].map(name => `__cursor.commandClass(${name}.prototype, 'run');`).join(' '),
	'vs/editor/contrib/anchorSelect/browser/anchorSelect.js':
		['setSelectionAnchor', 'goToSelectionAnchor', 'selectFromAnchorToCursor', 'cancelSelectionAnchor'].map(name =>
			`__cursor.contribution(SelectionAnchorController.prototype, '${name}', 'editor.action.${name}');`).join(' '),
	'vs/editor/contrib/insertFinalNewLine/browser/insertFinalNewLine.js': `__cursor.commandClass(InsertFinalNewLineAction.prototype, 'run');`,
	'vs/editor/contrib/find/browser/findState.js': '__cursor.findState(FindReplaceState.prototype);',
	'vs/editor/contrib/find/browser/findController.js': '__cursor.findController(CommonFindController.prototype);',
	'vs/editor/contrib/snippet/browser/snippetController2.js': '__cursor.snippets(SnippetController2.prototype);',
	'vs/editor/contrib/snippet/browser/snippetSession.js': '__cursor.sessions(SnippetSession.prototype);',
	'vs/editor/common/services/languageService.js': `__cursor.language(LanguageService.prototype, 'registerLanguage', 'register');`,
	'vs/editor/common/languages/languageConfigurationRegistry.js':
		`__cursor.language(LanguageConfigurationService.prototype, 'register', 'configure');`,
	'vs/editor/test/common/modes/testLanguageConfigurationService.js':
		`__cursor.language(TestLanguageConfigurationService.prototype, 'register', 'configure');`,
};
const served = new Set();

function read(file) {
	const original = `${file}.original`;
	return fs.readFileSync(fs.existsSync(original) ? original : file);
}
const types = { '.js': 'text/javascript', '.html': 'text/html', '.json': 'application/json', '.css': 'text/javascript' };
const page = `<!DOCTYPE html><html><head><meta charset="utf-8"></head><body>
<script src="/node_modules/mocha/mocha.js"></script>
<script>mocha.setup({ ui: 'tdd', timeout: 60000, reporter: function () {} });</script>
<script type="importmap">${JSON.stringify({ imports: {
	vs: '/out/vs', assert: '/test/unit/assert.js', sinon: '/node_modules/sinon/pkg/sinon-esm.js',
	'sinon-test': '/node_modules/sinon-test/dist/sinon-test-es.js',
} })}</script>
<script src="/oracle/cursor-page.js"></script>
<script>addEventListener('error', e => window.__done(JSON.stringify({ error: String(e.message) })));</script>
<script type="module">
const files = ${JSON.stringify(files)};
const results = [];
setup(() => __cursor.start());
teardown(function () {
	const test = this.currentTest;
	let suite = test.parent;
	while (!suite.parent.root) { suite = suite.parent; }
	console.log('done', test.fullTitle());
	results.push({ file: suite.oracleFile, title: test.fullTitle(), ...__cursor.stop(test.state === 'passed') });
	if (results.length % 25 === 0) { console.log('tests', results.length); }
});
console.log('loading');
for (const file of files) {
	console.log('load', file);
	const before = mocha.suite.suites.length;
	mocha.suite.emit('pre-require', globalThis, file, mocha);
	const [name, part] = file.split('?');
	await import(file.startsWith('own:') ? '/oracle/' + name.slice(4) + '.test.js' + (part ? '?' + part : '') : '/out/' + file + '.js');
	for (const suite of mocha.suite.suites.slice(before)) { suite.oracleFile = file; }
}
mocha.run(failures => window.__done(JSON.stringify({ failures, results })));
</script></body></html>`;

const server = http.createServer((request, response) => {
	const url = decodeURIComponent(new URL(request.url, 'http://x').pathname);
	if (url === '/') { return response.writeHead(200, { 'content-type': 'text/html' }).end(page); }
	const inOracle = url === '/oracle/cursor-page.js' || /^\/oracle\/[\w-]+\.test\.js$/.test(url);
	const file = inOracle ? path.join(import.meta.dirname, url.slice('/oracle/'.length)) : path.join(root, url);
	if (!inOracle && !file.startsWith(root + path.sep)) { return response.writeHead(404).end(); }
	if (url.endsWith('.css')) { return response.writeHead(200, { 'content-type': 'text/javascript' }).end('export {};'); }
	if (!fs.existsSync(file) || fs.statSync(file).isDirectory()) { return response.writeHead(404).end(); }
	let body = read(file);
	const key = url.replace(/^\/out\//, '');
	if (added[key]) {
		served.add(key);
		body = `${body.toString('utf8').replace(/\n\/\/# sourceMappingURL=.*$/, '')}\n;${added[key]}\n`;
	}
	response.writeHead(200, { 'content-type': types[path.extname(file)] ?? 'application/octet-stream' }).end(body);
});
await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));

// ----------------------------------------------------------------------------------------------- Run

const { chromium } = createRequire(path.join(root, 'package.json'))('playwright');
const browser = await chromium.launch(process.env.CHROMIUM ? { executablePath: process.env.CHROMIUM } : {});
const tab = await browser.newPage();
tab.on('pageerror', error => console.error('page:', error.message));
if (process.env.ORACLE_DEBUG) { tab.on('console', message => console.error('console:', message.text())); tab.on('requestfailed', r => console.error('failed:', r.url())); }
const done = new Promise(resolve => tab.exposeFunction('__done', resolve));
// A page that never ends must not keep the machine busy.
const seconds = Number(process.env.ORACLE_SECONDS ?? 600);
const debug = process.env.ORACLE_DEBUG ? await tab.context().newCDPSession(tab) : undefined;
await debug?.send('Debugger.enable');
setTimeout(async () => {
	console.error(`gave up after ${seconds} s`);
	if (debug) {
		// Where the page is.
		const paused = new Promise(resolve => debug.once('Debugger.paused', resolve));
		await debug.send('Debugger.pause');
		for (const { functionName, url, location } of (await paused).callFrames.slice(0, 14)) {
			console.error(`  ${functionName} ${url.split('/').pop()}:${location.lineNumber + 1}`);
		}
	}
	await browser.close().catch(() => {});
	process.exit(2);
}, seconds * 1000).unref();
await tab.goto(`http://127.0.0.1:${server.address().port}/`);
const { failures, results, error } = JSON.parse(await done);
if (error) { console.error('page:', error); await browser.close(); process.exit(2); }
await browser.close();
server.close();

// Modules that only some of the test files load.
// Contributions are served only to the tests that import them.
const optional = new Set(Object.keys(added).filter(key => key.startsWith('vs/editor/contrib/')));
const missing = Object.keys(added).filter(key => !served.has(key) && !optional.has(key));
if (missing.length > 0) { throw new Error(`Monaco did not load ${missing.join(', ')}`); }
fs.writeFileSync(output, results.map(line => JSON.stringify(line)).join('\n') + '\n');
const why = new Map();
for (const result of results) {
	for (const reason of result.reasons) {
		const kind = reason.replace(/\d+/g, 'N').slice(0, 90);
		why.set(kind, (why.get(kind) ?? 0) + 1);
	}
}
for (const file of files) {
	const mine = results.filter(r => r.file === file);
	console.log(`${file.split('/').pop().padEnd(36)} ${mine.filter(r => r.reasons.length === 0).length} / ${mine.length}`);
}
for (const [kind, count] of [...why].sort((a, b) => b[1] - a[1]).slice(0, 30)) { console.log(String(count).padStart(5), kind); }
console.log(`${results.length} tests, ${results.filter(r => r.reasons.length > 0).length} not recorded, ${failures} failed`);
