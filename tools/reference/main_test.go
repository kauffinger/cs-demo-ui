package main

import (
	"os"
	"path/filepath"
	"testing"
)

func TestADemoThatCantBeReadLeavesNoFiles(t *testing.T) {
	dir := t.TempDir()
	demo := filepath.Join(dir, "text.dem")
	if err := os.WriteFile(demo, []byte("this isn't a demo, only text long enough for a header"), 0o600); err != nil {
		t.Fatal(err)
	}
	names := []string{"ref.csv", "commands.csv", "shots.csv", "rounds.csv", "hurts.csv"}
	paths := make([]string, len(names))
	for i, name := range names {
		paths[i] = filepath.Join(dir, name)
	}
	if err := writeAll(demo, paths...); err == nil {
		t.Fatal("a text file was read without an error")
	}
	left, err := os.ReadDir(dir)
	if err != nil {
		t.Fatal(err)
	}
	if len(left) != 1 {
		t.Errorf("files left beside the demo: %v", left)
	}
}
