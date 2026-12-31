// The types of `blinky.js`. A place is a number of bytes of the text in UTF-8.

export class BlinkyError extends Error {
    /** `outOfMemory`, `invalid`, `closed`, `busy`... After a `failure` each call throws it again, but
     * for the ones of `BlinkyText` and `info`: save the text apart, and load the module again. */
    readonly code: string;
}

/** How something went. Nothing changed unless it is `ok`. */
export type Result =
    | "ok" | "limitReached" | "invalid" | "snapshotHoldsMemory" | "nothingToDo" | "outOfMemory"
    | "busy" | "needsTokens" | "unsupported" | "needsWidths";

export type Source = string | URL | Response | BufferSource | WebAssembly.Module;

/** Without a source it is the `blinky.wasm` that is beside the script. */
export function load(source?: Source | Promise<Source>): Promise<Blinky>;

/** The value of the longest start of the name of a type, as `string` for `string.escape.cpp`. */
export function themed<Value>(
    theme: Record<string, Value>, type: string | null): Value | undefined;

export interface Blinky {
    /** The numbers of `blinky.h`, by their names there. */
    readonly constants: Readonly<Record<string, number>>;
    readonly commands: CommandName[];
    readonly languages: string[];
    memory(): { used: number; total: number };
    /** By its name, and then by its first line. */
    languageOf(path: string, firstLine?: string): string | null;
    /** A string, or the bytes of a file in UTF-8. */
    open(text?: string | Uint8Array | ArrayBuffer, options?: DocumentOptions): BlinkyDocument;
}

export interface DocumentOptions {
    /** One of `languages`, or null for none. */
    language?: string | null;
    /** Bytes for what is written and for undo. It asks for more when they end. */
    room?: number;
    /** The most cursors of an editor: 10,000. `cursorsLimit` of its settings may say fewer. */
    cursors?: number;
    /** The most marks: 10,000. */
    marks?: number;
    /** The most lines that one command may change. The usual is 5/4 of the ones of the text. */
    lines?: number;
}

export interface Range { start: number; end: number }
export interface Position { line: number; column: number }
export interface Place { byte: number; line: number; point: number; unit: number }

/** A text that is read: a document as it is now, or a snapshot. */
export interface BlinkyText {
    end(): Place;
    readonly linesCount: number;
    /** `Infinity` is the end of the text here, and in the other functions a place that is not there. */
    text(start?: number, end?: number): string;
    line(line: number): Range;
    lineText(line: number): string;
    /** The closest place there is. A column is in units of UTF-16, as in a string. */
    placeOf(position: Position): number;
    positionOf(place: number): Position;
    /** The bytes to save. Without options, the line breaks and the mark are the ones of the
     * document, and in a snapshot the ones that it had then. */
    file(options?: { newline?: Newline; hasMark?: boolean }): Uint8Array;
}

export type Newline = "lf" | "crlf";

/** The text as it was. It does not change, and `release` lets it go. */
export interface BlinkySnapshot extends BlinkyText {
    release(): void;
}

export interface DocumentInfo {
    version: number;
    /** The same number means the same text: after undo it is the old one. */
    content: number;
    newline: Newline;
    hasMark: boolean;
    isMixed: boolean;
    canUndo: boolean;
    canRedo: boolean;
    reservedBytes: number;
}

export interface Edit { start: number; end?: number; text?: string | Uint8Array }
export interface Change { start: Place; endOld: Place; endNew: Place }

export type Paint = 
    | "text" | "back" | "block" | "before" | "after" | "glyph" | "lines" | "firstLine" | "margin"
    | "number" | "ruler" | "minimap";

export interface MarkOptions {
    /** The name that comes back in the frames. */
    look: string;
    start: number;
    end?: number;
    /** `back` without it. */
    paint?: Paint | Paint[];
    grows?: MarkGrows | MarkGrows[];
    order?: number;
    owner?: number;
    lane?: number;
    flags?: MarkFlag | MarkFlag[];
}
export type MarkGrows = "startAfter" | "endAfter" | "collapses";
export type MarkFlag = 
    | "wholeLine" | "showEmpty" | "movesLetters" | "hideInComment" | "hideInString" | "isProblem"
    | "isFont" | "keepsLane" | "fromLeft" | "fromRight";
export interface Mark { readonly index: number; readonly age: number }

export interface BlinkyDocument extends BlinkyText {
    /** What was not UTF-8 was replaced, so saving it writes another text. */
    readonly wasReplaced: boolean;
    language: string | null;
    set newline(newline: Newline);
    info(): DocumentInfo;
    snapshot(): BlinkySnapshot;
    editor(options?: EditorOptions): BlinkyEditor;
    /** In order, with the places of the text before them, and all in one step of undo. */
    edit(edits: Edit[]): Result;
    changes(): { since: number; list: Change[] };
    mark(options: MarkOptions): Mark;
    markChange(mark: Mark, options: MarkOptions): boolean;
    markRemove(mark: Mark): boolean;
    markPlace(mark: Mark): Range | null;
    marksClear(owner?: number): void;
    /** Its editors and its snapshots go first. */
    close(): void;
}

