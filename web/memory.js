// What JavaScript knows of the memory of the module: numbers, texts and structs. The places of the
// fields come from the module itself (`blk_layout_json`), so nobody writes them here.

const encoder = new TextEncoder();
// It keeps a U+FEFF that is in the text, as the core does.
const decoder = new TextDecoder("utf-8", { ignoreBOM: true });

const TWO_32 = 4294967296;

const RESULTS = [
    "OK", "LIMIT_REACHED", "INVALID", "SNAPSHOT_HOLDS_MEMORY", "NOTHING_TO_DO", "OUT_OF_MEMORY",
    "BUSY", "NEEDS_TOKENS", "UNSUPPORTED", "NEEDS_WIDTHS",
];

export class BlinkyError extends Error {
    constructor(message, code) {
        super(message);
        this.name = "BlinkyError";
        this.code = code;
    }
}

// The number of a line or a column. What is none, such as Infinity, would be zero for the module, and
// here it is after any other one.
export function lineOf(number) {
    return number >= 0 && number < TWO_32 ? number : TWO_32 - 1;
}

// The bytes in UTF-8 of what a page gives as a text. Half of a pair of UTF-16 becomes U+FFFD.
function bytesOf(text) {
    if (typeof text === "string") return encoder.encode(text);
    if (text instanceof ArrayBuffer) return new Uint8Array(text);
    if (ArrayBuffer.isView(text) && text.BYTES_PER_ELEMENT === 1) return text;
    throw new BlinkyError("a text is a string or its bytes in UTF-8", "invalid");
}

const SIZES = { u8: 1, u16: 2, u32: 4, i32: 4, u64: 8, pointer: 4, function: 4 };

// `WORD_LEFT` is `wordLeft`, and `word_left` too.
function camel(name) {
    return name.toLowerCase().replace(/_+([a-z0-9])/g, (_, letter) => letter.toUpperCase());
}

export class Memory {
    #data = null;
    #bytes = null;
    #structs = new Map();
    #names = new Map();
    #choices = new Map(); // Of each `named` of `optionsOf`, which are a few that do not change.

    constructor(exports) {
        this.exports = exports;
        this.numbersAt = exports.web_numbers();
        this.bufferAt = exports.web_buffer();
        this.bufferBytes = 65536;
        const size = exports.web_layout(0, 0);
        const at = this.take(size);
        exports.web_layout(at, size);
        const layout = JSON.parse(this.text(at, size));
        this.give(at, size);
        this.constants = Object.freeze(layout.constants);
        for (const [name, struct] of Object.entries(layout.structs)) {
            const fields = new Map();
            for (const [field, { offset, type }] of Object.entries(struct.fields)) {
                // `u32[2]` is two of them in a row, and what is no number is another struct.
                const [, one, count] = /^(\w+)(?:\[(\d+)\])?$/.exec(type);
                const many = count === undefined ? null : Number(count);
                fields.set(camel(field), { offset, type: one, many });
            }
            // What a page gets of one. The core has these two for itself.
            const list = [...fields].filter(([field]) => field !== "size" && field !== "reserved");
            this.#structs.set(name, { size: struct.size, fields, list });
        }
        this.results = new Map(RESULTS.map((name) => [this.constants[`BLK_${name}`], camel(name)]));
    }

