package main

import (
	"bytes"
	"encoding/binary"
	"errors"
	"os"
	"path/filepath"
	"runtime"
	"testing"

	"github.com/golang/snappy"
	"google.golang.org/protobuf/encoding/protowire"
)

func demoMessageBytes(command, tick uint64, body []byte) []byte {
	out := protowire.AppendVarint(nil, command)
	out = protowire.AppendVarint(out, tick)
	out = protowire.AppendVarint(out, uint64(len(body)))
	return append(out, body...)
}

func bytesField(out []byte, number protowire.Number, value []byte) []byte {
	out = protowire.AppendTag(out, number, protowire.BytesType)
	return protowire.AppendBytes(out, value)
}

func stringTable(name string, item string) []byte {
	table := bytesField(nil, 1, []byte(name))
	table = bytesField(table, 2, bytesField(nil, 1, []byte(item)))
	return protowire.AppendVarint(protowire.AppendTag(table, 4, protowire.VarintType), 1)
}

func stringTables(names []string, item string) []byte {
	var tables []byte
	for _, name := range names {
		tables = bytesField(tables, 1, stringTable(name, name+" "+item))
	}
	return tables
}

func testDemo(savedTables []string, firstEntry string, firstTables ...string) []byte {
	full := bytesField(nil, 1, stringTables(firstTables, firstEntry))
	full = bytesField(full, 2, bytesField(nil, 3, []byte{0x04, 0x0B, 0xAA, 0x55}))
	later := bytesField(bytesField(nil, 1, bytesField(nil, 1, stringTable(repairedTable, "later"))), 2, nil)

	body := demoMessageBytes(1, 0xFFFFFFFF, []byte("file header"))
	body = append(body, demoMessageBytes(8, 0xFFFFFFFF, []byte("sign-on"))...)
	if savedTables != nil {
		saved := snappy.Encode(nil, stringTables(savedTables, "at sign-on"))
		body = append(body, demoMessageBytes(demStringTables|demIsCompressed, 0xFFFFFFFF, saved)...)
	}
	body = append(body, demoMessageBytes(7|demIsCompressed, 1, snappy.Encode(nil, []byte("packet at tick 1")))...)
	body = append(body, demoMessageBytes(demFullPacket|demIsCompressed, 1, snappy.Encode(nil, full))...)
	body = append(body, demoMessageBytes(7, 2, []byte("packet at tick 2"))...)
	body = append(body, demoMessageBytes(demFullPacket, 3841, later)...)
	spawnGroups := demoHeaderSize + len(body)
	body = append(body, demoMessageBytes(15, 3841, nil)...)
	fileInfo := demoHeaderSize + len(body)
	body = append(body, demoMessageBytes(2, 3841, []byte{0x10, 0x81, 0x1E})...)

	header := []byte(demoStamp)
	header = binary.LittleEndian.AppendUint32(header, uint32(fileInfo))
	header = binary.LittleEndian.AppendUint32(header, uint32(spawnGroups))
	return append(header, body...)
}

func writeTemp(t *testing.T, name string, data []byte) string {
	t.Helper()
	path := filepath.Join(t.TempDir(), name)
	if err := os.WriteFile(path, data, 0o644); err != nil {
		t.Fatal(err)
	}
	return path
}

func firstMessage(t *testing.T, data []byte, kind uint64) demoMessage {
	t.Helper()
	at := demoHeaderSize
	for at < len(data) {
		command, n1 := protowire.ConsumeVarint(data[at:])
		tick, n2 := protowire.ConsumeVarint(data[at+n1:])
		size, n3 := protowire.ConsumeVarint(data[at+n1+n2:])
		end := at + n1 + n2 + n3 + int(size)
		if command&^demIsCompressed == kind {
			body := data[at+n1+n2+n3 : end]
			if command&demIsCompressed != 0 {
				decoded, err := snappy.Decode(nil, body)
				if err != nil {
					t.Fatal(err)
				}
				body = decoded
			}
			return demoMessage{start: int64(at), end: int64(end), command: command, tick: tick, body: body}
		}
		at = end
	}
	t.Fatalf("no message of kind %d", kind)
	return demoMessage{}
}

