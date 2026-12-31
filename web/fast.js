// The other build of the module: larger, and faster in what goes over thousands of lines. It is only
// its address, for `load` or for `source` of `create`, so who does not import this carries nothing.
export const fast = new URL("./blinky-fast.wasm", import.meta.url);
