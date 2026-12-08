package main

import (
	"bytes"
	"encoding/binary"
	"errors"
	"fmt"
	"os"
	"strings"
)

// appIconName is the name of an .app's icon in its Contents/Resources,
// without .icns, which Info.plist's CFBundleIconFile names.
const appIconName = "AppIcon"

// madeAppIconSource names an .app's icon cogship makes from PNGs, where the
// icon's place is named.
const madeAppIconSource = "the icon cogship makes"

// icnsChunkSizes is each image an .app's icon holds, in the order iconutil
// writes them: its OSType, and its width and height in pixels.
var icnsChunkSizes = []struct {
	osType string
	size   int
}{
	{"icp4", 16},
	{"icp5", 32},
	{"ic11", 32}, // 16 px at 2x
	{"ic12", 64}, // 32 px at 2x
	{"ic07", 128},
	{"ic13", 256}, // 128 px at 2x
	{"ic08", 256},
	{"ic14", 512}, // 256 px at 2x
	{"ic09", 512},
	{"ic10", 1024}, // 512 px at 2x
}

// icnsHeaderSize is the size of an .icns's header, and of each chunk's: a
// four-letter OSType and a big-endian 32-bit length counting the header.
const icnsHeaderSize = 8

// icnsChunk is an image of an .icns: its OSType and its PNG.
type icnsChunk struct {
	osType string
	data   []byte
}

// makeAppIcon answers an .app's icon, an .icns, and what it is made from,
// adding a warning for each size scaled up: the .icns among the files paths
// name, as it is, else one made of icnsChunkSizes from the square PNGs among
// them, or from cog's icon when they name no PNG, each size made as makeIcon
// makes it. Two .icns, an .icns that is none, and a PNG that is none or not
// square, or of another PNG's size, are each an error naming the files.
func makeAppIcon(paths []string) (icns []byte, source string, warnings []string, err error) {
	var icnsPaths []string
	for _, path := range paths {
		if isIcns(path) {
			icnsPaths = append(icnsPaths, path)
		}
	}
	if len(icnsPaths) > 1 {
		return nil, "", nil, fmt.Errorf("cogship: -icon %s are two .icns, of one icon", strings.Join(icnsPaths, " and "))
	}
	if len(icnsPaths) == 1 {
		icns, err := os.ReadFile(icnsPaths[0])
		if err != nil {
			return nil, "", nil, fmt.Errorf("cogship: -icon: %w", err)
		}
		if err := checkIcns(icns); err != nil {
			return nil, "", nil, fmt.Errorf("cogship: -icon %s is no .icns: %w", icnsPaths[0], err)
		}
		return icns, icnsPaths[0], nil, nil
	}
	sources, err := readIconSources(paths)
	if err != nil {
		return nil, "", nil, err
	}
	made := map[int][]byte{}
	var chunks []icnsChunk
	for _, chunk := range icnsChunkSizes {
		encoded, ok := made[chunk.size]
		if !ok {
			if encoded, err = makeIcon(sources, chunk.size, &warnings); err != nil {
				return nil, "", nil, err
			}
			made[chunk.size] = encoded
		}
		chunks = append(chunks, icnsChunk{chunk.osType, encoded})
	}
	return encodeIcns(chunks), madeAppIconSource, warnings, nil
}

// encodeIcns answers the .icns holding chunks, in order.
func encodeIcns(chunks []icnsChunk) []byte {
	length := icnsHeaderSize
	for _, chunk := range chunks {
		length += icnsHeaderSize + len(chunk.data)
	}
	icns := binary.BigEndian.AppendUint32([]byte("icns"), uint32(length))
	for _, chunk := range chunks {
		icns = binary.BigEndian.AppendUint32(append(icns, chunk.osType...), uint32(icnsHeaderSize+len(chunk.data)))
		icns = append(icns, chunk.data...)
	}
	return icns
}

// checkIcns answers an error unless icns begins with an .icns's header,
// whose length is icns's.
func checkIcns(icns []byte) error {
	if len(icns) < icnsHeaderSize || !bytes.HasPrefix(icns, []byte("icns")) {
		return errors.New("it does not begin with icns")
	}
	if length := binary.BigEndian.Uint32(icns[4:icnsHeaderSize]); int64(length) != int64(len(icns)) {
		return fmt.Errorf("its header gives %d bytes, and it holds %d", length, len(icns))
	}
	return nil
}
