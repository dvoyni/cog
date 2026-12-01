//go:build windows || linux || darwin

package storefrontsteam

import (
	"bytes"
	"debug/elf"
	"debug/macho"
	"debug/pe"
	"encoding/binary"
	"errors"
	"fmt"
	"strings"
)

// exportTable is the set of names one architecture of a library exports, read
// from its file, so that any OS can check the libraries of every other.
type exportTable struct {
	architecture string
	names        map[string]struct{}
}

// readPEExports reads a Windows DLL's export directory, which debug/pe does not
// parse: the directory's NumberOfNames and AddressOfNames point at the RVA of
// each exported name.
func readPEExports(path string) ([]exportTable, error) {
	file, err := pe.Open(path)
	if err != nil {
		return nil, err
	}
	defer file.Close()
	header, ok := file.OptionalHeader.(*pe.OptionalHeader64)
	if !ok {
		return nil, fmt.Errorf("%s is not a 64-bit PE file", path)
	}
	sectionData := make([][]byte, len(file.Sections))
	readAt := func(rva uint32) ([]byte, error) {
		for i, section := range file.Sections {
			if rva < section.VirtualAddress || rva >= section.VirtualAddress+section.Size {
				continue
			}
			if sectionData[i] == nil {
				data, err := section.Data()
				if err != nil {
					return nil, err
				}
				sectionData[i] = data
			}
			return sectionData[i][rva-section.VirtualAddress:], nil
		}
		return nil, fmt.Errorf("%s: no section holds RVA %#x", path, rva)
	}
	directory, err := readAt(header.DataDirectory[pe.IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress)
	if err != nil {
		return nil, err
	}
	nameCount := binary.LittleEndian.Uint32(directory[24:])
	nameAddresses, err := readAt(binary.LittleEndian.Uint32(directory[32:]))
	if err != nil {
		return nil, err
	}
	table := exportTable{architecture: "amd64", names: map[string]struct{}{}}
	for i := range nameCount {
		name, err := readAt(binary.LittleEndian.Uint32(nameAddresses[4*i:]))
		if err != nil {
			return nil, err
		}
		name, _, _ = bytes.Cut(name, []byte{0})
		table.names[string(name)] = struct{}{}
	}
	return []exportTable{table}, nil
}

// readELFExports reads a shared object's defined dynamic symbols.
func readELFExports(path string) ([]exportTable, error) {
	file, err := elf.Open(path)
	if err != nil {
		return nil, err
	}
	defer file.Close()
	symbols, err := file.DynamicSymbols()
	if err != nil {
		return nil, err
	}
	table := exportTable{architecture: file.Machine.String(), names: map[string]struct{}{}}
	for _, symbol := range symbols {
		if symbol.Section != elf.SHN_UNDEF && elf.ST_BIND(symbol.Info) == elf.STB_GLOBAL {
			table.names[symbol.Name] = struct{}{}
		}
	}
	return []exportTable{table}, nil
}

// readMachOExports reads the external symbols each architecture of a dylib
// defines, without the leading underscore C names take on macOS.
func readMachOExports(path string) ([]exportTable, error) {
	var files []*macho.File
	if fat, err := macho.OpenFat(path); err == nil {
		defer fat.Close()
		for _, architecture := range fat.Arches {
			files = append(files, architecture.File)
		}
	} else if errors.Is(err, macho.ErrNotFat) {
		file, err := macho.Open(path)
		if err != nil {
			return nil, err
		}
		defer file.Close()
		files = append(files, file)
	} else {
		return nil, err
	}
	const (
		typeMask   = 0x0e // N_TYPE
		inSection  = 0x0e // N_SECT
		isExternal = 0x01 // N_EXT
	)
	var tables []exportTable
	for _, file := range files {
		if file.Symtab == nil {
			return nil, fmt.Errorf("%s (%s) has no symbol table", path, file.Cpu)
		}
		table := exportTable{architecture: file.Cpu.String(), names: map[string]struct{}{}}
		for _, symbol := range file.Symtab.Syms {
			if symbol.Type&typeMask == inSection && symbol.Type&isExternal != 0 {
				table.names[strings.TrimPrefix(symbol.Name, "_")] = struct{}{}
			}
		}
		tables = append(tables, table)
	}
	return tables, nil
}