export interface Selection { anchor: number; cursor: number }

export interface CommandOptions {
    selecting?: boolean;
    sticky?: boolean;
    paged?: boolean;
    wholeLine?: boolean;
    continuing?: boolean;
    keyboard?: boolean;
    wholeLineText?: boolean;
    block?: boolean;
    spacing?: boolean;
    wordOnly?: boolean;
    down?: boolean;
    autoSave?: boolean;
    withoutTokens?: boolean;
    copying?: boolean;
    keepingStrings?: boolean;
    text?: string | Uint8Array;
    /** For `paste`: one for each selection that was copied. */
    texts?: (string | Uint8Array)[];
    count?: number;
    /** Of the mouse, as `hit` says. */
    place?: number;
    aside?: number;
    visible?: number;
    from?: number;
    way?: Way;
    unitsBefore?: number;
    unitsAfter?: number;
    unitsMoved?: number;
}

/** Of words, of cases and of comments. */
export type Way =
    | "start" | "startFast" | "end" | "accessible" | "part" | "upper" | "lower" | "title"
    | "snake" | "camel" | "pascal" | "kebab" | "toggle" | "add" | "remove";

export interface Answer {
    cursorsLeftOut: number;
    /** After `limitReached` of the document: how much room it needs. Zero is another limit. */
    missingBytes: number;
    undoForgotten: number;
    isAlmostFull: number;
    /** After `needsTokens`: the line that is not coloured yet. */
    lineNeeded: number;
    isOpen: number;
    /** 1 when a box to find should show its options a moment. */
    isShowingFindOptions: number;
    textDone: number;
    transformsLeftOut: number;
    /** 1 if the text is another one than before. */
    isEdited: number;
    /** After `limitReached`: which one, as `constants.BLK_FULL_LINE`. */
    limitFull: number;
}

export interface EditorSettings {
    tabs?: boolean;
    stickyTabStops?: boolean;
    keepsOverlaps?: boolean;
    ignoresTabStops?: boolean;
    overtype?: boolean;
    keepsAutoSpaces?: boolean;
    pasteInserts?: boolean;
    emptyCutsNothing?: boolean;
    commentNoSpace?: boolean;
    commentBlanks?: boolean;
    readOnly?: boolean;
    pasteIndents?: boolean;
    pasteStringsKept?: boolean;
    trimsOnDelete?: boolean;
    /** Of the document: all its editors have it. */
    tabSize?: number;
    indentSize?: number;
    /** Up to `cursors` of the document, which is the usual one. `cursorsLeftOut` of `answer` says
     * how many did not fit. */
    cursorsLimit?: number;
    pageSize?: number;
    autoIndent?: "full" | "advanced" | "brackets" | "keep" | "none";
    closeBrackets?: Close;
    closeQuotes?: Close;
    closeComments?: Close;
    overtypeClosed?: "auto" | "always" | "never";
    deleteClosed?: "auto" | "always" | "never";
    surround?: "byLanguage" | "quotes" | "brackets" | "never";
    multiPaste?: "spread" | "full";
    matchMode?: "find" | "case" | "anyCase";
}
export type Close = "byLanguage" | "always" | "beforeWhitespace" | "never";

export type Wrap = "off" | "on" | "column" | "bounded" | "inherit";

/** What is said when an editor is opened. */
export interface EditorOptions extends ViewOptions {
    settings?: EditorSettings;
    /** Arabic and Hebrew go from right to left. It takes some 350 KB, and it cannot be changed
     * later. A row that has them has `runs`. */
    bidi?: boolean;
}

/** Pixels, where it is a size. */
export interface ViewOptions {
    /** `measure` turns it on by itself, and it is an error without one. */
    measuresLetters?: boolean;
    keepsWords?: boolean;
    cutsEscaped?: boolean;
    wrapIndicator?: boolean;
    pastLastLine?: boolean;
    rowsAroundAlways?: boolean;
    showsControl?: boolean;
    hidesProblems?: boolean;
    hidesFonts?: boolean;
    isForLongLines?: boolean;
    /** Its letters where a row may end stay. A page cannot give others, so it changes nothing. */
    keepsBreaks?: boolean;
    width?: number;
    height?: number;
    rowHeight?: number;
    /** Of a letter of ASCII, which is a column. */
    letterWidth?: number;
    /** Of a letter of East Asia, without `measure`. */
    wideWidth?: number;
    controlWidth?: number;
    /** The width of one letter. `font` is 1 for bold, 2 for italic and 3 for both. It calls nothing
     * of here. What it throws goes out when the call that asked is over. */
    measure?: ((letter: string, font: number) => number) | null;
    wrap?: Wrap;
    wrapOverrideFirst?: Wrap;
    wrapOverrideLast?: Wrap;
    wrapColumn?: number;
    wrapIndent?: "none" | "same" | "one" | "deep";
    whitespace?: "none" | "boundary" | "selected" | "trailing" | "all";
    /** To which side the lines go that no mark speaks of. It needs the option `bidi`. */
    direction?: "fromLeft" | "fromRight" | "byText";
    spaceTop?: number;
    spaceBottom?: number;
    barWidth?: number;
    barHeight?: number;
    columnsAfter?: number;
    rowsAround?: number;
    revealLeft?: number;
    revealRight?: number;
    rowBytesMax?: number;
    colourLines?: number;
    owner?: number;
}