func tablesOf(t *testing.T, stringTables []byte) (names []string, byName map[string][]byte) {
	t.Helper()
	byName = map[string][]byte{}
	err := eachField(stringTables, func(n protowire.Number, k protowire.Type, f, v []byte) error {
		names = append(names, tableName(v))
		byName[tableName(v)] = v
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	return names, byName
}

func fullPacketFields(t *testing.T, fullPacket []byte) (tables, packet []byte) {
	t.Helper()
	err := eachField(fullPacket, func(n protowire.Number, k protowire.Type, f, v []byte) error {
		if n == 1 {
			tables = v
		} else if n == 2 {
			packet = f
		}
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	return tables, packet
}

func commandAt(t *testing.T, data []byte, headerAt int) uint64 {
	t.Helper()
	offset := binary.LittleEndian.Uint32(data[headerAt:])
	command, n := protowire.ConsumeVarint(data[offset:])
	if n < 0 {
		t.Fatalf("offset %d at %d isn't a message", offset, headerAt)
	}
	return command
}

func TestRepairMovesTheFirstFullPacketsBaselineTable(t *testing.T) {
	original := testDemo([]string{repairedTable, "userinfo"}, "at tick 1", repairedTable, "userinfo", "AnimAssetData")
	in := writeTemp(t, "faceit.dem", original)
	out := filepath.Join(t.TempDir(), "playable.dem")
	if err := repairDemo(in, out); err != nil {
		t.Fatal(err)
	}
	repaired, err := os.ReadFile(out)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(out + ".partial"); !os.IsNotExist(err) {
		t.Errorf("the partial file is left")
	}

	full := firstMessage(t, repaired, demFullPacket)
	originalFull := firstMessage(t, original, demFullPacket)
	if full.command != demFullPacket|demIsCompressed || full.tick != 1 {
		t.Errorf("full packet command %d tick %d, want it compressed at tick 1", full.command, full.tick)
	}
	tables, packet := fullPacketFields(t, full.body)
	originalTables, originalPacket := fullPacketFields(t, originalFull.body)
	if names, _ := tablesOf(t, tables); len(names) != 2 || names[0] != "userinfo" || names[1] != "AnimAssetData" {
		t.Errorf("full packet tables %v, want userinfo and AnimAssetData in their order", names)
	}
	if !bytes.Equal(originalPacket, packet) {
		t.Errorf("the packet in the full packet changed")
	}

	saved := firstMessage(t, repaired, demStringTables)
	originalSaved := firstMessage(t, original, demStringTables)
	if saved.command != demStringTables|demIsCompressed || saved.tick != 0xFFFFFFFF {
		t.Errorf("saved tables command %d tick %d, want them compressed at the sign-on", saved.command, saved.tick)
	}
	names, byName := tablesOf(t, saved.body)
	_, originalByName := tablesOf(t, originalSaved.body)
	_, fullByName := tablesOf(t, originalTables)
	if len(names) != 2 || names[0] != repairedTable || names[1] != "userinfo" {
		t.Errorf("saved tables %v, want instancebaseline and userinfo in their order", names)
	}
	if !bytes.Equal(byName[repairedTable], fullByName[repairedTable]) {
		t.Errorf("the saved instancebaseline isn't the full packet's")
	}
	if !bytes.Equal(byName["userinfo"], originalByName["userinfo"]) {
		t.Errorf("the saved userinfo changed")
	}

	if !bytes.Equal(original[demoHeaderSize:originalSaved.start], repaired[demoHeaderSize:saved.start]) {
		t.Errorf("the start of the demo changed")
	}
	if !bytes.Equal(original[originalSaved.end:originalFull.start], repaired[saved.end:full.start]) {
		t.Errorf("the packet between the two changed")
	}
	if !bytes.Equal(original[originalFull.end:], repaired[full.end:]) {
		t.Errorf("the end of the demo changed")
	}
	if !bytes.Contains(repaired, []byte("later")) {
		t.Errorf("the later full packet's table went")
	}
	if commandAt(t, repaired, 8) != 2 || commandAt(t, repaired, 12) != 15 {
		t.Errorf("the header's offsets don't point at the file info and spawn groups")
	}
}

func TestRepairLeavesOtherDemos(t *testing.T) {
	saved := []string{repairedTable, "userinfo"}
	for _, demo := range []struct {
		why  string
		data []byte
	}{
		{"userinfo only in the full packet", testDemo(saved, "at tick 1", "userinfo")},
		{"no tables in the full packet", testDemo(saved, "at tick 1")},
		{"no entry added, as in AK_spread_test", testDemo(saved, "at sign-on", repairedTable, "userinfo")},
		{"no saved tables", testDemo(nil, "at tick 1", repairedTable, "userinfo")},
		{"no saved instancebaseline", testDemo([]string{"userinfo"}, "at tick 1", repairedTable, "userinfo")},
		{"not a demo", []byte("not a demo at all, just text")},
	} {
		in := writeTemp(t, "a.dem", demo.data)
		out := filepath.Join(t.TempDir(), "playable.dem")
		if err := repairDemo(in, out); !errors.Is(err, errNoRepair) {
			t.Errorf("%s: %v, want errNoRepair", demo.why, err)
		}
		if _, err := os.Stat(out); !os.IsNotExist(err) {
			t.Errorf("%s: a copy was written", demo.why)
		}
	}
	if err := repairDemo(filepath.Join(t.TempDir(), "missing.dem"), "x.dem"); err == nil ||
		errors.Is(err, errNoRepair) {
		t.Errorf("a missing demo: %v, want an error", err)
	}
}

func TestRepairRefusesAHugeDecompressedSize(t *testing.T) {
	claimsAGigabyte := append(binary.AppendUvarint(nil, 1<<30), 0, 'x')
	demo := append([]byte(demoStamp), make([]byte, 8)...)
	demo = append(demo, demoMessageBytes(demFullPacket|demIsCompressed, 1, claimsAGigabyte)...)
	in := writeTemp(t, "a.dem", demo)

	var before, after runtime.MemStats
	runtime.ReadMemStats(&before)
	err := repairDemo(in, filepath.Join(t.TempDir(), "playable.dem"))
	runtime.ReadMemStats(&after)
	if err == nil || errors.Is(err, errNoRepair) {
		t.Errorf("%v, want an error", err)
	}
	if allocated := after.TotalAlloc - before.TotalAlloc; allocated > 64<<20 {
		t.Errorf("allocated %d MB for a %d-byte demo", allocated>>20, len(demo))
	}
}
