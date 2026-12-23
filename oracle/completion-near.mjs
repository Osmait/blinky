// How far the closest use of a word is, as `WordDistance` of Monaco says it (`suggest.localityBonus`): in its test, and
// in texts made by chance.
//
// Usage: node oracle/completion-near.mjs VSCODE OUTPUT [HOW_MANY [SEED]]
//
// Each line is [text, where the cursor is, the blocks around it from the smallest one, the word before the cursor, and
// the proposals: label, kind, how many letters before the cursor it was asked, and its distance]. Every place is a byte.
import fs from 'node:fs';
import './page.mjs';
import { monaco, random } from './lib.mjs';

const [vscode, output, howMany = '300', firstSeed = '1'] = process.argv.slice(2);
const { WordDistance } = await monaco(vscode, 'contrib/suggest/browser/wordDistance.js');
const { BracketSelectionRangeProvider } = await monaco(vscode, 'contrib/smartSelect/browser/bracketSelections.js');
const { EditorWorker } = await monaco(vscode, 'common/services/editorWebWorker.js');
const { DEFAULT_WORD_REGEXP } = await monaco(vscode, 'common/core/wordHelper.js');
const { createCodeEditorServices, instantiateTestCodeEditor } = await monaco(vscode, 'test/browser/testCodeEditor.js');
const { instantiateTextModel } = await monaco(vscode, 'test/common/testTextModel.js');
const { ILanguageConfigurationService } = await monaco(vscode, 'common/languages/languageConfigurationRegistry.js');
const { ILanguageService } = await monaco(vscode, 'common/languages/language.js');
const { DisposableStore } = await monaco(vscode, '../base/common/lifecycle.js');
const { URI } = await monaco(vscode, '../base/common/uri.js');

// It gives up after some milliseconds, and then a slow computer gets another answer.
BracketSelectionRangeProvider._maxDuration = Infinity;

const lines = [];
const labels = ['a', 'aa', 'ab', 'foo', 'bar', 'é', '12', '1.5', 'x1', 'if', 'foo-bar', 'Foo', '0x1F', ''];

async function ask(text, offset, asked) {
	const store = new DisposableStore();
	const services = createCodeEditorServices(store);
	store.add(services.get(ILanguageService).registerLanguage({ id: 'near' }));
	store.add(services.get(ILanguageConfigurationService).register('near', { brackets: [['{', '}'], ['[', ']'], ['(', ')']] }));
	const model = store.add(instantiateTextModel(services, text, 'near', undefined, URI.parse('test:///near')));
	const editor = store.add(instantiateTestCodeEditor(services, model));
	editor.updateOptions({ suggest: { localityBonus: true } });
	const position = model.getPositionAt(offset);
	editor.setPosition(position);
	const worker = new EditorWorker();
	worker.$acceptNewModel({ url: model.uri.toString(), lines: model.getLinesContent(), EOL: '\n', versionId: 1 });
	const service = {
		canComputeWordRanges: () => true,
		computeWordRanges: (uri, range) => worker.$computeWordRanges(uri.toString(), range, DEFAULT_WORD_REGEXP.source, DEFAULT_WORD_REGEXP.flags),
	};
	const distance = await WordDistance.create(service, editor);
	const [ranges] = await new BracketSelectionRangeProvider().provideSelectionRanges(model, [position]);
	const bytes = at => Buffer.byteLength(text.slice(0, at));
	const place = (line, column) => bytes(model.getOffsetAt({ lineNumber: line, column }));
	lines.push(JSON.stringify([text, bytes(offset), ranges.map(({ range }) => [place(range.startLineNumber, range.startColumn), place(range.endLineNumber, range.endColumn)]),
		model.getWordUntilPosition(position).word, asked.map(([label, kind, before]) => {
			const column = Math.max(1, position.column - before);
			return [label, kind, position.column - column, distance.distance({ lineNumber: position.lineNumber, column }, { label, kind })];
		})]));
	store.dispose();
}

if (process.argv.length < 5) {
	await ask('function abc(aa, ab){\na\n}', 23, [['a', 0, 0], ['aa', 0, 0], ['ab', 0, 0]]);
}
for (let index = 0; index < Number(howMany); index++) {
	const next = random(Number(firstSeed) * 1000003 + index), pick = list => list[next(list.length)];
	let text = '', open = [];
	for (let left = 5 + next(60); left > 0; left--) {
		const how = next(12);
		if (how < 2) { const which = next(3); text += '{[('[which]; open.push('}])'[which]); }
		else if (how < 4) { text += next(40) === 0 ? pick(['}', ']', ')']) : open.pop() ?? ' '; }
		else if (how < 6) { text += '\n'; }
		else { text += pick(labels) + pick([' ', ' ', ', ', '', '-', '.', ' = ']); }
	}
	if (next(8) !== 0) { text += open.reverse().join(next(2) ? '\n' : ''); }
	const asked = Array.from({ length: 1 + next(12) }, () => [pick(labels) || 'z', next(6) === 0 ? 17 : pick([0, 4, 28]), next(5) === 0 ? 1 + next(3) : 0]);
	await ask(text, next(text.length + 1), asked);
}
fs.writeFileSync(output, lines.join('\n') + '\n');
console.log(`${lines.length} texts`);
process.exit(0);