export interface FindOptions {
    text?: string;
    replacement?: string;
    regex?: boolean;
    wholeWord?: boolean;
    matchingCase?: boolean;
    keepingCase?: boolean;
    looping?: boolean;
    /** The cursor goes to the first match. */
    moving?: boolean;
}

export interface FindState {
    count: number;
    /** The number of the match of the cursor, from one. Zero is none. */
    at: number;
    isCut: boolean;
    isBusy: boolean;
    /** False if the pattern is wrong. */
    isGood: boolean;
    leftOut: number;
    result: Result;
}

export type FindCommand =
    | "search" | "next" | "previous" | "go" | "replace" | "replaceAll" | "selectAll";

export type FoldCommand =
    | "fold" | "unfold" | "foldUp" | "unfoldUp" | "toggle" | "foldLevel" | "foldAll"
    | "unfoldAll" | "foldRest" | "unfoldRest" | "foldComments" | "foldRegions" | "unfoldRegions"
    | "toggleImports" | "make" | "removeMade" | "goParent" | "goPrevious" | "goNext";

export type RevealKind =
    | "nearest" | "center" | "centerOutside" | "top" | "bottom" | "nearTop" | "nearTopOutside";
export type RevealHow = "isMinimal" | "isMouse" | "isVertical";

export interface ViewInfo {
    rowsCount: number;
    height: number;
    scrollTop: number;
    width: number;
    scrollLeft: number;
    columnsSeen: number;
    /** Whole rows of the usual height that fit in the screen. */
    rowsSeen: number;
    wrapColumn: number;
    /** 1 if the rows are cut at the width of the view. */
    isWrappingAtWidth: number;
    pageSize: number;
    /** What the widest zone needs. */
    zonesWidth: number;
}

export interface Hit {
    aside: number;
    place: number;
    visible: number;
    row: number;
    line: number;
    isPastRow: number;
    isPastEnd: number;
    /** 1 if it is over `zone`, and then `place` is of the row after it. */
    isInZone: number;
    zone: Mark;
}

export interface Box {
    left: number;
    top: number;
    height: number;
    row: number;
    /** `constants.BLK_BOX_IS_FROM_RIGHT` if its letter goes from right to left: then it starts at its
     * right side. */
    flags: number;
}

/** Some letters that are painted in one way. */
export interface Piece {
    text: string;
    /** As `keyword.js`, for `themed`. */
    type: string | null;
    isBlanks: boolean;
    isControl: boolean;
    /** Of the marks over it, and of the brackets: `bracket1` to `bracket6` and `bracketAlone`. */
    looks: string[];
    /** Of a piece of tabs, which has nothing else, in pixels. Paint it as wide as this: a browser
     * counts its tab stops in another way. Letters are as wide as `measure` says, and have null. */
    width: number | null;
}

export interface RowDecoration {
    look: string;
    left: number;
    width: number;
    isWholeLine: boolean;
    paint: Paint[];
    lane: number;
}

/** Letters that go to one side, with their place in the row. */
export interface Run {
    left: number;
    width: number;
    isFromRight: boolean;
    /** In the order of the text, also from right to left. */
    pieces: Piece[];
}

/** The same object while what is painted is the same. */
export interface RowContent {
    /** All of them, in the order of the text. */
    readonly pieces: Piece[];
    /** From the left of the screen, if the row has letters from right to left. Then a page paints
     * these and not `pieces`, and a decoration may be in several places. */
    readonly runs: Run[] | null;
    readonly decorations: RowDecoration[];
}

export interface Row {
    row: number;
    line: number;
    /** The number of its line is only seen in the first one, which is zero. */
    rowInLine: number;
    /** From the start of everything, as `scrollTop`. */
    top: number;
    height: number;
    /** Where its letters start, if it goes on from the row before. */
    left: number;
    width: number;
    isLast: boolean;
    isCut: boolean;
    isLate: boolean;
    /** Its line goes from right to left, against the right side of the screen. */
    isFromRight: boolean;
    fold: null | "open" | "folded";
    content: RowContent;
}

