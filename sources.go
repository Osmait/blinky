// Package sources only keeps the C of Blinky beside the Go that compiles it. A module has what is
// below its go.mod, so this one is in the root, and `go mod vendor` leaves out every folder without
// Go, unless a file embeds it. An app imports github.com/Osmait/blinky/go/blinky. ADR 0024.
package sources

import "embed"

// Nobody reads it, so the linker leaves it out of the programs.
//
//go:embed LICENSE THIRD_PARTY_NOTICES.md
//go:embed src/*/*.c src/*/*.h include/*.h grammars/*.c grammars/*.h bridge/*.c bridge/*.h
var _ embed.FS
