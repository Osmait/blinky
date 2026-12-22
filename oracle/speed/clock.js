// Times what Monaco does, before Monaco loads. Monaco leaves work for later in timers, frames, idle time and messages, so
// this wraps every way it has to do that: nothing it does after a key can be missed, and the page knows when it is quiet.
(() => {
	const raw = {
		setTimeout: window.setTimeout.bind(window), clearTimeout: window.clearTimeout.bind(window),
		setInterval: window.setInterval.bind(window), microtask: window.queueMicrotask.bind(window),
		frame: window.requestAnimationFrame.bind(window), frameCancel: window.cancelAnimationFrame.bind(window),
		idle: window.requestIdleCallback.bind(window), idleCancel: window.cancelIdleCallback.bind(window),
		post: window.postMessage.bind(window), Worker: window.Worker,
	};
	const now = performance.now.bind(performance);
	const clock = {
		raw, now,
		work: 0, // Milliseconds in callbacks of Monaco since the page started.
		last: 0, // When the last one ended.
		frames: 0, // How many of them were frames.
		by: {}, // The milliseconds of each kind.
		after: undefined, // Called after each one, out of its time.
		workers: 0,
		asked: new Set(), // Questions to a worker without an answer yet.
		waiting: new Map(), // What has been asked for and has not run, with its delay.
	};
	window.__clock = clock;

	let isInside = false;
	// The end is after the promises that the callback resolved, because they run before anything else can.
	const timed = (kind, callback) => function (...values) {
		if (isInside) { return callback.apply(this, values); }
		isInside = true;
		const start = now();
		raw.microtask(() => {
			clock.last = now();
			clock.work += clock.last - start;
			clock.by[kind] = (clock.by[kind] ?? 0) + clock.last - start;
			isInside = false;
			clock.after?.();
		});
		if (kind === 'frame') { clock.frames += 1; }
		return callback.apply(this, values);
	};
	const asked = (kind, ask, cancel) => {
		const once = (callback, ...more) => {
			const work = timed(kind, callback);
			const key = `${kind} ${ask(function (...values) { clock.waiting.delete(key); return work.apply(this, values); }, ...more)}`;
			clock.waiting.set(key, kind === 'timer' ? more[0] ?? 0 : 0);
			return Number(key.split(' ')[1]);
		};
		return [once, id => { clock.waiting.delete(`${kind} ${id}`); cancel(id); }];
	};
	[window.setTimeout, window.clearTimeout] = asked('timer', raw.setTimeout, raw.clearTimeout);
	[window.requestAnimationFrame, window.cancelAnimationFrame] = asked('frame', raw.frame, raw.frameCancel);
	[window.requestIdleCallback, window.cancelIdleCallback] = asked('idle', raw.idle, raw.idleCancel);
	window.setInterval = (callback, ...more) => raw.setInterval(timed('interval', callback), ...more);

	// Monaco also posts messages to its own window, to run something as soon as possible.
	let posts = 0;
	window.postMessage = (...values) => { posts += 1; clock.waiting.set(`post ${posts}`, 0); return raw.post(...values); };
	const listen = window.addEventListener.bind(window);
	let heard = 0;
	listen('message', () => { heard += 1; clock.waiting.delete(`post ${heard}`); }, true);
	window.addEventListener = (type, callback, ...more) =>
		listen(type, type === 'message' && typeof callback === 'function' ? timed('post', callback) : callback, ...more);

	// Monaco puts the number of a question in `req`, and the same one in `seq` of its answer.
	const REQUEST = 0, REPLY = 1;
	window.Worker = class extends raw.Worker {
		constructor(...values) {
			super(...values);
			clock.workers += 1;
			super.addEventListener('message', ({ data }) => { if (data?.type === REPLY) { clock.asked.delete(data.seq); } });
		}
		postMessage(message, ...more) {
			if (message?.type === REQUEST) { clock.asked.add(message.req); }
			return super.postMessage(message, ...more);
		}
		// Monaco ends its worker when no document is left.
		terminate() { clock.asked.clear(); super.terminate(); }
		set onmessage(callback) { super.onmessage = callback && timed('worker', callback); }
		get onmessage() { return super.onmessage; }
	};

	// Nothing is waiting, and nothing has run for a while. Timers of more than three seconds are not work after a key: they
	// measure the fonts again, or let a worker go.
	const DELAY_MS_MAX = 3000;
	clock.isQuiet = still => now() - clock.last >= still && clock.asked.size === 0 && ![...clock.waiting.values()].some(delay => delay <= DELAY_MS_MAX);
	clock.quiet = async (still = 100, limit = 120000) => {
		const start = now();
		while (!clock.isQuiet(still)) {
			if (now() - start > limit) { throw new Error(`not quiet after ${limit} ms: ${[...clock.waiting].slice(0, 5).join('; ')}`); }
			await new Promise(resolve => raw.setTimeout(resolve, 10));
		}
	};
})();