/** `row` is the place in `rows`, and not the number of the row in the text. In a row with `runs` one
 * selection may be several of these. */
export interface FrameSelection {
    row: number;
    left: number;
    width: number;
    isMain: boolean;
    /** The line break is selected too. It is painted to the right of this one, or to its left in a
     * row that `isFromRight`. */
    goesOn: boolean;
}
export interface FrameCursor { row: number; left: number; isMain: boolean }
export interface FrameGuide { row: number; left: number; level: number; isActive: boolean }

export interface Frame {
    scrollTop: number;
    scrollLeft: number;
    /** Some colours are not there yet: `rest`, and another frame. */
    isLate: boolean;
    leftOut: number;
    rows: Row[];
    selections: FrameSelection[];
    cursors: FrameCursor[];
    guides: FrameGuide[];
}

export interface BlinkyEditor {
    readonly document: BlinkyDocument;
    /** Changes some, and says all of them as they are given, so they are good for another editor.
     * If one is wrong it throws, and none changes. */
    settings(options?: EditorSettings): Required<EditorSettings>;
    viewSettings(options?: ViewOptions): Required<Omit<ViewOptions, "measure">>;
    focus(hasFocus?: boolean): void;
    run(name: CommandName, options?: CommandOptions): Result;
    /** As the keyboard: a bracket closes, and Enter indents. */
    type(text: string): Result;
    answer(): Answer;
    readonly selections: Selection[];
    select(selections: { cursor: number; anchor?: number }[]): Result;
    /** The options of `paste` that put it back. */
    copied(): { text: string; texts: string[]; wholeLineText: boolean };
    word(place: number): Range | null;
    /** What is left for later. True if there is nothing more. */
    rest(ms?: number): boolean;
    fold(name: FoldCommand, options?: { levels?: number }): Result;
    foldPress(line: number, isRecursive?: boolean): Result;
    find(options?: FindOptions): Result;
    findClose(): void;
    findDo(name: FindCommand, index?: number): Result;
    findState(): FindState | null;
    findSeed(): string;
    view(): ViewInfo;
    scroll(top: number, left?: number): Result;
    reveal(start: number, options?: {
        end?: number; kind?: RevealKind; how?: RevealHow | RevealHow[] }): Result;
    hit(x: number, y: number): Hit | null;
    box(place: number, aside?: number): Box | null;
    frame(): Frame;
    close(): void;
}

/** The commands of Monaco. `BLK_DO_...` of `blinky.h` says what each one does. */
export type CommandName =
    | "moveTo" | "lastMoveTo" | "left" | "right" | "leftHalf" | "rightHalf" | "up" | "down"
    | "blankBefore" | "blankAfter" | "rowStart" | "rowFirstText" | "rowCenter" | "rowEnd"
    | "rowLastText" | "home" | "end" | "lineStart" | "lineEnd" | "top" | "bottom" | "selectAll"
    | "lineSelect" | "lastLineSelect" | "expandLine" | "columnSelect" | "columnLeft"
    | "columnRight" | "columnUp" | "columnDown" | "addUp" | "addDown" | "createCursor"
    | "wordLeft" | "wordRight" | "wordSelect" | "lastWordSelect" | "cancel" | "oneCursor"
    | "type" | "deleteLeft" | "deleteRight" | "paste" | "cut" | "tab" | "outdent" | "indent"
    | "composeStart" | "compose" | "composeEnd" | "wordDeleteLeft" | "wordDeleteRight"
    | "deleteWord" | "copyLines" | "duplicate" | "moveLines" | "sortLines" | "deleteDuplicates"
    | "reverseLines" | "deleteLines" | "lineBefore" | "lineAfter" | "deleteAllLeft"
    | "deleteAllRight" | "joinLines" | "transpose" | "caretLeft" | "caretRight"
    | "transposeLetters" | "case" | "lineComment" | "blockComment" | "trimWhitespace"
    | "cursorUndo" | "cursorRedo" | "undo" | "redo" | "indentationToSpaces" | "indentationToTabs"
    | "reindent" | "reindentSelected" | "sequenceContinue" | "sequenceCancel" | "addNextMatch"
    | "addPreviousMatch" | "moveNextMatch" | "movePreviousMatch" | "selectMatches"
    | "snippetNext" | "snippetPrevious" | "snippetFinish" | "snippetLeave" | "markSet" | "markGo"
    | "markSelect" | "markCancel" | "dropNothing" | "drop" | "valuePrevious" | "valueNext"
    | "finalBreak" | "unusualBreaks" | "bracketJump" | "bracketSelect" | "bracketSelectInside"
    | "bracketRemove" | "grow" | "shrink" | "addLineEnds" | "addToBottom" | "addToTop"
    | "nextCursor" | "previousCursor" | "lineBreak";
