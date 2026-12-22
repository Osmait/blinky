// Runs inside the page of `cursor.mjs`, before Monaco. It saves what a test does to an editor from the outside: each
// call, and the whole state after it. `cursor-steps.mjs` turns that into steps for C.
//
// A call is a step only if it comes from the test. What Monaco does inside of it is not.
(() => {
	let isOn = false, depth = 0;
	let listening = 0;         // inside a listener of a model that the test added
	let asked = [];            // what the step that runs asked the tokens
	let read = [];             // the lines whose tokens it read, as they were before it
	let revealed = [];         // what the step that runs asked the views to show
	let reading = null;        // while a step runs: the version of each model when it started, and the lines read
	let models, editors, views, trace, last, lastPlain;
	let tokenizers;            // languages that have their own colours in this test
	let highlighted;           // how many times each find controller was asked to show its options
	let snippets, sessions;    // the snippet controller of each editor, and the snippet session that a test made for it
	const commandNames = new Map(); // command -> its id, or its name in the list of Monaco

	const reset = () => {
		models = new Map(); editors = new Map(); views = new Map(); tokenizers = new Set(); highlighted = new Map(); snippets = new Map(); sessions = new Map(); last = lastPlain = undefined;
		trace = { steps: [], reasons: new Set() };
	};
	reset();
	const quiet = run => { depth++; try { return run(); } finally { depth--; } };
	class NotData extends Error { }

	// --------------------------------------------------------------------------------------------- Data

	const named = { // Classes that are only data. They travel as a list.
		Position: o => [o.lineNumber, o.column],
		Range: o => [o.startLineNumber, o.startColumn, o.endLineNumber, o.endColumn],
		Selection: o => [o.selectionStartLineNumber, o.selectionStartColumn, o.positionLineNumber, o.positionColumn],
	};
	const madeCommands = {
		LineCommentCommand: v => ({ selection: v._selection, indentSize: v._indentSize, type: v._type, insertSpace: v._insertSpace,
			ignoreEmptyLines: v._ignoreEmptyLines, ignoreFirstLine: v._ignoreFirstLine }),
		BlockCommentCommand: v => ({ selection: v._selection, insertSpace: v._insertSpace }),
		MoveLinesCommand: v => ({ selection: v._selection, isMovingDown: v._isMovingDown, autoIndent: v._autoIndent }),
		CopyLinesCommand: v => ({ selection: v._selection, isCopyingDown: v._isCopyingDown, noop: v._noop }),
		SortLinesCommand: v => ({ selection: v.selection, descending: v.descending }),
		MoveCaretCommand: v => ({ selection: v._selection, isMovingLeft: v._isMovingLeft }),
		IndentationToSpacesCommand: v => ({ selection: v.selection, tabSize: v.tabSize }),
		IndentationToTabsCommand: v => ({ selection: v.selection, tabSize: v.tabSize }),
	};
	function encode(value, level = 0) {
		if (level > 12) { throw new NotData('too deep'); }
		if (value === undefined) { return { undefined: 1 }; }
		if (value === null || typeof value === 'string' || typeof value === 'boolean') { return value; }
		if (typeof value === 'number') { return Number.isFinite(value) ? value : { number: String(value) }; }
		if (typeof value === 'function') { throw new NotData('a function'); }
		if (value instanceof RegExp) { return { regex: [value.source, value.flags] }; }
		if (models.has(value)) { return { model: models.get(value) }; }
		if (editors.has(value)) { return { editor: editors.get(value) }; }
		const name = value.constructor?.name?.replace(/^_/, '');
		if (named[name]) { return { [name]: named[name](value) }; }
		if (Array.isArray(value)) { return value.map(x => encode(x, level + 1)); }
		if (commandNames.has(value)) { return { command: commandNames.get(value) }; }
		// The tests of `ShiftCommand` make one by hand: its options and its selection are all it is.
		if (name === 'ShiftCommand') {
			return { ShiftCommand: { opts: encode(value._opts, level + 1), selection: named.Selection(value._selection) } };
		}
		// The tests of the contributions make their commands by hand, too.
		if (madeCommands[name]) { return { made: [name, encode(madeCommands[name](value), level + 1)] }; }
		if (name === 'TextModelEditSource' || name === 'EditSources') { return { source: 1 }; }
		const isPlain = [Object.prototype, null].includes(Object.getPrototypeOf(value));
		if (!isPlain) {
			if (typeof value.getEditOperations === 'function') { throw new NotData(`the command ${name}`); }
			throw new NotData(`an instance of ${name || 'an unknown class'}`);
		}
		return Object.fromEntries(Object.keys(value).map(key => [key, encode(value[key], level + 1)]));
	}

	// ---------------------------------------------------------------------------------------------- State

	function listOf(tokens) {
		const list = [];
		for (let index = 0; index < tokens.getCount(); index++) {
			// The last: `containsBalancedBrackets`, whether the bracket tree looks for brackets in it.
			list.push([tokens.getStartOffset(index), tokens.getStandardTokenType(index), tokens.getLanguageId(index),
				(tokens.getMetadata(index) & 1024) !== 0]);
		}
		return list;
	}
	// The tokens that the model keeps, without colouring more: a line that is not coloured yet has the default ones, as
	// Monaco sees it. A tokenizer of a test may count its calls, and colouring here would move its lines.
	function tokensOf(model) {
		const lines = [];
		for (let line = 1; line <= model.getLineCount(); line++) { lines.push(listOf(model.tokenization.getLineTokens(line))); }
		return lines;
	}
	function state(withColours = true) {
		return quiet(() => {
			const all = { models: [], editors: [] };
			for (const [model, id] of models) {
				if (model.isDisposed()) { all.models[id] = { disposed: 1 }; continue; }
				const options = model.getOptions();
				const one = {
					text: model.getValue(1), eol: model.getEOL() === '\r\n' ? 'crlf' : 'lf', language: model.getLanguageId(),
					options: [options.tabSize, options.indentSize, options.insertSpaces, options.trimAutoWhitespace],
				};
				if (withColours && tokenizers.has(one.language)) {
					one.tokens = tokensOf(model);
					// Whether the last line is right: until then, Monaco finds no closing bracket unmatched.
					one.complete = model.tokenization.hasAccurateTokensForLine(model.getLineCount());
				}
				all.models[id] = one;
			}
			for (const [editor, id] of editors) {
				const view = editor.getViewModel?.();
				const model = editor.getModel?.();
				all.editors[id] = view && model && !model.isDisposed()
					? { model: models.get(model), selections: view.getSelections().map(named.Selection) }
					: { closed: 1 };
				// The state of find, when the test made its controller: what it searches, and the options as they are
				// and as they look, with what overrides them.
				const find = findOf(editor);
				if (find && !all.editors[id].closed) {
					const state = find.getState();
					all.editors[id].find = [state.searchString, state.isRevealed, state.actualIsRegex, state.actualWholeWord,
						state.actualMatchCase, state.isRegex, state.wholeWord, state.matchCase, highlighted.get(find) ?? 0];
				}
				if (all.editors[id].closed) { continue; }
				// The context keys of a snippet controller, or what a session that a test made says of itself.
				const controller = snippets.get(editor), session = sessions.get(editor);
				if (controller) {
					// After undo of the whole snippet, Monaco says that it is in one until the selection changes again: its
					// event comes before the version goes back. Here it ends then.
					const isUndone = controller._modelVersionId === model.getAlternativeVersionId();
					const isIn = controller._inSnippet.get() === true && !isUndone;
					all.editors[id].snippet = [isIn, isIn && controller._hasPrevTabstop.get() === true, isIn && controller._hasNextTabstop.get() === true,
						choiceOf(isIn ? controller._session : undefined)];
				}
				if (session) {
					all.editors[id].session = [session.hasPlaceholder, session.isAtFirstPlaceholder, session.isAtLastPlaceholder,
						session.isSelectionWithinPlaceholders(), choiceOf(session)];
				}
			}
			return JSON.stringify(all);
		});
	}

	// --------------------------------------------------------------------------------------------- Steps

	function step(entry, args, run) {
		if (!isOn || depth > 0) { return run(args); }
		if (last !== undefined && state() !== last) {
			// Monaco colours in the background when the page is idle: that is a step of its own, which only colours.
			if (state(false) === lastPlain) { trace.steps.push({ language: 'background', args: [], state: last = state() }); }
			else { trace.reasons.add(`the state changed outside a step, before ${JSON.stringify(entry).slice(0, 80)}`); }
		}
		let data;
		try { data = { ...entry, args: args.map(x => encode(x)) }; }
		catch (error) {
			if (!(error instanceof NotData)) { throw error; }
			trace.reasons.add(`${entry.call ?? entry.command ?? entry.make ?? entry.language}: ${error.message}`);
			data = { ...entry, args: [] };
		}
		let answer, failed;
		asked = [];
		read = [];
		revealed = [];
		reading = { versions: new Map([...models.keys()].filter(m => !m.isDisposed()).map(m => [m, m.getVersionId()])), lines: new Set() };
		depth++;
		try {
			answer = run(args);
			// A new text leaves nothing of a session.
			if (entry.call === 'setValue') { sessions.clear(); }
		}
		catch (error) { failed = String(error?.message ?? error); }
		finally { depth--; reading = null; }
		if (answer && typeof answer.then === 'function') { trace.reasons.add(`${entry.call ?? entry.command} answered later`); }
		const after = { ...data };
		if (failed !== undefined) { after.threw = failed; }
		if (asked.length > 0) { after.asked = asked; }
		if (read.length > 0) { after.read = read; }
		if (revealed.length > 0) { after.revealed = revealed; }
		after.state = last = state();
		lastPlain = state(false);
		trace.steps.push(after);
		if (failed !== undefined) { throw new Error(failed); }
		return answer;
	}
	function choiceOf(session) {
		const active = session?.activeChoice;
		return active ? [active.choice.options.map(option => option.value), named.Range(active.range)] : null;
	}
	const findOf = editor => editor.getContribution?.('editor.contrib.findController') ?? null;
	const idOf = (map, object) => map.has(object) ? map.get(object) : undefined;
	function hookMethods(prototype, keys, where) {
		for (const key of keys) {
			const original = prototype[key];
			if (typeof original !== 'function') { console.log(`no method ${key}`); continue; }
			prototype[key] = function (...args) {
				// A listener that changes what a step is changing does it in the middle of the step: no step can say that.
				if (isOn && depth > 0 && listening > 0) { trace.reasons.add(`${key} from a listener, inside a step`); }
				if (!isOn || depth > 0) { return original.apply(this, args); }
				const on = where(this);
				if (!on) {
					trace.reasons.add(`${key} on an object made outside the test`);
					return quiet(() => original.apply(this, args));
				}
				return step({ ...on, call: key }, args, a => original.apply(this, a));
			};
		}
	}
	const onEditor = self => idOf(editors, self) !== undefined && { editor: editors.get(self) };
	const onView = self => idOf(views, self) !== undefined && { editor: views.get(self) };
	const onModel = self => idOf(models, self) !== undefined && { model: models.get(self) };

	globalThis.__cursor = {
		model: original => function (...args) {
			if (!isOn || depth > 0) { return original.apply(this, args); }
			// instantiateTextModel(services, text, languageId, options, uri)
			return step({ make: 'model', id: models.size }, args.slice(1, 4), () => {
				const model = original.apply(this, args);
				models.set(model, models.size);
				// An event of the instance, and not of its prototype: its listeners are listeners too.
				// What a command asks the tokens about a letter that it would insert, with the answer.
				const part = model.tokenization;
				const inserting = part.getTokenTypeIfInsertingCharacter;
				part.getTokenTypeIfInsertingCharacter = function (line, column, character) {
					const type = inserting.call(this, line, column, character);
					if (isOn && depth > 0) { asked.push([models.get(model), line, column, character, type]); }
					return type;
				};
				// A test that colours lines itself: a step that only changes the colours.
				for (const key of ['forceTokenization', 'tokenizeIfCheap']) {
					const colour = part[key];
					part[key] = function (...a) {
						return step({ model: models.get(model), call: key }, a, b => colour.apply(this, b));
					};
				}
				// What a step asks, before it changes the text, about the last line being right.
				const accurate = part.hasAccurateTokensForLine;
				part.hasAccurateTokensForLine = function (line) {
					const answer = accurate.call(this, line);
					const key = `${models.get(model)}:complete`;
					const isBefore = reading !== null && reading.versions.get(model) === model.getVersionId();
					if (isOn && isBefore && tokenizers.has(model.getLanguageId()) && line === model.getLineCount() && !reading.lines.has(key)) {
						reading.lines.add(key);
						read.push([models.get(model), 0, answer]);
					}
					return answer;
				};
				// A line that a step would not colour, as it is too far from the coloured ones: what wanted it is left out.
				const cheap = part.isCheapToTokenize;
				part.isCheapToTokenize = function (line) {
					const answer = cheap.call(this, line);
					const key = `${models.get(model)}:${line}:cheap`;
					const isBefore = reading !== null && reading.versions.get(model) === model.getVersionId();
					if (isOn && isBefore && !answer && tokenizers.has(model.getLanguageId()) && !reading.lines.has(key)) {
						reading.lines.add(key);
						read.push([models.get(model), line, null]);
					}
					return answer;
				};
				// The tokens of a line that a step reads before it changes the text, which it may have coloured itself.
				const lineTokens = part.getLineTokens;
				part.getLineTokens = function (line) {
					const tokens = lineTokens.call(this, line);
					const key = `${models.get(model)}:${line}`;
					const isBefore = reading !== null && reading.versions.get(model) === model.getVersionId();
					if (isOn && isBefore && tokenizers.has(model.getLanguageId()) && !reading.lines.has(key)) {
						reading.lines.add(key);
						read.push([models.get(model), line, listOf(tokens)]);
					}
					return tokens;
				};
				const decorations = model.onDidChangeDecorations;
				model.onDidChangeDecorations = (listener, ...rest) => decorations(
					(...a) => { listening++; try { return listener(...a); } finally { listening--; } }, ...rest);
				return model;
			});
		},
		editor: original => function (...args) {
			if (!isOn || depth > 0) { return original.apply(this, args); }
			// instantiateTestCodeEditor(services, model, options)
			const options = { ...(args[2] ?? {}) };
			return step({ make: 'editor', id: editors.size }, [args[1], options], () => {
				const editor = original.apply(this, args);
				editors.set(editor, editors.size);
				const view = editor.getViewModel();
				views.set(view, editors.get(editor));
				// What the view is asked to show: the only thing that a command says about the screen. As places of the
				// text, and whether it is a range or the selections of some cursors.
				const placed = range => named.Range(view.coordinatesConverter.convertViewRangeToModelRange(range));
				view?.addViewEventHandler({ handleEvents(events) {
					for (const e of events) {
						if (!isOn || e.constructor.name !== 'ViewRevealRangeRequestEvent') { continue; }
						const asked = quiet(() => e.selections ? e.selections.map(placed) : [placed(e.range)]);
						revealed.push([editors.get(editor), e.minimalReveal, e.verticalType, e.revealHorizontal, e.selections !== null, asked]);
					}
				} });
				return editor;
			});
		},
		viewModel: prototype => hookMethods(prototype, ['type', 'compositionType', 'startComposition', 'endComposition', 'paste', 'cut',
			'setSelections', 'executeEdits', 'executeCommand', 'executeCommands', 'setHiddenAreas', 'restoreCursorState',
			'setCursorColumnSelectData', 'revealAllCursors', 'pushStackElement', 'setHasFocus'], onView),
		editorWidget: prototype => hookMethods(prototype, ['setSelection', 'setSelections', 'setPosition', 'trigger', 'executeEdits',
			'executeCommand', 'executeCommands', 'updateOptions', 'setModel', 'pushUndoStop', 'popUndoStop', 'restoreViewState', 'dispose'], onEditor),
		testEditor(prototype) {
			// The text that a test adds with a decoration: what there is after it, as the function that adds it is no data.
			const change = prototype.changeDecorations;
			prototype.changeDecorations = function (...args) {
				if (!isOn || depth > 0 || !editors.has(this)) { return change.apply(this, args); }
				const hints = [];
				return step({ editor: editors.get(this), call: 'hints', hints }, [], () => {
					const answer = change.apply(this, args);
					for (const { range, options } of this.getModel().getInjectedTextDecorations()) {
						for (const [key, isAfter] of [['before', false], ['after', true]]) {
							if (!options[key]) { continue; }
							const [line, column] = isAfter ? [range.endLineNumber, range.endColumn] : [range.startLineNumber, range.startColumn];
							hints.push([line, column, isAfter, options[key].content, options[key].cursorStops ?? 0]);
						}
					}
					return answer;
				});
			};
			hookMethods(prototype, ['runCommand', 'setHasTextFocus'], onEditor);
			// A contribution that a test makes: a step with its id, as its class is no data.
			const original = prototype.registerAndInstantiateContribution;
			prototype.registerAndInstantiateContribution = function (...args) {
				if (!isOn || depth > 0 || !editors.has(this)) { return original.apply(this, args); }
				return step({ editor: editors.get(this), call: 'contribute' }, [args[0]], () => original.apply(this, args));
			};
		},
		// `change` of the state of find, when a test calls it. The editor is the one whose controller has that state.
		findState(prototype) {
			const original = prototype.change;
			prototype.change = function (...args) {
				if (!isOn || depth > 0) { return original.apply(this, args); }
				const editor = [...editors.keys()].find(one => findOf(one)?.getState?.() === this);
				if (editor === undefined) { return quiet(() => original.apply(this, args)); }
				return step({ editor: editors.get(editor), call: 'find' }, args, a => original.apply(this, a));
			};
		},
		// How many times a command asks the controller of find to show its options.
		findController(prototype) {
			const original = prototype.highlightFindOptions;
			prototype.highlightFindOptions = function (...args) {
				if (isOn) { highlighted.set(this, (highlighted.get(this) ?? 0) + 1); }
				return original.apply(this, args);
			};
		},
		snippets(prototype) {
			for (const key of ['insert', 'apply', 'next', 'prev', 'finish', 'cancel', 'dispose']) {
				const original = prototype[key];
				prototype[key] = function (...args) {
					if (!isOn || depth > 0 || !editors.has(this._editor)) { return original.apply(this, args); }
					return step({ editor: editors.get(this._editor), call: 'snippet', what: key }, args, a => {
						const answer = original.apply(this, a);
						snippets.set(this._editor, this);
						if (key === 'dispose') { snippets.delete(this._editor); }
						return answer;
					});
				};
			}
		},
		// A session without a controller, as the tests of `SnippetSession` make it. Its template and options come with its
		// `insert`.
		sessions(prototype) {
			for (const key of ['insert', 'next', 'prev', 'merge', 'dispose']) {
				const original = prototype[key];
				prototype[key] = function (...args) {
					if (!isOn || depth > 0 || !editors.has(this._editor)) { return original.apply(this, args); }
					if (key !== 'insert' && sessions.get(this._editor) !== this) { trace.reasons.add('two sessions in one editor'); }
					const given = key === 'insert' ? [this._template, this._options] : args;
					return step({ editor: editors.get(this._editor), call: 'session', what: key }, given, () => {
						const answer = original.apply(this, args);
						sessions.set(this._editor, this);
						if (key === 'dispose') { sessions.delete(this._editor); }
						return answer;
					});
				};
			}
		},
		textModel(prototype) {
			hookMethods(prototype, ['setValue', 'undo', 'redo', 'applyEdits', 'pushEditOperations', 'setEOL', 'pushEOL',
				'updateOptions', 'pushStackElement', 'popStackElement', 'detectIndentation', 'setLanguage', 'dispose'], onModel);
			const original = prototype.onDidChangeContent;
			prototype.onDidChangeContent = function (listener, ...rest) {
				if (!isOn) { return original.call(this, listener, ...rest); }
				const inside = (...args) => { listening++; try { return listener(...args); } finally { listening--; } };
				return original.call(this, inside, ...rest);
			};
		},
		commands(namespace) {
			for (const [name, command] of Object.entries(namespace)) {
				if (command && typeof command === 'object') { commandNames.set(command, command.id ?? name); }
				for (const key of ['runCoreEditorCommand', 'runEditorCommand']) {
					const original = command?.[key];
					if (typeof original !== 'function') { continue; }
					command[key] = function (...args) {
						if (!isOn || depth > 0) { return original.apply(this, args); }
						const editor = views.has(args[0]) ? views.get(args[0]) : editors.get(args[1]);
						if (editor === undefined) {
							trace.reasons.add(`${command.id} on an editor made outside the test`);
							return quiet(() => original.apply(this, args));
						}
						// The rows on the screen, for the commands that go by it. A test says which ones they are.
						const seen = String(args[1]?.to).startsWith('viewPort') ? quiet(() => args[0].getCompletelyVisibleViewRange()) : undefined;
						const screen = seen && [seen.startLineNumber, seen.endLineNumber];
						return step({ editor, command: commandNames.get(command), screen }, [key === 'runEditorCommand' ? args[2] : args[1]], () => original.apply(this, args));
					};
				}
			}
		},
		// Commands that the tests make with `new`: a method of a class that they extend, named by the `id` of each one.
		commandClass(prototype, key) {
			const original = prototype[key];
			prototype[key] = function (...args) {
				if (!isOn || depth > 0) { return original.apply(this, args); }
				const editor = editors.get(args[1]);
				if (editor === undefined) {
					trace.reasons.add(`${this.id} on an editor made outside the test`);
					return quiet(() => original.apply(this, args));
				}
				return step({ editor, command: this.id }, [args[2] ?? null], () => original.apply(this, args));
			};
		},
		// A method of a contribution of an editor, such as `trigger` of `AutoIndentOnPaste`.
		contribution(prototype, key, id) {
			const original = prototype[key];
			prototype[key] = function (...args) {
				if (!isOn || depth > 0) { return original.apply(this, args); }
				const editor = editors.get(this.editor);
				if (editor === undefined) {
					trace.reasons.add(`${id} on an editor made outside the test`);
					return quiet(() => original.apply(this, args));
				}
				return step({ editor, command: id }, [args[0] ?? null], () => original.apply(this, args));
			};
		},
		language(prototype, key, name) {
			const original = prototype[key];
			prototype[key] = function (...args) { return step({ language: name }, args, a => original.apply(this, a)); };
		},
		tokenizers(registry) {
			for (const key of ['register', 'registerFactory']) {
				const original = registry[key];
				registry[key] = function (...args) {
					if (isOn) { tokenizers.add(args[0]); }
					const made = step({ language: 'colours' }, [args[0]], () => original.apply(this, args));
					// When the test ends it takes its colours away, and the tokens go back to plain: that is no edit.
					const dispose = made?.dispose;
					if (typeof dispose === 'function') {
						made.dispose = function (...more) {
							if (!isOn) { return dispose.apply(this, more); }
							return step({ language: 'uncolours' }, [args[0]], () => { tokenizers.delete(args[0]); return dispose.apply(this, more); });
						};
					}
					return made;
				};
			}
		},
		// An error that a listener threw. Monaco goes on, but in a state that its code does not expect.
		unexpected(error) {
			if (isOn) { trace.reasons.add(`a listener threw: ${error?.message ?? error}`); }
		},
		// Insert or overtype, for all the editors.
		inputMode(mode) {
			const original = mode.setInputMode;
			mode.setInputMode = function (...args) { return step({ input: true }, args, a => original.apply(this, a)); };
		},
		start() { reset(); isOn = true; },
		stop(passed) {
			isOn = false;
			if (!passed) { trace.reasons.add('the test itself did not pass'); }
			if (trace.steps.length === 0) { trace.reasons.add('nothing was recorded'); }
			return { reasons: [...trace.reasons], steps: trace.steps };
		},
	};
})();
