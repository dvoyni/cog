//go:build amd64 || arm64

package wgpunative_test

import (
	"syscall"
	"testing"
	"unsafe"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative"
	"golang.org/x/sys/windows"
)

// The COM interfaces removeWARPDevice calls, and the indexes of their
// methods in their vtables, as d3d12.h and dxgi1_4.h declare them.
var (
	iidIDXGIFactory4 = windows.GUID{Data1: 0x1bc6ea02, Data2: 0xef36, Data3: 0x464f, Data4: [8]byte{0xbf, 0x0c, 0x21, 0xca, 0x39, 0xe5, 0x16, 0x8a}}
	iidIDXGIAdapter  = windows.GUID{Data1: 0x2411e7e1, Data2: 0x12ac, Data3: 0x4ccf, Data4: [8]byte{0xbd, 0x14, 0x97, 0x98, 0xe8, 0x53, 0x4d, 0xc0}}
	iidID3D12Device5 = windows.GUID{Data1: 0x8b4f173b, Data2: 0x2fea, Data3: 0x4b80, Data4: [8]byte{0x8f, 0x58, 0x43, 0x07, 0x19, 0x1a, 0xb9, 0x5d}}
)

const (
	methodRelease                = 2
	methodEnumWarpAdapter        = 27
	methodGetDeviceRemovedReason = 37
	methodRemoveDevice           = 58
	d3dFeatureLevel11_0          = 0xb000
)

// prepareDeviceLoss answers wgpunative's config for DX12, on which
// pixelConfig asks for WARP, and the function removing WARP's device.
func prepareDeviceLoss(t *testing.T) (*wgpunative.Config, func()) {
	return &wgpunative.Config{Backend: gfx.BackendDX12}, func() { removeWARPDevice(t) }
}

// removeWARPDevice removes the device wgpu-native made on WARP through
// ID3D12Device5::RemoveDevice: D3D12 answers every D3D12CreateDevice of an
// adapter its one device, so the device made here is wgpu-native's. It
// skips the test where Windows has no ID3D12Device5, before 1809.
func removeWARPDevice(t *testing.T) {
	t.Helper()
	var factory, adapter, device uintptr
	createFactory := windows.NewLazySystemDLL("dxgi.dll").NewProc("CreateDXGIFactory1")
	if result, _, _ := createFactory.Call(uintptr(unsafe.Pointer(&iidIDXGIFactory4)), uintptr(unsafe.Pointer(&factory))); failed(result) {
		t.Fatalf("CreateDXGIFactory1 answered %#x", uint32(result))
	}
	defer syscall.SyscallN(method(factory, methodRelease), factory)
	if result, _, _ := syscall.SyscallN(method(factory, methodEnumWarpAdapter), factory, uintptr(unsafe.Pointer(&iidIDXGIAdapter)), uintptr(unsafe.Pointer(&adapter))); failed(result) {
		t.Fatalf("EnumWarpAdapter answered %#x", uint32(result))
	}
	defer syscall.SyscallN(method(adapter, methodRelease), adapter)
	createDevice := windows.NewLazySystemDLL("d3d12.dll").NewProc("D3D12CreateDevice")
	if result, _, _ := createDevice.Call(adapter, d3dFeatureLevel11_0, uintptr(unsafe.Pointer(&iidID3D12Device5)), uintptr(unsafe.Pointer(&device))); failed(result) {
		t.Skipf("D3D12CreateDevice answered %#x for an ID3D12Device5 on WARP", uint32(result))
	}
	defer syscall.SyscallN(method(device, methodRelease), device)
	syscall.SyscallN(method(device, methodRemoveDevice), device)
	if reason, _, _ := syscall.SyscallN(method(device, methodGetDeviceRemovedReason), device); !failed(reason) {
		t.Fatal("WARP's device is not removed after RemoveDevice")
	}
}

// comObject is the start of a COM object: its vtable.
type comObject struct{ vtable *[64]uintptr }

// method answers the address of the method at index in object's vtable.
func method(object uintptr, index int) uintptr {
	return (*(**comObject)(unsafe.Pointer(&object))).vtable[index]
}

// failed answers whether result, an HRESULT, is a failure.
func failed(result uintptr) bool { return int32(result) < 0 }
