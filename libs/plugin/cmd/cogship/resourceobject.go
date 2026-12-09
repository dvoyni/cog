package main

import (
	"cmp"
	"debug/pe"
	"encoding/binary"
	"fmt"
	"slices"
)

// The types of the resources cogship writes into a Windows executable: an
// icon's image, an icon's group, naming its images, and the version.
const (
	exeResourceTypeIcon      = 3
	exeResourceTypeIconGroup = 14
	exeResourceTypeVersion   = 16
)

// The sizes of a resource directory's header, of its entry and of a
// resource's data entry, and the bit of an entry pointing to a directory.
const (
	resourceDirectorySize   = 16
	resourceEntrySize       = 8
	resourceDataEntrySize   = 16
	resourceSubdirectoryBit = 0x80000000
)

// coffSectionFlags is the resource section's characteristics: initialized
// data, aligned on four bytes, read.
const coffSectionFlags = pe.IMAGE_SCN_CNT_INITIALIZED_DATA | 0x00300000 | pe.IMAGE_SCN_MEM_READ

// usEnglishLanguage is the language of every resource cogship writes, US
// English, which the version resource's strings are in too.
const usEnglishLanguage = 0x0409

// coffStaticSymbolClass is the storage class of the symbol naming the
// section, which each relocation is relative to.
const coffStaticSymbolClass = 3

// coffTargets is, for each GOARCH a Windows executable is built for, the
// COFF machine and the relocation type of an address relative to the
// image's base.
var coffTargets = map[string]struct {
	machine        uint16
	relocationType uint16
}{
	"386":   {pe.IMAGE_FILE_MACHINE_I386, 7},
	"amd64": {pe.IMAGE_FILE_MACHINE_AMD64, 3},
	"arm64": {pe.IMAGE_FILE_MACHINE_ARM64, 2},
}

// exeResource is a resource a Windows executable holds, of US English:
// its type, its number and its data.
type exeResource struct {
	resourceType uint16
	id           uint16
	data         []byte
}

// encodeResourceObject answers a COFF object for goarch, a .syso go build
// links into a Windows executable, whose one section, .rsrc, holds the
// resources: a directory of their types, each a directory of their numbers,
// each a directory of their one language, US English, pointing to their
// data, each data entry's address relocated to the image's. A goarch of no
// COFF machine cogship knows is an error.
func encodeResourceObject(goarch string, resources []exeResource) ([]byte, error) {
	target, ok := coffTargets[goarch]
	if !ok {
		return nil, fmt.Errorf("cogship: no Windows executable's resources for GOARCH %s, only 386, amd64 and arm64", goarch)
	}
	resources = slices.SortedFunc(slices.Values(resources), func(a, b exeResource) int {
		return cmp.Or(cmp.Compare(a.resourceType, b.resourceType), cmp.Compare(a.id, b.id))
	})
	var typeGroups [][]exeResource
	for _, each := range resources {
		if len(typeGroups) == 0 || typeGroups[len(typeGroups)-1][0].resourceType != each.resourceType {
			typeGroups = append(typeGroups, nil)
		}
		typeGroups[len(typeGroups)-1] = append(typeGroups[len(typeGroups)-1], each)
	}
	// The section lays the root directory, each type's directory, each
	// number's directory, the data entries and the data, in that order,
	// each size a multiple of 8, so that the data starts on 8 bytes.
	typeDirectoryOffset := resourceDirectorySize + len(typeGroups)*resourceEntrySize
	idDirectoryOffset := typeDirectoryOffset + len(typeGroups)*resourceDirectorySize + len(resources)*resourceEntrySize
	dataEntryOffset := idDirectoryOffset + len(resources)*(resourceDirectorySize+resourceEntrySize)
	dataOffset := dataEntryOffset + len(resources)*resourceDataEntrySize
	section := appendResourceDirectory(nil, len(typeGroups))
	for _, typeGroup := range typeGroups {
		section = appendResourceEntry(section, typeGroup[0].resourceType, resourceSubdirectoryBit|uint32(typeDirectoryOffset))
		typeDirectoryOffset += resourceDirectorySize + len(typeGroup)*resourceEntrySize
	}
	for _, typeGroup := range typeGroups {
		section = appendResourceDirectory(section, len(typeGroup))
		for _, each := range typeGroup {
			section = appendResourceEntry(section, each.id, resourceSubdirectoryBit|uint32(idDirectoryOffset))
			idDirectoryOffset += resourceDirectorySize + resourceEntrySize
		}
	}
	for index := range resources {
		section = appendResourceDirectory(section, 1)
		section = appendResourceEntry(section, usEnglishLanguage, uint32(dataEntryOffset+index*resourceDataEntrySize))
	}
	var relocations []pe.Reloc
	var resourceData []byte
	for _, each := range resources {
		resourceData = padTo(resourceData, 8)
		relocations = append(relocations, pe.Reloc{VirtualAddress: uint32(len(section)), Type: target.relocationType})
		section = binary.LittleEndian.AppendUint32(section, uint32(dataOffset+len(resourceData)))
		section = binary.LittleEndian.AppendUint32(section, uint32(len(each.data)))
		section = append(section, make([]byte, 8)...) // its code page and a reserved field
		resourceData = append(resourceData, each.data...)
	}
	section = padTo(append(section, resourceData...), 4)
	headerSize := binary.Size(pe.FileHeader{}) + binary.Size(pe.SectionHeader32{})
	relocationsOffset := headerSize + len(section)
	symbolsOffset := relocationsOffset + len(relocations)*binary.Size(pe.Reloc{})
	sectionName := [8]uint8{'.', 'r', 's', 'r', 'c'}
	var object []byte
	for _, part := range []any{
		pe.FileHeader{Machine: target.machine, NumberOfSections: 1, PointerToSymbolTable: uint32(symbolsOffset), NumberOfSymbols: 1},
		pe.SectionHeader32{Name: sectionName, SizeOfRawData: uint32(len(section)), PointerToRawData: uint32(headerSize),
			PointerToRelocations: uint32(relocationsOffset), NumberOfRelocations: uint16(len(relocations)), Characteristics: coffSectionFlags},
		section,
		relocations,
		pe.COFFSymbol{Name: sectionName, SectionNumber: 1, StorageClass: coffStaticSymbolClass},
		uint32(4), // the string table's size, empty
	} {
		var err error
		if object, err = binary.Append(object, binary.LittleEndian, part); err != nil {
			return nil, fmt.Errorf("cogship: %w", err)
		}
	}
	return object, nil
}

// appendResourceDirectory answers section with a resource directory's
// header added, naming idCount entries by number and none by name.
func appendResourceDirectory(section []byte, idCount int) []byte {
	section = append(section, make([]byte, 14)...) // its flags, time stamp, version and no named entry
	return binary.LittleEndian.AppendUint16(section, uint16(idCount))
}

// appendResourceEntry answers section with a resource directory's entry
// added, numbered id, pointing to offset in the section.
func appendResourceEntry(section []byte, id uint16, offset uint32) []byte {
	section = binary.LittleEndian.AppendUint32(section, uint32(id))
	return binary.LittleEndian.AppendUint32(section, offset)
}

// padTo answers encoded with zeros added until its length is a multiple of
// alignment.
func padTo(encoded []byte, alignment int) []byte {
	return append(encoded, make([]byte, (alignment-len(encoded)%alignment)%alignment)...)
}