    // The memory moves when it grows, and then the old views have nothing.
    get data() {
        const { buffer } = this.exports.memory;
        if (this.#data === null || this.#data.buffer !== buffer) this.#data = new DataView(buffer);
        return this.#data;
    }

    get bytes() {
        const { buffer } = this.exports.memory;
        if (this.#bytes === null || this.#bytes.buffer !== buffer) {
            this.#bytes = new Uint8Array(buffer);
        }
        return this.#bytes;
    }

    // A copy of some numbers of 32 bits, to read thousands of structs: `wordsOf` says where each
    // field is.
    words(at, count) {
        return new Uint32Array(this.exports.memory.buffer, at, count).slice();
    }

    // What a call left in `web_numbers`.
    number(index) {
        return this.data.getFloat64(this.numbersAt + 8 * index, true);
    }

    numbersSet(numbers) {
        for (const [index, number] of numbers.entries()) {
            this.data.setFloat64(this.numbersAt + 8 * index, number, true);
        }
    }

    take(bytes) {
        // The module would stop, and every document of the page with it.
        if (!(bytes > 0)) throw new BlinkyError(`${bytes} bytes are none`, "invalid");
        const at = this.exports.web_take(bytes) >>> 0;
        if (at === 0) throw new BlinkyError(`there is no memory for ${bytes} bytes`, "outOfMemory");
        return at;
    }

    give(at, bytes) {
        this.exports.web_give(at, bytes);
    }

    // A block while `use` runs.
    block(bytes, use) {
        const at = this.take(Math.max(bytes, 1));
        try {
            return use(at);
        } finally {
            this.give(at, Math.max(bytes, 1));
        }
    }

    // Copies some texts one after another, each one a string or its bytes in UTF-8, and says where
    // each one is while `use` runs.
    texts(texts, use) {
        const parts = texts.map(bytesOf);
        const total = parts.reduce((sum, part) => sum + part.length, 0);
        const copy = (at) => {
            let next = at;
            const places = parts.map((part) => {
                const place = { at: next, bytes: part.length };
                this.bytes.set(part, next);
                next += part.length;
                return place;
            });
            return use(places);
        };
        return total <= this.bufferBytes ? copy(this.bufferAt) : this.block(total, copy);
    }

    text(at, bytes) {
        return decoder.decode(this.bytes.subarray(at, at + bytes));
    }

    // Up to its zero, as the ones of C.
    textOfC(at) {
        return this.text(at, this.bytes.indexOf(0, at) - at);
    }

    // Structs -------------------------------------------------------------------------------------

    sizeOf(struct) {
        return this.#structs.get(struct).size;
    }

    #get(data, at, type) {
        switch (type) {
            case "u32":
            case "pointer":
            case "function":
                return data.getUint32(at, true);
            case "i32":
                return data.getInt32(at, true);
            case "u64":
                return data.getUint32(at, true) + TWO_32 * data.getUint32(at + 4, true);
            case "u16":
                return data.getUint16(at, true);
            case "u8":
                return data.getUint8(at);
            default:
                return this.#read(data, this.#structs.get(type), at);
        }
    }

    // A number, a struct inside of another one, or some of the same type in a row.
    #field(data, at, { offset, type, many }) {
        if (many === null) return this.#get(data, at + offset, type);
        const size = SIZES[type] ?? this.sizeOf(type);
        return Array.from({ length: many }, (_, index) =>
            this.#get(data, at + offset + index * size, type));
    }

