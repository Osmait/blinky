// The types of `editor.js`: an editor in an element of a page.
import type {
    Blinky, BlinkyEditor, CommandName, CommandOptions, EditorSettings, Frame, Hit, Result, Source,
    ViewOptions,
} from "./blinky.js";

/** Puts an editor in an element, after what the element has, and as large as it. Answers when
 * somebody can type. */
export function create(element: Element, options?: CreateOptions): Promise<Editor>;

/** The start of the name of a type of code, and the name of its colour: `TYPES.keyword`. */
export const TYPES: Readonly<Record<string, string>>;

/** What the editor says, for who writes it in another language. */
export const WORDS: Readonly<Words>;

/** Each one is the variable of CSS `--blinky-` and its name. */
export type ColourName =
    | "back" | "text" | "dim" | "selection" | "match" | "match-current" | "guide" | "cursor"
    | "comment" | "keyword" | "type" | "string" | "number" | "operator" | "name" | "function"
    | "invalid" | "bracket1" | "bracket2" | "bracket3";

export interface Theme {
    /** `auto` is the `color-scheme` of the page. */
    scheme?: "auto" | "light" | "dark";
    /** Any colour of CSS. What is not here is the usual one. */
    colours?: Partial<Record<ColourName, string>>;
    /** Over `TYPES`. A name that is not of `ColourName` is only the class `bk-type-` and it. */
    types?: Record<string, string>;
}

/** What a key does: a command, with its options, or a function. `null` leaves it to the browser. */
export type KeyAction =
    | CommandName | [name: CommandName, options?: CommandOptions] | ((editor: Editor) => void) | null;

/** What may change later. */
export interface Options {
    theme?: "auto" | "light" | "dark" | Theme;
    readOnly?: boolean;
    /** Lines that do not fit go on in the next row. `narrow` is only in a narrow element. */
    wrap?: boolean | "narrow";
    lineNumbers?: boolean;
    tabSize?: number;
    /** False leaves Ctrl+F to the browser. */
    find?: boolean;
    /** Over the usual ones, as `{ "Ctrl+Enter": send, "Ctrl+l": null }`. Ctrl is Cmd on a Mac, where
     * Control is the other one. */
    keys?: Record<string, KeyAction>;
    /** The name of the editor for a screen reader. */
    label?: string;
    /** The `id` of what says how to leave with Tab, if the page has it. */
    describedBy?: string;
    /** The rest of the settings of the core. */
    settings?: EditorSettings;
    /** The rest of the options of the view. Its sizes, its font and `wrap` are of here. */
    view?: ViewOptions;
}

/** A text to open. */
export interface TextOptions {
    /** A string, or the bytes of a file in UTF-8. */
    text?: string | Uint8Array;
    /** One of `blinky.languages`, or null for none. */
    language?: string | null;
    /** The name of a file, for its language. */
    path?: string;
    /** Arabic and Hebrew go from right to left. */
    bidi?: boolean;
    /** The most cursors: 10,000. With fewer it takes less memory. */
    cursors?: number;
    marks?: number;
    lines?: number;
    room?: number;
}

export interface CreateOptions extends Options, TextOptions {
    /** What `load` of `@osmait/blinky` gave, or else it is loaded once for all the editors. */
    blinky?: Blinky;
    /** Where the module is, as for `load`. */
    source?: Source;
    /** What the editor says, in another language. */
    words?: Partial<Words>;
}

export interface Words {
    label: string;
    leave: string;
    left: string;
    /** With `{text}`. */
    selected: string;
    blankLine: string;
    endOfLine: string;
    space: string;
    /** With `{count}`. */
    cursors: string;
    oneCursor: string;
    find: string;
    replace: string;
    matchingCase: string;
    wholeWord: string;
    regex: string;
    previous: string;
    next: string;
    replaceOne: string;
    replaceAll: string;
    close: string;
    /** With `{at}` and `{count}`. */
    count: string;
    noResults: string;
    wrongPattern: string;
    noRoom: string;
}

export interface Events {
    /** The text changed. `core.document.changes()` says where. */
    change: Record<string, never>;
    /** It was painted: the cursors, the selection or the place may be others. */
    frame: {
        frame: Frame;
        /** How long the core took for it, and for the commands since the one before. */
        ms: number;
        /** Since the start: the commands, and the letters whose width the core asked for. */
        commands: number;
        letters: number;
    };
    focus: Record<string, never>;
    blur: Record<string, never>;
    /** A command could not be done. */
    refused: { result: Result };
    /** Something is wrong inside of the module. Only `text` can be read: save it apart. */
    failure: { error: Error };
}

export interface Editor {
    text: string;
    language: string | null;
    /** The editor of `@osmait/blinky`, with everything that it has. Call `changed` after changing something
     * with it, or do it inside of `act`. */
    readonly core: BlinkyEditor;
    readonly blinky: Blinky;
    /** What was put in the element of the page. */
    readonly element: HTMLElement;
    readonly hasFocus: boolean;
    readonly isFinding: boolean;
    /** All is being replaced, and what is typed is done after it. */
    readonly isWaiting: boolean;
    readonly hasFailed: boolean;
    /** Changes some, and says all of them. */
    options(options?: Options): Options;
    /** Answers the function that stops it. */
    on<Type extends keyof Events>(type: Type, listener: (event: Events[Type]) => void): () => void;
    run(name: CommandName, options?: CommandOptions): Result;
    /** Does something with `core`, and paints. If it answers `busy` it is done again later. */
    act(action: (core: BlinkyEditor) => Result | void): Result | void;
    focus(): void;
    findOpen(): void;
    findClose(): void;
    /** What is under the mouse, from its event. */
    hit(event: { clientX: number; clientY: number }): Hit | null;
    /** Something changed out of `act` and `run`. */
    changed(): void;
    /** A class of the page changed the font. Any other change of size is seen by itself. */
    resize(): void;
    /** Another text, that nobody sees until `show`. */
    open(options?: TextOptions): BlinkyEditor;
    /** Says which one was there, which is still open. */
    show(core: BlinkyEditor): BlinkyEditor | null;
    /** One that is not on the screen. */
    close(core: BlinkyEditor): void;
    destroy(): void;
}
