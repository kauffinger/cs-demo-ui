package main

import (
	"os"
	"path/filepath"
	"testing"
)

func TestTablesThatCantBeWrittenLeaveNoMeta(t *testing.T) {
	base := filepath.Join(t.TempDir(), "match")
	r := analyze(&demoData{tickRate: 64})
	if err := writeTables(base, r); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(base + ".meta.json"); err != nil {
		t.Fatal(err)
	}

	if err := os.Remove(base + ".duels.csv"); err != nil {
		t.Fatal(err)
	}
	if err := os.Mkdir(base+".duels.csv", 0o755); err != nil {
		t.Fatal(err)
	}
	if err := writeTables(base, r); err == nil {
		t.Fatal("no error")
	}
	if _, err := os.Stat(base + ".meta.json"); err == nil {
		t.Fatal("the meta file of a failed run is there")
	}
}
