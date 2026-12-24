// One Chromium without a window, with a limit of memory and pinned to a core. It speaks its protocol through a pipe, so
// that nothing else is added to the page.
import { execFileSync, spawn } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

const FLAGS = [
	'--remote-debugging-pipe', '--no-sandbox', '--no-first-run', '--disable-extensions', '--disable-background-networking',
	'--disable-component-update', '--disable-default-apps', '--disable-sync', '--force-device-scale-factor=1', '--window-size=1600,1300',
	// It never leaves this computer.
	'--host-resolver-rules=MAP * ~NOTFOUND, EXCLUDE 127.0.0.1',
	// A frame comes as soon as there is something to paint. With 60 in each second, the processor would sleep before each key,
	// and Monaco would wake up slower than Blinky, which is measured without a pause.
	'--disable-frame-rate-limit', '--disable-gpu-vsync', '--disable-background-timer-throttling', '--disable-renderer-backgrounding',
	'--disable-backgrounding-occluded-windows',
	'--js-flags=--expose-gc',
];

const read = file => { try { return fs.readFileSync(file, 'utf8'); } catch { return ''; } };
const field = (text, name) => Number(text.match(new RegExp(`^${name}:?\\s+(\\d+)`, 'm'))?.[1] ?? 0);

// If somebody stops the harness, nothing of it stays.
const open = new Set();
for (const signal of ['SIGINT', 'SIGTERM']) {
	process.on(signal, async () => { await Promise.all([...open].map(browser => browser.close())); process.exit(130); });
}

export class Browser {
	#next = 1; #answers = new Map(); #listeners = new Map(); #rest = ''; #ended = false;

