"use client";
// The editor as a component of React: `<Blinky text={text} onChange={setText} />`. It draws an empty element,
// also in a server, and the editor goes in it when the page has it. The types are in `react.d.ts`.
import { createElement, forwardRef, useEffect, useImperativeHandle, useRef, useState } from "react";
import { create } from "./editor.js";

// What an option is again when it is taken out.
const USUAL = { theme: "auto", readOnly: false, wrap: false, lineNumbers: true, find: true, keys: {} };
const TOLD_MOST = 100;

const isObject = (one) => typeof one === "object" && one !== null && [Object.prototype, null, Array.prototype]
    .includes(Object.getPrototypeOf(one));

// Two functions are the same here: the one of now is looked for when it is called.
function isSame(one, other) {
    if (Object.is(one, other)) return true;
    if (typeof one === "function" && typeof other === "function") return true;
    if (!isObject(one) || !isObject(other)) return false;
    const names = Object.keys(one);
    return names.length === Object.keys(other).length &&
        names.every((name) => Object.hasOwn(other, name) && isSame(one[name], other[name]));
}

export const Blinky = forwardRef(function Blinky(props, ref) {
    const { text, language, options, onChange, onReady, onError, ...rest } = props;
    const place = useRef(null);
    const latest = useRef(props);
    const [editor, setEditor] = useState(null);
    const [failure, setFailure] = useState(null);
    // The text that was last in `text`, and the ones that `onChange` gave and did not come back yet.
    const seen = useRef(undefined);
    const told = useRef([]);
    const isSetting = useRef(false);
    const left = useRef(null); // What it had when it went away, for when React brings it back.
    const given = useRef(null); // The options that the editor has.

    useEffect(() => { latest.current = props; });

    // The functions of `keys` are the ones of the last time that it was drawn.
    const optionsOf = (now = {}) => ({ ...now, ...(now.keys && { keys: Object.fromEntries(
        Object.entries(now.keys).map(([key, action]) => [key, typeof action !== "function" ? action
            : (one) => latest.current.options?.keys?.[key]?.(one)])) }) });

    useEffect(() => {
        let isGone = false;
        let made = null;
        const fail = (error) => {
            const { onError } = latest.current;
            if (onError) onError(error);
            else setFailure(error);
        };
        const start = latest.current;
        seen.current = start.text;
        given.current = start.options;
        told.current = [];
        create(place.current, { ...optionsOf(start.options), text: left.current ?? start.text ?? "",
            ...(start.language !== undefined && { language: start.language }) }).then((one) => {
            // The strict mode takes the first one away before it is here.
            if (isGone) return one.destroy();
            made = one;
            one.on("change", () => {
                const { onChange } = latest.current;
                if (isSetting.current || !onChange) return;
                const { text } = one;
                told.current.push(text);
                if (told.current.length > TOLD_MOST) told.current.shift();
                onChange(text, one);
            });
            one.on("failure", ({ error }) => fail(error));
            return setEditor(one);
        }).catch((error) => { if (!isGone) fail(error); });
        return () => {
            isGone = true;
            if (made === null) return;
            left.current = made.text;
            made.destroy();
            setEditor(null);
        };
    }, []);

    useEffect(() => { if (editor !== null) latest.current.onReady?.(editor); }, [editor]);

    useEffect(() => {
        if (editor === null || text === undefined || text === seen.current) return;
        seen.current = text;
        // What a person wrote comes back some time later, and then there may be more letters already.
        const index = told.current.lastIndexOf(text);
        if (index >= 0) {
            told.current.splice(0, index + 1);
            return;
        }
        told.current = [];
        isSetting.current = true;
        try {
            editor.text = text;
        } finally {
            isSetting.current = false;
        }
    }, [editor, text]);

    useEffect(() => {
        if (editor === null || language === undefined || language === editor.language) return;
        editor.language = language;
    }, [editor, language]);

    useEffect(() => {
        if (editor === null || isSame(given.current, options)) return;
        given.current = options;
        editor.options({ ...USUAL, ...optionsOf(options) });
    });

    useImperativeHandle(ref, () => editor, [editor]);
    if (failure !== null) throw failure; // For the nearest boundary of errors.
    return createElement("div", { ...rest, ref: place });
});
