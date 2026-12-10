//go:build js

// The browser build (tools/webreport): reads the demo through the page's hudHistory object and hands the history
// file back in pieces. Nothing here opens a file or a connection.
//
//	hudHistory.size, hudHistory.name    the demo
//	hudHistory.read(offset, length)     a Uint8Array of up to length bytes, empty at the end
//	hudHistory.write(bytes)             the next piece of the history file
//	hudHistory.error                    set when the demo can't be read
//	hudHistory.isCutShort               set when the demo ends abruptly
package main

import (
	"bufio"
	"fmt"
	"io"
	"syscall/js"
)

type pageReader struct {
	page   js.Value
	offset int64
}

func (r *pageReader) Read(p []byte) (int, error) {
	if len(p) == 0 {
		return 0, nil
	}
	chunk := r.page.Call("read", float64(r.offset), len(p))
	n := js.CopyBytesToGo(p, chunk)
	if n == 0 {
		return 0, io.EOF
	}
	r.offset += int64(n)
	return n, nil
}

type pageWriter struct {
	page js.Value
}

func (w pageWriter) Write(p []byte) (int, error) {
	chunk := js.Global().Get("Uint8Array").New(len(p))
	js.CopyBytesToJS(chunk, p)
	w.page.Call("write", chunk)
	return len(p), nil
}

func readForPage(page js.Value) (err error) {
	defer func() {
		// The parser panics on input it doesn't expect.
		if r := recover(); r != nil {
			err = fmt.Errorf("the parser stopped: %v", r)
		}
	}()
	size := uint64(page.Get("size").Float())
	h, err := readDemo(bufio.NewReaderSize(&pageReader{page: page}, 1<<20), size, page.Get("name").String())
	if err != nil {
		return err
	}
	out := bufio.NewWriterSize(pageWriter{page}, 1<<20)
	if err := h.write(out); err != nil {
		return err
	}
	if err := out.Flush(); err != nil {
		return err
	}
	page.Set("isCutShort", h.isCutShort)
	return nil
}

func main() {
	page := js.Global().Get("hudHistory")
	if err := readForPage(page); err != nil {
		page.Set("error", err.Error())
	}
}
