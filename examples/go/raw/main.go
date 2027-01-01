// The C of Blinky from an app of Go, for what the package does not have: `go run ./examples/go/raw`.
// docs/guide/go.md says what another module writes in the place of the folder.
package main

// #cgo CFLAGS: -I${SRCDIR}/../../../include
// // The functions are in the package, which the program has when all of it is joined.
// #cgo !darwin LDFLAGS: -Wl,--unresolved-symbols=ignore-all
// #cgo darwin LDFLAGS: -Wl,-undefined,dynamic_lookup
// #include <blinky.h>
import "C"

import (
	"fmt"
	"log"
	"unsafe"

	"github.com/Osmait/blinky/go/blinky"
)

func main() {
	document, err := blinky.NewDocument("one\ntwo\n", blinky.Options{})
	if err != nil {
		log.Fatal(err)
	}
	defer document.Close()
	err = document.WithPointer(func(raw unsafe.Pointer) error {
		end := C.blk_text_end(C.blk_document_text((*C.blk_document)(raw)))
		fmt.Println(end.byte, "bytes,", end.line, "line breaks")
		return nil
	})
	if err != nil {
		log.Fatal(err)
	}
}
