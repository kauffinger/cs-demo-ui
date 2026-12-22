//go:build !js

package main

import (
	"errors"
	"flag"
	"fmt"
	"os"
	"time"
)

func main() {
	demoPath := flag.String("demo", "", "CS2 demo (.dem) to read")
	outPath := flag.String("out", "", "history file to write")
	csvPath := flag.String("csv", "", "also write the records as CSV, for checking")
	repairPath := flag.String("repair-to", "", "instead: write a copy of the demo that CS2 can play, if it crashes "+
		"CS2 as it is (repair.go); exit code 3 when it plays as it is")
	flag.Parse()
	if *demoPath != "" && *repairPath != "" && *outPath == "" {
		started := time.Now()
		err := repairDemo(*demoPath, *repairPath)
		if errors.Is(err, errNoRepair) {
			os.Exit(3)
		}
		if err != nil {
			fmt.Fprintln(os.Stderr, "history: repair:", err)
			os.Exit(1)
		}
		fmt.Printf("%s: wrote %s with the first full packet's %s table moved to the saved string tables, %.1f s\n",
			*demoPath, *repairPath, repairedTable, time.Since(started).Seconds())
		return
	}
	if *demoPath == "" || *outPath == "" || *repairPath != "" {
		flag.Usage()
		os.Exit(2)
	}

	if err := run(*demoPath, *outPath, *csvPath); err != nil {
		fmt.Fprintln(os.Stderr, "history:", err)
		if errors.Is(err, errCantWrite) {
			os.Exit(4)
		}
		os.Exit(1)
	}
}
