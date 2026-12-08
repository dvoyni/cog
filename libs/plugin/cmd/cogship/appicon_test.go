package main

import (
	"bytes"
	"encoding/binary"
	"path/filepath"
	"strings"
	"testing"
)

func TestAnAppIconHoldsEachChunkTheFileOfItsSizeElseScaledDownOrUpWithAWarning(t *testing.T) {
	folder := t.TempDir()
	exact := writeIcon(t, folder, "exact.png", 32, 32)
	middle := writeIcon(t, folder, "middle.png", 200, 200)
	largest := writeIcon(t, folder, "largest.png", 300, 300)
	icns, source, warnings, err := makeAppIcon([]string{largest, exact, middle})
	if err != nil {
		t.Fatal(err)
	}
	if source != madeAppIconSource {
		t.Errorf("the icon is made from %q, want %q", source, madeAppIconSource)
	}
	want := []icnsChunk{
		{"icp4", scaleTestIcon(t, exact, 16)},
		{"icp5", readTestFile(t, exact)},
		{"ic11", readTestFile(t, exact)},
		{"ic12", scaleTestIcon(t, middle, 64)},
		{"ic07", scaleTestIcon(t, middle, 128)},
		{"ic13", scaleTestIcon(t, largest, 256)},
		{"ic08", scaleTestIcon(t, largest, 256)},
		{"ic14", scaleTestIcon(t, largest, 512)},
		{"ic09", scaleTestIcon(t, largest, 512)},
		{"ic10", scaleTestIcon(t, largest, 1024)},
	}
	checkIcnsChunks(t, icns, want)
	if len(warnings) != 2 {
		t.Fatalf("warned %q, want a warning for 512 px and one for 1024 px", warnings)
	}
	for index, size := range []string{"512 px", "1024 px"} {
		if !strings.Contains(warnings[index], size) || !strings.Contains(warnings[index], largest) {
			t.Errorf("warned %q, want it to name %s and %s", warnings[index], size, largest)
		}
	}
}

func TestWithoutAPNGTheAppIconIsCogsIconWithNoWarning(t *testing.T) {
	icns, _, warnings, err := makeAppIcon(nil)
	if err != nil {
		t.Fatal(err)
	}
	if len(warnings) > 0 {
		t.Errorf("warned %q, want cog's icon large enough for every size", warnings)
	}
	root := filepath.FromSlash("../../../../cog-icon.png")
	cogIcon := readTestFile(t, root)
	var want []icnsChunk
	for _, chunk := range icnsChunkSizes {
		data := cogIcon
		if chunk.size != 1024 {
			data = scaleTestIcon(t, root, chunk.size)
		}
		want = append(want, icnsChunk{chunk.osType, data})
	}
	checkIcnsChunks(t, icns, want)
}

func TestAnIcnsGivenIsTheAppIconAsItIsThePNGsBesideItIgnored(t *testing.T) {
	folder := t.TempDir()
	given := filepath.Join(folder, "Game.ICNS")
	icns := makeTestIcns("ic07", "some image")
	writeFile(t, given, string(icns))
	text := filepath.Join(folder, "text.png")
	writeFile(t, text, "no PNG")
	got, source, warnings, err := makeAppIcon([]string{text, given})
	if err != nil {
		t.Fatal(err)
	}
	if !bytes.Equal(got, icns) || source != given || len(warnings) > 0 {
		t.Errorf("answered %q from %q warning %q, want the .icns given, %q, from %s and no warning", got, source, warnings, icns, given)
	}
}

func TestTwoIcnsOrAnIcnsThatIsNoneFailNamingTheFiles(t *testing.T) {
	folder := t.TempDir()
	first := filepath.Join(folder, "first.icns")
	writeFile(t, first, string(makeTestIcns("ic07", "image")))
	second := filepath.Join(folder, "second.icns")
	writeFile(t, second, string(makeTestIcns("ic08", "image")))
	text := filepath.Join(folder, "text.icns")
	writeFile(t, text, "no icns at all")
	short := filepath.Join(folder, "short.icns")
	writeFile(t, short, string(makeTestIcns("ic07", "image")[:20]))
	wide := writeIcon(t, folder, "wide.png", 64, 32)
	for _, test := range []struct {
		paths     []string
		wantNamed []string
	}{
		{[]string{first, second}, []string{first, second, "two .icns"}},
		{[]string{text}, []string{text, "begin with icns"}},
		{[]string{short}, []string{short, "20"}},
		{[]string{filepath.Join(folder, "missing.icns")}, []string{"missing.icns"}},
		{[]string{wide}, []string{wide, "not square"}},
	} {
		_, _, _, err := makeAppIcon(test.paths)
		for _, named := range test.wantNamed {
			if err == nil || !strings.Contains(err.Error(), named) {
				t.Errorf("%q answered %v, want an error naming %s", test.paths, err, named)
			}
		}
	}
}

// makeTestIcns answers an .icns holding one chunk of osType and data.
func makeTestIcns(osType, data string) []byte {
	return encodeIcns([]icnsChunk{{osType, []byte(data)}})
}

// checkIcnsChunks checks that icns is an .icns whose header gives its
// length, holding the chunks of want, in order, each PNG of the same
// pixels.
func checkIcnsChunks(t *testing.T, icns []byte, want []icnsChunk) {
	t.Helper()
	if err := checkIcns(icns); err != nil {
		t.Fatal(err)
	}
	var chunks []icnsChunk
	for rest := icns[icnsHeaderSize:]; len(rest) > 0; {
		if len(rest) < icnsHeaderSize {
			t.Fatalf("the .icns ends in %d bytes, no chunk's header", len(rest))
		}
		length := int(binary.BigEndian.Uint32(rest[4:icnsHeaderSize]))
		if length < icnsHeaderSize || length > len(rest) {
			t.Fatalf("the chunk %s gives %d bytes, and %d are left", rest[:4], length, len(rest))
		}
		chunks = append(chunks, icnsChunk{string(rest[:4]), rest[icnsHeaderSize:length]})
		rest = rest[length:]
	}
	if len(chunks) != len(want) {
		t.Fatalf("the .icns holds %d chunks, want %d", len(chunks), len(want))
	}
	for index, chunk := range want {
		if chunks[index].osType != chunk.osType {
			t.Errorf("chunk %d is %s, want %s", index, chunks[index].osType, chunk.osType)
			continue
		}
		got := decodeTestIcon(t, chunk.osType, chunks[index].data)
		wanted := decodeTestIcon(t, chunk.osType, chunk.data)
		if got.Bounds() != wanted.Bounds() || !bytes.Equal(got.Pix, wanted.Pix) {
			t.Errorf("the %s chunk is %v of other pixels than the %v wanted", chunk.osType, got.Bounds(), wanted.Bounds())
		}
	}
}
