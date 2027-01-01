package blinky

// #include "bridge.h"
import "C"

import (
	"runtime"
	"strings"
)

// Language is one of the 95 that there are, or Plain, which is its zero. FindLanguage gives the
// others.
type Language struct{ next uint32 }

// Plain is a text without a language: no colours, and no bracket that brings the other one.
var Plain = Language{}

func languageOf(index C.uint32_t) Language {
	if index == C.BLK_LANGUAGE_UNKNOWN {
		return Plain
	}
	return Language{uint32(index) + 1}
}

func (l Language) index() C.uint32_t {
	if l == Plain {
		return C.BLK_LANGUAGE_UNKNOWN
	}
	return C.uint32_t(l.next - 1)
}

// FindLanguage takes its id, as "cpp", one of its other names, as "C++", or its type, as
// "text/css". It answers false if there is none.
func FindLanguage(name string) (Language, bool) {
	var pin runtime.Pinner
	defer pin.Unpin()
	found := languageOf(C.blk_bridge_language_find(piece(&pin, name)))
	return found, found != Plain
}

// LanguageOfFile knows a file by its name, and then by the first line of its text, as "#!/bin/sh".
// It answers false if nobody knows.
func LanguageOfFile(path, text string) (Language, bool) {
	line, _, _ := strings.Cut(text, "\n")
	line = strings.TrimSuffix(line, "\r")
	var pin runtime.Pinner
	defer pin.Unpin()
	found := languageOf(C.blk_bridge_language_of_file(piece(&pin, path), piece(&pin, line)))
	return found, found != Plain
}

// String is its id, as "go", or "plaintext".
func (l Language) String() string {
	name := C.blk_bridge_language_name(l.index())
	return string(textOf(name.text, name.text_bytes))
}
