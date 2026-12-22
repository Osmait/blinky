// What E6 measures, and with which settings. All of it is saved with the samples.

// The functions that Blinky has at the end of phase 4, which is when G4.4 closes, and nothing else. The README has the list
// with its reasons, and it is a question for the owner.
export const FUNCTIONS = {
	// Phase 2b.
	autoClosingBrackets: 'languageDefined', autoClosingQuotes: 'languageDefined', autoIndent: 'full', autoSurround: 'languageDefined',
	// Phase 3.
	glyphMargin: true, lineNumbers: 'on', overviewRulerLanes: 3, renderLineHighlight: 'line', scrollBeyondLastLine: false,
	// Phase 4.
	bracketPairColorization: { enabled: true }, colorDecorators: true, folding: true, links: true, matchBrackets: 'always',
	guides: { indentation: true, highlightActiveIndentation: true, bracketPairs: true },
	occurrencesHighlight: 'singleFile', selectionHighlight: true, stickyScroll: { enabled: true }, 'semanticHighlighting.enabled': true,
	unicodeHighlight: { ambiguousCharacters: true, invisibleCharacters: true },
	// Phase 5, or work of the app.
	codeLens: false, hover: { enabled: 'off' }, inlayHints: { enabled: 'off' }, inlineSuggest: { enabled: false },
	lightbulb: { enabled: 'off' }, minimap: { enabled: false }, parameterHints: { enabled: false }, quickSuggestions: false,
	suggestOnTriggerCharacters: false, wordBasedSuggestions: 'off', formatOnType: false, contextmenu: false, dropIntoEditor: { enabled: false },
	// What moves by itself would be counted as work of a key.
	automaticLayout: false, cursorBlinking: 'solid', cursorSmoothCaretAnimation: 'off', smoothScrolling: false,
	// The guess is a function of Blinky too, but the text of a session must not change what Tab does.
	detectIndentation: false, tabSize: 4, insertSpaces: true,
};

// What Monaco turns off by itself, as it comes and as far as its options go. The tree of brackets has a limit of 5,000,000
// letters without an option: `saw.brackets` says whether it was there.
export const LIMITS = {
	on: { largeFileOptimizations: true, stopRenderingLineAfter: 10000, maxTokenizationLineLength: 20000, foldingMaximumRegions: 5000 },
	off: { largeFileOptimizations: false, stopRenderingLineAfter: -1, maxTokenizationLineLength: 2 ** 31 - 1, foldingMaximumRegions: 65000 },
};

export const FRAME = { columns: 120, rows: 60, rowPixels: 20, fontPixels: 14, fontFamily: 'monospace' };
export const LANGUAGE = 'c';
export const DECORATIONS = 10000;
export const EDITS = 50000;
export const ROUNDS = 5;

export const KINDS = ['code', 'cjk', 'emoji', 'crlf', 'huge_line', 'short_lines'];
// `52000l` is the start of the text of code with that many lines: it is the file of G4.4.
export const SIZES = ['1m', '10m', '100m'];
export const FILE_OF_THE_GOAL = { kind: 'code', size: '52000l' };

// How many samples one run takes. A burst of keys is some times the 18 letters that `bench/edit.c` types. The p99 of fewer than a hundred is their worst one, and the table says so.
export const COUNTS = {
	full: { burstKeys: 180, warmMax: 12, typingBursts: 5, placed: 300, scroll: 500, decorate: 40, open: { '1m': 25, '52000l': 25, '10m': 10, '100m': 3 }, openWarm: 2 },
	small: { burstKeys: 36, warmMax: 2, typingBursts: 2, placed: 20, scroll: 30, decorate: 8, open: { '64k': 8 }, openWarm: 1 },
};

export const MINUTES_MAX = 20; // Of one run. After that Monaco gave up, and that is its result.
export const MEMORY_MAX = '6G';
export const BUSY_PERCENT_MAX = 20;

// `64k`, `10m` or `52000l`.
export function sizeOf(name) {
	const [, number, unit] = name.match(/^(\d+)([kml])$/) ?? [];
	if (!unit) { throw new Error(`a size is like 64k, 10m or 52000l, and not ${name}`); }
	const count = Number(number);
	return unit === 'l' ? { bytes: Math.max(count * 128, 4096), lines: count } : { bytes: count * (unit === 'k' ? 1024 : 1048576), lines: 0 };
}
