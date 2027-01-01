package blinky

// // Its warnings are for who works on Blinky, and CMake has them all.
// #cgo CFLAGS: -w -std=c11 -O2 -fvisibility=hidden -fno-builtin-bcmp
// #cgo CFLAGS: -I${SRCDIR}/../../src -I${SRCDIR}/../../include -I${SRCDIR}/../../grammars
// #cgo CFLAGS: -I${SRCDIR}/../../bridge -I${SRCDIR}/../..
// #cgo 386 CFLAGS: -msse2 -mfpmath=sse
import "C"

import (
	// It has the C, so that `go mod vendor` takes it.
	_ "github.com/Osmait/blinky"
)