    #read(data, { list }, at) {
        const found = {};
        for (const [name, field] of list) found[name] = this.#field(data, at, field);
        return found;
    }

    #set(at, type, value) {
        switch (type) {
            case "u32":
            case "pointer":
                this.data.setUint32(at, value, true);
                break;
            case "i32":
                this.data.setInt32(at, value, true);
                break;
            case "u64":
                // A place that is no number would be zero, and this is after the end of any text.
                if (!(value >= 0 && value < 2 ** 53)) {
                    this.data.setBigUint64(at, 2n ** 64n - 1n, true);
                    break;
                }
                this.data.setUint32(at, value % TWO_32, true);
                this.data.setUint32(at + 4, Math.floor(value / TWO_32), true);
                break;
            case "u16":
                this.data.setUint16(at, value, true);
                break;
            case "u8":
                this.data.setUint8(at, value);
                break;
            default:
                throw new BlinkyError(`a field of the type ${type} is not written`, "invalid");
        }
    }

    // All the fields of a struct, with the names of JavaScript.
    read(struct, at) {
        return this.#read(this.data, this.#structs.get(struct), at);
    }

    // So many structs in a row.
    readAll(struct, at, count) {
        const { data } = this;
        const known = this.#structs.get(struct);
        return Array.from({ length: count }, (_, index) =>
            this.#read(data, known, at + index * known.size));
    }

    // Where some fields of a struct are in the numbers of `words`, and how many of them it takes. A
    // field of a struct inside of it is `range.start`.
    wordsOf(struct, names) {
        const places = names.map((name) => {
            let inside = this.#structs.get(struct);
            let place = 0;
            for (const part of name.split(".")) {
                const { offset, type } = inside.fields.get(part);
                place += offset;
                inside = this.#structs.get(type);
            }
            return place / 4;
        });
        return { size: this.sizeOf(struct) / 4, places };
    }

    // One field, and where one is.
    field(struct, at, name) {
        return this.#field(this.data, at, this.#structs.get(struct).fields.get(name));
    }

    place(struct, at, name) {
        return at + this.#structs.get(struct).fields.get(name).offset;
    }

    fieldSet(struct, at, name, value) {
        const { offset, type } = this.#structs.get(struct).fields.get(name);
        this.#set(at + offset, type, value);
    }

    // Puts zeros, and the size of a struct that says its own.
    clear(struct, at) {
        const { size, fields } = this.#structs.get(struct);
        this.bytes.fill(0, at, at + size);
        if (fields.has("size")) this.fieldSet(struct, at, "size", size);
    }

    // A `blk_piece`.
    pieceSet(at, { at: text, bytes }) {
        this.fieldSet("blk_piece", at, "text", text);
        this.fieldSet("blk_piece", at, "textBytes", bytes);
    }

    // Names ---------------------------------------------------------------------------------------

    // The constants that start with something: `BLK_WORD_` has `start`, `end` and the others.
    names(start) {
        let names = this.#names.get(start);
        if (names === undefined) {
            names = new Map();
            for (const [name, value] of Object.entries(this.constants)) {
                if (name.startsWith(start)) names.set(camel(name.slice(start.length)), value);
            }
            this.#names.set(start, names);
        }
        return names;
    }

    named(start, name) {
        const value = this.names(start).get(name);
        if (value === undefined) throw new BlinkyError(`there is no "${name}"`, "invalid");
        return value;
    }

    // Some names, or only one, as bits.
    bits(start, names) {
        const list = typeof names === "string" ? [names] : names;
        return list.reduce((sum, name) => sum | this.named(start, name), 0);
    }

    // Writes the options of the page over the ones of a struct. An option is one of its fields; or
    // a bit of its flags, whose names start with `flags`; and one in `named` may be a name.
    options(struct, at, options, { flags = null, named = {} } = {}) {
        const { fields } = this.#structs.get(struct);
        for (const [name, value] of Object.entries(options)) {
            if (value === undefined) continue;
            if (fields.has(name) && !["size", "flags", "reserved"].includes(name)) {
                const number = typeof value === "string" ? this.named(named[name], value) : value;
                this.fieldSet(struct, at, name, Number(number));
            } else if (flags !== null && this.names(flags).has(name)) {
                const bit = this.names(flags).get(name);
                const before = this.field(struct, at, "flags");
                const now = value ? before | bit : before & ~bit;
                this.fieldSet(struct, at, "flags", now >>> 0);
            } else {
                throw new BlinkyError(`there is no option "${name}"`, "invalid");
            }
        }
    }

    // The way back: the options of a struct as `options` takes them. What a page cannot give, such
    // as a pointer, is left out.
    optionsOf(struct, at, { flags, named }) {
        const found = {};
        const bits = this.field(struct, at, "flags");
        for (const [name, bit] of this.names(flags)) found[name] = (bits & bit) !== 0;
        for (const [name, field] of this.#structs.get(struct).list) {
            if (field.type !== "u32" || name === "flags") continue;
            const value = this.#field(this.data, at, field);
            found[name] = name in named ? this.#nameOf(named[name], value, named) : value;
        }
        return found;
    }

    #nameOf(start, value, named) {
        let choices = this.#choices.get(named);
        if (choices === undefined) {
            choices = new Map();
            this.#choices.set(named, choices);
        }
        if (!choices.has(start)) choices.set(start, this.#choicesOf(start, named));
        return choices.get(start).get(value) ?? value;
    }

    // The names of a group by their numbers. `BLK_WRAP_INDENT_NONE` starts with `BLK_WRAP_` too, but
    // it is a choice of `BLK_WRAP_INDENT_`.
    #choicesOf(start, named) {
        const choices = new Map();
        const others = Object.values(named)
            .filter((other) => other !== start && other.startsWith(start));
        for (const [name, value] of Object.entries(this.constants)) {
            if (!name.startsWith(start) || choices.has(value)) continue;
            if (others.some((other) => name.startsWith(other))) continue;
            choices.set(value, camel(name.slice(start.length)));
        }
        return choices;
    }

    // Results -------------------------------------------------------------------------------------

    result(number) {
        return this.results.get(number) ?? "invalid";
    }

    // For what only fails when it is used wrong, or without memory.
    must(number, what) {
        const code = this.result(number);
        if (code !== "ok") throw new BlinkyError(`${what}: ${code}`, code);
    }
}