	// If it does not start, nothing of it stays: it would take part of the core of the next try.
	static async open(options) {
		const self = new Browser();
		try { await self.#start(options); } catch (error) { await self.close(); throw error; }
		return self;
	}

	async #start({ chromium, cores, memoryMax }) {
		const self = this;
		self.folder = fs.mkdtempSync(path.join(os.tmpdir(), 'blinky-e6-'));
		self.process = spawn('systemd-run', ['--user', '--scope', '-q', '-p', `MemoryMax=${memoryMax}`, '-p', 'MemorySwapMax=0', '--',
			'taskset', '-c', cores.join(','), chromium, ...FLAGS, `--user-data-dir=${self.folder}`, 'about:blank'],
			{ stdio: ['ignore', 'ignore', 'pipe', 'pipe', 'pipe'] });
		open.add(self);
		self.errors = '';
		self.process.stderr.on('data', data => { self.errors = (self.errors + data).slice(-4000); });
		self.process.on('exit', () => self.#end());
		self.process.stdio[3].on('error', () => self.#end());
		self.process.stdio[4].setEncoding('utf8').on('data', data => self.#hear(data)).on('error', () => self.#end());
		await self.send('Target.getTargets');
		// Not before the first answer: until Chromium runs, the process is still in the group of this harness.
		const group = read(`/proc/${self.process.pid}/cgroup`).trim().split('::')[1];
		self.group = `/sys/fs/cgroup${group}`;
		const targetId = await self.#pageFind();
		self.page = (await self.send('Target.attachToTarget', { targetId, flatten: true })).sessionId;
		self.workers = new Set();
		self.on('Target.attachedToTarget', ({ sessionId, targetInfo }) => { if (targetInfo.type === 'worker') { self.workers.add(sessionId); } });
		self.on('Target.detachedFromTarget', ({ sessionId }) => self.workers.delete(sessionId));
		self.on('Inspector.targetCrashed', () => { self.crashed = true; self.#end(); });
		await self.tell('Target.setAutoAttach', { autoAttach: true, waitForDebuggerOnStart: false, flatten: true });
		await self.tell('Inspector.enable');
		await self.tell('Performance.enable', { timeDomain: 'threadTicks' });
		await self.tell('Emulation.setFocusEmulationEnabled', { enabled: true });
		await self.tell('Emulation.setDeviceMetricsOverride', { width: 1600, height: 1300, deviceScaleFactor: 1, mobile: false });
	}

	// The page may come some time after the browser.
	async #pageFind() {
		for (let turn = 0; turn < 100; turn += 1) {
			const { targetInfos } = await this.send('Target.getTargets');
			const page = targetInfos.find(one => one.type === 'page');
			if (page) { return page.targetId; }
			await new Promise(resolve => setTimeout(resolve, 50));
		}
		throw new Error('Chromium opened no page');
	}

	#end() {
		this.#ended = true;
		for (const { reject } of this.#answers.values()) { reject(new Error(this.crashed ? 'the page crashed' : 'Chromium ended')); }
		this.#answers.clear();
	}
	#hear(data) {
		const parts = (this.#rest + data).split('\0');
		this.#rest = parts.pop();
		for (const part of parts) {
			const message = JSON.parse(part);
			if (message.id) {
				const { resolve, reject } = this.#answers.get(message.id) ?? {};
				this.#answers.delete(message.id);
				if (message.error) { reject?.(new Error(message.error.message)); } else { resolve?.(message.result); }
			} else {
				for (const listener of this.#listeners.get(message.method) ?? []) { listener(message.params); }
			}
		}
	}
	on(name, listener) { this.#listeners.set(name, [...this.#listeners.get(name) ?? [], listener]); }
	send(method, params = {}, sessionId = undefined) {
		if (this.#ended) { return Promise.reject(new Error(this.crashed ? 'the page crashed' : 'Chromium ended')); }
		return new Promise((resolve, reject) => {
			const id = this.#next++;
			this.#answers.set(id, { resolve, reject });
			this.process.stdio[3].write(`${JSON.stringify({ id, method, params, sessionId })}\0`);
		});
	}
	// To the page.
	tell(method, params) { return this.send(method, params, this.page); }

	async evaluate(expression) {
		const { result, exceptionDetails } = await this.tell('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true });
		if (exceptionDetails) { throw new Error(exceptionDetails.exception?.description ?? exceptionDetails.text); }
		return result.value;
	}
	async step(name, given = {}) {
		const { result, error } = JSON.parse(await this.evaluate(`e6(${JSON.stringify(name)}, ${JSON.stringify(given)})`));
		if (error) { throw new Error(error); }
		return result;
	}

	// The seconds that the main thread used of the processor, as Chromium counts them: a check from outside of the page.
	async metrics() {
		const { metrics } = await this.tell('Performance.getMetrics');
		return Object.fromEntries(metrics.filter(({ name }) => /^(Task|Script|Layout|RecalcStyle)Duration$/.test(name)).map(({ name, value }) => [name, value]));
	}

	async renderer() {
		const { processInfo } = await this.send('SystemInfo.getProcessInfo');
		// The one with the page: another one may be waiting without any.
		const pids = processInfo.filter(({ type }) => type === 'renderer').map(({ id }) => id);
		return pids.sort((a, b) => field(read(`/proc/${b}/smaps_rollup`), 'Rss') - field(read(`/proc/${a}/smaps_rollup`), 'Rss'))[0];
	}

	// The main thread of the page alone in a core, and all the rest of Chromium in the others.
	async separate(main, others) {
		const pid = await this.renderer();
		for (const process of read(`${this.group}/cgroup.procs`).trim().split('\n')) {
			for (const thread of fs.readdirSync(`/proc/${process}/task`)) {
				execFileSync('taskset', ['-p', '-c', Number(thread) === pid ? String(main) : others.join(','), thread], { stdio: 'ignore' });
			}
		}
	}

	async peakForget() {
		try { fs.writeFileSync(`/proc/${await this.renderer()}/clear_refs`, '5'); return true; } catch { return false; }
	}

	// After collecting the garbage. In bytes.
	async memory() {
		const heaps = [];
		for (const session of [this.page, ...this.workers]) {
			for (let turn = 0; turn < 3; turn += 1) { await this.send('HeapProfiler.collectGarbage', {}, session); }
			heaps.push(await this.send('Runtime.getHeapUsage', {}, session));
		}
		const pid = await this.renderer();
		const [rollup, status] = [read(`/proc/${pid}/smaps_rollup`), read(`/proc/${pid}/status`)];
		return {
			// The objects of JavaScript, what Chromium keeps for them, and the arrays that live out of the heap.
			used: heaps.reduce((sum, one) => sum + one.usedSize + (one.embedderHeapUsedSize ?? 0) + (one.backingStorageSize ?? 0), 0),
			reserved: heaps.reduce((sum, one) => sum + one.totalSize + (one.embedderHeapUsedSize ?? 0) + (one.backingStorageSize ?? 0), 0),
			heaps, dom: await this.tell('Memory.getDOMCounters'),
			process: { pss: field(rollup, 'Pss') * 1024, resident: field(rollup, 'Rss') * 1024, peak: field(status, 'VmHWM') * 1024 },
			chromium: { current: Number(read(`${this.group}/memory.current`)), peak: Number(read(`${this.group}/memory.peak`)) },
		};
	}

	// What the group has used of the processor, in microseconds.
	processorTime() { return field(read(`${this.group}/cpu.stat`), 'usage_usec'); }

	async close() {
		open.delete(this);
		const ended = new Promise(resolve => this.process.exitCode !== null || this.process.signalCode !== null ? resolve() : this.process.once('exit', resolve));
		// Only the group that was made here, and by its processes.
		const pids = this.group ? read(`${this.group}/cgroup.procs`).trim().split('\n').filter(Boolean).map(Number) : [this.process.pid];
		if (!this.#ended) { await Promise.race([this.send('Browser.close').catch(() => {}), new Promise(resolve => setTimeout(resolve, 2000))]); }
		for (const pid of pids) { try { process.kill(pid, 'SIGKILL'); } catch { /* It ended by itself. */ } }
		await ended;
		fs.rmSync(this.folder, { recursive: true, force: true, maxRetries: 5, retryDelay: 100 });
	}
}
