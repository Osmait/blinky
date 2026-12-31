// The types of `react.js`: the editor as a component. React and its types are of the app.
import type { ForwardRefExoticComponent, HTMLAttributes, RefAttributes } from "react";
import type { CreateOptions, Editor } from "./editor.js";

export interface BlinkyProps
    extends Omit<HTMLAttributes<HTMLDivElement>, "children" | "dangerouslySetInnerHTML" | "onChange" | "onError"> {
    /** What it has at the start. If it is another one later, only what is not the same is changed, in one step
     * of undo. Without it the text is only of the editor. */
    text?: string;
    /** One of `blinky.languages`, or null for none. */
    language?: string | null;
    /** What `create` takes. The ones of `Options` may be others later. What is only of `CreateOptions` or of
     * `TextOptions` is looked at once. */
    options?: Omit<CreateOptions, "text" | "language">;
    /** A person, or a command, changed the text. Not when `text` did. */
    onChange?: (text: string, editor: Editor) => void;
    /** There is an editor, which is also in `ref` from now on. */
    onReady?: (editor: Editor) => void;
    /** The module did not come, or failed. Without this the error goes to the nearest boundary. */
    onError?: (error: Error) => void;
}

/** An editor in a `div`, which needs a height: from `className`, or from `style`. `ref` has the editor, or null until
 * it is ready. */
export const Blinky: ForwardRefExoticComponent<BlinkyProps & RefAttributes<Editor>>;
