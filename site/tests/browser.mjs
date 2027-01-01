// A browser without a window, told what to do through a pipe, as in `tests/web/page.mjs`. It needs
// nothing but node and the Chromium that `CHROMIUM` names, and it never leaves this computer.
import { spawn } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";

export async function browserStart(chromium) {
    const profile = fs.mkdtempSync(path.join(os.tmpdir(), "blinky-site-"));
    const child = spawn(chromium, ["--headless", "--remote-debugging-pipe", "--no-sandbox", "--no-first-run",
        "--disable-extensions", "--disable-background-networking", "--disable-sync", "--hide-scrollbars",
        "--host-resolver-rules=MAP * ~NOTFOUND, EXCLUDE 127.0.0.1", `--user-data-dir=${profile}`, "about:blank"],
    { stdio: ["ignore", "ignore", "ignore", "pipe", "pipe"], detached: true });
    const waiting = new Map();
    const listeners = new Set();
    let number = 0;
    let rest = "";
    child.stdio[4].setEncoding("utf8").on("data", (data) => {
        const parts = (rest + data).split("\0");
        rest = parts.pop();
        for (const message of parts.map((part) => JSON.parse(part))) {
            const one = waiting.get(message.id);
            waiting.delete(message.id);
            if (message.error) one?.reject(new Error(message.error.message));
            else one?.resolve(message.result);
            if (message.method) for (const listener of listeners) listener(message);
        }
    });
    child.on("exit", () => {
        for (const { reject } of waiting.values()) reject(new Error("the browser ended"));
    });
    const send = (method, params = {}, sessionId = undefined) => new Promise((resolve, reject) => {
        number += 1;
        waiting.set(number, { resolve, reject });
        child.stdio[3].write(`${JSON.stringify({ id: number, method, params, sessionId })}\0`);
    });

    // A page of its own, with a size. `problems` has what went wrong in it, and `asked` its files.
    async function page({ width = 1440, height = 900, isDark = false, isPhone = false, isReduced = false,
        hasScript = true, scale = 1 } = {}) {
        const { browserContextId } = await send("Target.createBrowserContext");
        const { targetId } = await send("Target.createTarget", { url: "about:blank", browserContextId });
        const { sessionId } = await send("Target.attachToTarget", { targetId, flatten: true });
        const say = (method, params) => send(method, params, sessionId);
        const problems = [];
        const asked = [];
        listeners.add((message) => {
            if (message.sessionId !== sessionId) return;
            const { method, params } = message;
            if (method === "Runtime.exceptionThrown") {
                problems.push(params.exceptionDetails.exception?.description ?? params.exceptionDetails.text);
            } else if (method === "Log.entryAdded" && params.entry.level === "error") {
                problems.push(`${params.entry.text} ${params.entry.url ?? ""}`);
            } else if (method === "Network.responseReceived") {
                asked.push({ id: params.requestId, url: params.response.url, bytes: 0 });
            } else if (method === "Network.loadingFinished") {
                const one = asked.find(({ id }) => id === params.requestId);
                if (one) one.bytes = params.encodedDataLength;
            }
        });
        const { userAgent } = await send("Browser.getVersion");
        await Promise.all([say("Page.enable"), say("Runtime.enable"), say("Log.enable"), say("Network.enable"),
            // The tests press Ctrl, as in Linux and Windows, also if this is a Mac.
            say("Emulation.setUserAgentOverride", { userAgent, platform: "Linux x86_64" }),
            say("Emulation.setDeviceMetricsOverride", { width, height, deviceScaleFactor: scale, mobile: isPhone }),
            say("Emulation.setTouchEmulationEnabled", { enabled: isPhone }),
            say("Emulation.setScriptExecutionDisabled", { value: !hasScript }),
            say("Emulation.setEmulatedMedia", { features: [
                { name: "prefers-color-scheme", value: isDark ? "dark" : "light" },
                { name: "prefers-reduced-motion", value: isReduced ? "reduce" : "no-preference" }] })]);
        const evaluate = async (expression) => {
            const { result, exceptionDetails } = await say("Runtime.evaluate",
                { expression, awaitPromise: true, returnByValue: true });
            if (exceptionDetails) throw new Error(exceptionDetails.exception?.description);
            return result.value;
        };
        const until = async (expression, seconds = 15) => {
            for (const end = Date.now() + 1000 * seconds; Date.now() < end;) {
                if (await evaluate(expression)) return;
                await new Promise((resolve) => { setTimeout(resolve, 20); });
            }
            throw new Error(`never: ${expression}\n${problems.join("\n")}`);
        };
        // Chromium throws away the keys that come before the first frame of a page.
        const painted = () => evaluate("new Promise((resolve) => { requestAnimationFrame(() => requestAnimationFrame(() => setTimeout(resolve, 0))); })");
        return {
            say, evaluate, until, painted, problems, asked,
            async open(url) {
                await say("Page.navigate", { url });
                await until(`location.href.startsWith(${JSON.stringify(url.split("#")[0])}) && document.readyState === "complete"`);
                await painted();
            },
            async key(key, { ctrl = false, shift = false, alt = false } = {}) {
                const codes = { Enter: 13, Backspace: 8, Tab: 9, Escape: 27, End: 35, Home: 36, ArrowLeft: 37,
                    ArrowUp: 38, ArrowRight: 39, ArrowDown: 40 };
                const modifiers = (alt ? 1 : 0) + (ctrl ? 2 : 0) + (shift ? 8 : 0);
                const one = { key, modifiers, code: key.length > 1 ? key : `Key${key.toUpperCase()}`,
                    windowsVirtualKeyCode: codes[key] ?? key.toUpperCase().charCodeAt(0) };
                await say("Input.dispatchKeyEvent", { type: "rawKeyDown", ...one });
                await say("Input.dispatchKeyEvent", { type: "keyUp", ...one });
            },
            async write(text) {
                for (const letter of text) {
                    await say("Input.dispatchKeyEvent", { type: "keyDown", key: letter, text: letter });
                    await say("Input.dispatchKeyEvent", { type: "keyUp", key: letter });
                }
            },
            async click(x, y, more = {}) {
                const one = { x, y, button: "left", clickCount: 1, ...more };
                await say("Input.dispatchMouseEvent", { type: "mousePressed", ...one });
                await say("Input.dispatchMouseEvent", { type: "mouseReleased", ...one });
            },
            async tap(x, y) {
                await say("Input.dispatchTouchEvent", { type: "touchStart", touchPoints: [{ x, y }] });
                await say("Input.dispatchTouchEvent", { type: "touchEnd", touchPoints: [] });
            },
            async picture(file, { isWhole = false } = {}) {
                const { data } = await say("Page.captureScreenshot", { format: "png", captureBeyondViewport: isWhole,
                    ...(isWhole && { clip: { x: 0, y: 0, width, scale: 1,
                        height: await evaluate("document.documentElement.scrollHeight") } }) });
                fs.writeFileSync(file, Buffer.from(data, "base64"));
            },
            close: () => send("Target.disposeBrowserContext", { browserContextId }),
        };
    }

    async function stop() {
        const ended = new Promise((resolve) => { child.on("exit", resolve); });
        try {
            process.kill(-child.pid, "SIGKILL"); // Its group, which is only its own.
        } catch {
            // It ended by itself.
        }
        await ended;
        fs.rmSync(profile, { recursive: true, force: true, maxRetries: 5 });
    }
    return { page, stop };
}
