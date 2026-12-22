// A page that is not there, for the parts of Monaco that need one to load and never draw.
import { registerHooks } from 'node:module';

registerHooks({
	load(url, context, next) {
		return url.endsWith('.css') ? { format: 'module', source: '', shortCircuit: true } : next(url, context);
	},
});
// Calling it, making one and reading from it give another one.
const page = new Proxy(function () { }, {
	get: (_, key) => key === Symbol.toPrimitive ? () => '' : key === Symbol.iterator ? undefined : page,
	apply: () => page, construct: () => page, has: () => true, set: () => true,
});
globalThis.window = new Proxy(globalThis, { get: (target, key) => key in target ? target[key] : page });
for (const name of ['document', 'matchMedia', 'location', 'HTMLElement', 'Element', 'Node', 'MutationObserver',
	'ResizeObserver', 'requestAnimationFrame', 'getComputedStyle', 'UIEvent', 'MouseEvent', 'KeyboardEvent',
	'DocumentFragment', 'customElements']) {
	if (!(name in globalThis)) { globalThis[name] = page; }
}
