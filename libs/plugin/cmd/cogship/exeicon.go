package main

import (
	"encoding/binary"
	"errors"
	"fmt"
)

// exeIconSizes is each size, in pixels, of a Windows executable's icon made
// from PNGs: the small and large icons at 100, 125, 150 and 200 percent, and
// Explorer's largest.
var exeIconSizes = []int{16, 20, 24, 32, 40, 48, 64, 256}

// icoHeaderSize is the size of an .ico's header, an ICONDIR, and
// icoEntrySize of each image's entry after it, an ICONDIRENTRY.
const (
	icoHeaderSize = 6
	icoEntrySize  = 16
)

// exeIconImage is an image of a Windows executable's icon: its entry in the
// icon's group, as an .ico's ICONDIRENTRY gives it without the image's
// offset, and the image, a PNG or a BMP without its file header.
type exeIconImage struct {
	entry [12]byte // width, height, colours, reserved, planes, bits per pixel and the image's size
	data  []byte
}

// makeExeIcon answers the images of a Windows executable's icon, adding a
// warning for each size scaled up: the images of the
// .ico among the files paths name, as they are, else one made at each of
// exeIconSizes from the square PNGs among them, or from cog's icon when they
// name no PNG, each size made as makeIcon makes it, an .icns ignored. Two
// .ico, an .ico that is none, and a PNG that is none or not square, or of
// another PNG's size, are each an error naming the files.
func makeExeIcon(paths []string) (images []exeIconImage, warnings []string, err error) {
	icoPath, ico, err := readIconFile(paths, ".ico")
	if err != nil {
		return nil, nil, err
	}
	if icoPath != "" {
		images, err := decodeIco(ico)
		if err != nil {
			return nil, nil, fmt.Errorf("cogship: -icon %s is no .ico: %w", icoPath, err)
		}
		return images, nil, nil
	}
	sources, err := readIconSources(paths)
	if err != nil {
		return nil, nil, err
	}
	for _, size := range exeIconSizes {
		encoded, err := makeIcon(sources, size, &warnings)
		if err != nil {
			return nil, nil, err
		}
		// An entry's width and height of 0 is 256 px.
		image := exeIconImage{entry: [12]byte{byte(size), byte(size)}, data: encoded}
		binary.LittleEndian.PutUint16(image.entry[4:], 1)  // planes
		binary.LittleEndian.PutUint16(image.entry[6:], 32) // bits per pixel
		binary.LittleEndian.PutUint32(image.entry[8:], uint32(len(encoded)))
		images = append(images, image)
	}
	return images, warnings, nil
}

// encodeIconGroup answers the group of an icon of images, numbered from 1,
// as an icon group resource holds it: an .ico's header, then each image's
// entry, its number in place of its offset.
func encodeIconGroup(images []exeIconImage) []byte {
	group := binary.LittleEndian.AppendUint16(nil, 0)                    // reserved
	group = binary.LittleEndian.AppendUint16(group, 1)                   // an icon
	group = binary.LittleEndian.AppendUint16(group, uint16(len(images))) // its images
	for index, image := range images {
		group = binary.LittleEndian.AppendUint16(append(group, image.entry[:]...), uint16(index+1))
	}
	return group
}

// decodeIco answers the images of ico, or an error unless it begins with an
// icon's header, holds an image, and holds each image its entries place.
func decodeIco(ico []byte) ([]exeIconImage, error) {
	if len(ico) < icoHeaderSize || binary.LittleEndian.Uint16(ico) != 0 || binary.LittleEndian.Uint16(ico[2:]) != 1 {
		return nil, errors.New("it does not begin with an icon's header")
	}
	count := int(binary.LittleEndian.Uint16(ico[4:]))
	if count == 0 {
		return nil, errors.New("it holds no image")
	}
	if len(ico) < icoHeaderSize+count*icoEntrySize {
		return nil, fmt.Errorf("its %d entries end past its %d bytes", count, len(ico))
	}
	images := make([]exeIconImage, count)
	for index := range images {
		entry := ico[icoHeaderSize+index*icoEntrySize:][:icoEntrySize]
		size := int64(binary.LittleEndian.Uint32(entry[8:]))
		offset := int64(binary.LittleEndian.Uint32(entry[12:]))
		if offset+size > int64(len(ico)) {
			return nil, fmt.Errorf("its image %d, of %d bytes at %d, ends past its %d bytes", index+1, size, offset, len(ico))
		}
		images[index] = exeIconImage{entry: [12]byte(entry), data: ico[offset : offset+size]}
	}
	return images, nil
}
