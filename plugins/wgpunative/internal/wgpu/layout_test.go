//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpu

import (
	"bufio"
	"bytes"
	"flag"
	"fmt"
	"go/ast"
	"go/parser"
	"go/token"
	"os"
	"os/exec"
	"path/filepath"
	"reflect"
	"runtime"
	"slices"
	"strconv"
	"strings"
	"testing"
)

// update rewrites testdata/headers.txt from the headers, through clang.
var update = flag.Bool("update", false, "rewrite testdata/headers.txt from the headers, compiling them with clang")

// tablePath is the table of what the headers compile to: the size, alignment
// and member offsets of every C struct the binding mirrors, and the value of
// every constant it declares.
const tablePath = "testdata/headers.txt"

// structLayout names a Go struct's C struct and the C member each field
// mirrors, in order, the structs.HostLayout field left out.
type structLayout struct {
	cName   string
	goType  reflect.Type
	members []string
}

// constantValue is a Go constant's value and the C constant it mirrors.
type constantValue struct {
	cName string
	value uint64
}

// handStructs are the structs types.go and wgpu.go declare by hand.
var handStructs = []structLayout{
	{"WGPUStringView", reflect.TypeFor[StringView](), []string{"data", "length"}},
	{"WGPUChainedStruct", reflect.TypeFor[ChainedStruct](), []string{"next", "sType"}},
	{"WGPUNativeDisplayHandle", reflect.TypeFor[NativeDisplayHandle](), []string{"type", "data"}},
	{"WGPUXlibDisplayHandle", reflect.TypeFor[NativeDisplayHandleData](), []string{"display", "screen"}},
	{"WGPUXcbDisplayHandle", reflect.TypeFor[NativeDisplayHandleData](), []string{"connection", "screen"}},
	{"WGPUInstanceExtras", reflect.TypeFor[InstanceExtras](), []string{"chain", "backends", "flags", "dx12ShaderCompiler", "gles3MinorVersion", "glFenceBehaviour", "dxcPath", "dxcMaxShaderModel", "dx12PresentationSystem", "budgetForDeviceCreation", "budgetForDeviceLoss", "displayHandle"}},
	{"WGPUSurfaceConfigurationExtras", reflect.TypeFor[SurfaceConfigurationExtras](), []string{"chain", "desiredMaximumFrameLatency"}},
	{"WGPUImageSubresourceRange", reflect.TypeFor[ImageSubresourceRange](), []string{"aspect", "baseMipLevel", "mipLevelCount", "baseArrayLayer", "arrayLayerCount"}},
}

// handConstant is a constant wgpu.go declares by hand: its C name, its Go
// name, which TestEveryConstantWrittenByHandIsCompared finds in wgpu.go, and
// its value.
type handConstant struct {
	cName, goName string
	value         uint64
}

var handConstants = []handConstant{
	{"WGPUSType_DeviceExtras", "STypeDeviceExtras", uint64(STypeDeviceExtras)},
	{"WGPUSType_NativeLimits", "STypeNativeLimits", uint64(STypeNativeLimits)},
	{"WGPUSType_ShaderSourceGLSL", "STypeShaderSourceGLSL", uint64(STypeShaderSourceGLSL)},
	{"WGPUSType_InstanceExtras", "STypeInstanceExtras", uint64(STypeInstanceExtras)},
	{"WGPUSType_BindGroupEntryExtras", "STypeBindGroupEntryExtras", uint64(STypeBindGroupEntryExtras)},
	{"WGPUSType_BindGroupLayoutEntryExtras", "STypeBindGroupLayoutEntryExtras", uint64(STypeBindGroupLayoutEntryExtras)},
	{"WGPUSType_QuerySetDescriptorExtras", "STypeQuerySetDescriptorExtras", uint64(STypeQuerySetDescriptorExtras)},
	{"WGPUSType_SurfaceConfigurationExtras", "STypeSurfaceConfigurationExtras", uint64(STypeSurfaceConfigurationExtras)},
	{"WGPUSType_SurfaceSourceSwapChainPanel", "STypeSurfaceSourceSwapChainPanel", uint64(STypeSurfaceSourceSwapChainPanel)},
	{"WGPUSType_PrimitiveStateExtras", "STypePrimitiveStateExtras", uint64(STypePrimitiveStateExtras)},
	{"WGPUSType_SamplerDescriptorExtras", "STypeSamplerDescriptorExtras", uint64(STypeSamplerDescriptorExtras)},
	{"WGPUSurfaceGetCurrentTextureStatus_Occluded", "SurfaceGetCurrentTextureStatusOccluded", uint64(SurfaceGetCurrentTextureStatusOccluded)},
	{"WGPUNativeFeature_Immediates", "NativeFeatureImmediates", uint64(NativeFeatureImmediates)},
	{"WGPUNativeFeature_TextureAdapterSpecificFormatFeatures", "NativeFeatureTextureAdapterSpecificFormatFeatures", uint64(NativeFeatureTextureAdapterSpecificFormatFeatures)},
	{"WGPUNativeFeature_MultiDrawIndirectCount", "NativeFeatureMultiDrawIndirectCount", uint64(NativeFeatureMultiDrawIndirectCount)},
	{"WGPUNativeFeature_VertexWritableStorage", "NativeFeatureVertexWritableStorage", uint64(NativeFeatureVertexWritableStorage)},
	{"WGPUNativeFeature_TextureBindingArray", "NativeFeatureTextureBindingArray", uint64(NativeFeatureTextureBindingArray)},
	{"WGPUNativeFeature_SampledTextureAndStorageBufferArrayNonUniformIndexing", "NativeFeatureSampledTextureAndStorageBufferArrayNonUniformIndexing", uint64(NativeFeatureSampledTextureAndStorageBufferArrayNonUniformIndexing)},
	{"WGPUNativeFeature_PipelineStatisticsQuery", "NativeFeaturePipelineStatisticsQuery", uint64(NativeFeaturePipelineStatisticsQuery)},
	{"WGPUNativeFeature_StorageResourceBindingArray", "NativeFeatureStorageResourceBindingArray", uint64(NativeFeatureStorageResourceBindingArray)},
	{"WGPUNativeFeature_PartiallyBoundBindingArray", "NativeFeaturePartiallyBoundBindingArray", uint64(NativeFeaturePartiallyBoundBindingArray)},
	{"WGPUNativeFeature_TextureFormat16bitNorm", "NativeFeatureTextureFormat16bitNorm", uint64(NativeFeatureTextureFormat16bitNorm)},
	{"WGPUNativeFeature_TextureCompressionAstcHdr", "NativeFeatureTextureCompressionAstcHdr", uint64(NativeFeatureTextureCompressionAstcHdr)},
	{"WGPUNativeFeature_MappablePrimaryBuffers", "NativeFeatureMappablePrimaryBuffers", uint64(NativeFeatureMappablePrimaryBuffers)},
	{"WGPUNativeFeature_BufferBindingArray", "NativeFeatureBufferBindingArray", uint64(NativeFeatureBufferBindingArray)},
	{"WGPUNativeFeature_StorageTextureArrayNonUniformIndexing", "NativeFeatureStorageTextureArrayNonUniformIndexing", uint64(NativeFeatureStorageTextureArrayNonUniformIndexing)},
	{"WGPUNativeFeature_AddressModeClampToZero", "NativeFeatureAddressModeClampToZero", uint64(NativeFeatureAddressModeClampToZero)},
	{"WGPUNativeFeature_AddressModeClampToBorder", "NativeFeatureAddressModeClampToBorder", uint64(NativeFeatureAddressModeClampToBorder)},
	{"WGPUNativeFeature_PolygonModeLine", "NativeFeaturePolygonModeLine", uint64(NativeFeaturePolygonModeLine)},
	{"WGPUNativeFeature_PolygonModePoint", "NativeFeaturePolygonModePoint", uint64(NativeFeaturePolygonModePoint)},
	{"WGPUNativeFeature_ConservativeRasterization", "NativeFeatureConservativeRasterization", uint64(NativeFeatureConservativeRasterization)},
	{"WGPUNativeFeature_ClearTexture", "NativeFeatureClearTexture", uint64(NativeFeatureClearTexture)},
	{"WGPUNativeFeature_Multiview", "NativeFeatureMultiview", uint64(NativeFeatureMultiview)},
	{"WGPUNativeFeature_VertexAttribute64bit", "NativeFeatureVertexAttribute64bit", uint64(NativeFeatureVertexAttribute64bit)},
	{"WGPUNativeFeature_TextureFormatNv12", "NativeFeatureTextureFormatNv12", uint64(NativeFeatureTextureFormatNv12)},
	{"WGPUNativeFeature_RayQuery", "NativeFeatureRayQuery", uint64(NativeFeatureRayQuery)},
	{"WGPUNativeFeature_ShaderF64", "NativeFeatureShaderF64", uint64(NativeFeatureShaderF64)},
	{"WGPUNativeFeature_ShaderI16", "NativeFeatureShaderI16", uint64(NativeFeatureShaderI16)},
	{"WGPUNativeFeature_ShaderEarlyDepthTest", "NativeFeatureShaderEarlyDepthTest", uint64(NativeFeatureShaderEarlyDepthTest)},
	{"WGPUNativeFeature_Subgroup", "NativeFeatureSubgroup", uint64(NativeFeatureSubgroup)},
	{"WGPUNativeFeature_SubgroupVertex", "NativeFeatureSubgroupVertex", uint64(NativeFeatureSubgroupVertex)},
	{"WGPUNativeFeature_SubgroupBarrier", "NativeFeatureSubgroupBarrier", uint64(NativeFeatureSubgroupBarrier)},
	{"WGPUNativeFeature_TimestampQueryInsideEncoders", "NativeFeatureTimestampQueryInsideEncoders", uint64(NativeFeatureTimestampQueryInsideEncoders)},
	{"WGPUNativeFeature_TimestampQueryInsidePasses", "NativeFeatureTimestampQueryInsidePasses", uint64(NativeFeatureTimestampQueryInsidePasses)},
	{"WGPUNativeFeature_ShaderInt64", "NativeFeatureShaderInt64", uint64(NativeFeatureShaderInt64)},
	{"WGPUNativeFeature_ShaderFloat32Atomic", "NativeFeatureShaderFloat32Atomic", uint64(NativeFeatureShaderFloat32Atomic)},
	{"WGPUNativeFeature_TextureAtomic", "NativeFeatureTextureAtomic", uint64(NativeFeatureTextureAtomic)},
	{"WGPUNativeFeature_TextureFormatP010", "NativeFeatureTextureFormatP010", uint64(NativeFeatureTextureFormatP010)},
	{"WGPUNativeFeature_PipelineCache", "NativeFeaturePipelineCache", uint64(NativeFeaturePipelineCache)},
	{"WGPUNativeFeature_ShaderInt64AtomicMinMax", "NativeFeatureShaderInt64AtomicMinMax", uint64(NativeFeatureShaderInt64AtomicMinMax)},
	{"WGPUNativeFeature_ShaderInt64AtomicAllOps", "NativeFeatureShaderInt64AtomicAllOps", uint64(NativeFeatureShaderInt64AtomicAllOps)},
	{"WGPUNativeFeature_TextureInt64Atomic", "NativeFeatureTextureInt64Atomic", uint64(NativeFeatureTextureInt64Atomic)},
	{"WGPUNativeFeature_ShaderBarycentrics", "NativeFeatureShaderBarycentrics", uint64(NativeFeatureShaderBarycentrics)},
	{"WGPUNativeFeature_SelectiveMultiview", "NativeFeatureSelectiveMultiview", uint64(NativeFeatureSelectiveMultiview)},
	{"WGPUNativeFeature_MultisampleArray", "NativeFeatureMultisampleArray", uint64(NativeFeatureMultisampleArray)},
	{"WGPUNativeFeature_CooperativeMatrix", "NativeFeatureCooperativeMatrix", uint64(NativeFeatureCooperativeMatrix)},
	{"WGPUNativeFeature_ShaderPerVertex", "NativeFeatureShaderPerVertex", uint64(NativeFeatureShaderPerVertex)},
	{"WGPUNativeFeature_ShaderDrawIndex", "NativeFeatureShaderDrawIndex", uint64(NativeFeatureShaderDrawIndex)},
	{"WGPUNativeFeature_AccelerationStructureBindingArray", "NativeFeatureAccelerationStructureBindingArray", uint64(NativeFeatureAccelerationStructureBindingArray)},
	{"WGPUNativeFeature_MemoryDecorationCoherent", "NativeFeatureMemoryDecorationCoherent", uint64(NativeFeatureMemoryDecorationCoherent)},
	{"WGPUNativeFeature_MemoryDecorationVolatile", "NativeFeatureMemoryDecorationVolatile", uint64(NativeFeatureMemoryDecorationVolatile)},
	{"WGPULogLevel_Off", "LogLevelOff", uint64(LogLevelOff)},
	{"WGPULogLevel_Error", "LogLevelError", uint64(LogLevelError)},
	{"WGPULogLevel_Warn", "LogLevelWarn", uint64(LogLevelWarn)},
	{"WGPULogLevel_Info", "LogLevelInfo", uint64(LogLevelInfo)},
	{"WGPULogLevel_Debug", "LogLevelDebug", uint64(LogLevelDebug)},
	{"WGPULogLevel_Trace", "LogLevelTrace", uint64(LogLevelTrace)},
	{"WGPUInstanceBackend_All", "InstanceBackendAll", uint64(InstanceBackendAll)},
	{"WGPUInstanceBackend_Vulkan", "InstanceBackendVulkan", uint64(InstanceBackendVulkan)},
	{"WGPUInstanceBackend_GL", "InstanceBackendGL", uint64(InstanceBackendGL)},
	{"WGPUInstanceBackend_Metal", "InstanceBackendMetal", uint64(InstanceBackendMetal)},
	{"WGPUInstanceBackend_DX12", "InstanceBackendDX12", uint64(InstanceBackendDX12)},
	{"WGPUInstanceBackend_BrowserWebGPU", "InstanceBackendBrowserWebGPU", uint64(InstanceBackendBrowserWebGPU)},
	{"WGPUInstanceBackend_Primary", "InstanceBackendPrimary", uint64(InstanceBackendPrimary)},
	{"WGPUInstanceBackend_Secondary", "InstanceBackendSecondary", uint64(InstanceBackendSecondary)},
	{"WGPUInstanceFlag_Empty", "InstanceFlagEmpty", uint64(InstanceFlagEmpty)},
	{"WGPUInstanceFlag_Debug", "InstanceFlagDebug", uint64(InstanceFlagDebug)},
	{"WGPUInstanceFlag_Validation", "InstanceFlagValidation", uint64(InstanceFlagValidation)},
	{"WGPUInstanceFlag_DiscardHalLabels", "InstanceFlagDiscardHalLabels", uint64(InstanceFlagDiscardHalLabels)},
	{"WGPUInstanceFlag_AllowUnderlyingNoncompliantAdapter", "InstanceFlagAllowUnderlyingNoncompliantAdapter", uint64(InstanceFlagAllowUnderlyingNoncompliantAdapter)},
	{"WGPUInstanceFlag_GPUBasedValidation", "InstanceFlagGPUBasedValidation", uint64(InstanceFlagGPUBasedValidation)},
	{"WGPUInstanceFlag_ValidationIndirectCall", "InstanceFlagValidationIndirectCall", uint64(InstanceFlagValidationIndirectCall)},
	{"WGPUInstanceFlag_AutomaticTimestampNormalization", "InstanceFlagAutomaticTimestampNormalization", uint64(InstanceFlagAutomaticTimestampNormalization)},
	{"WGPUInstanceFlag_Default", "InstanceFlagDefault", uint64(InstanceFlagDefault)},
	{"WGPUInstanceFlag_Debugging", "InstanceFlagDebugging", uint64(InstanceFlagDebugging)},
	{"WGPUInstanceFlag_AdvancedDebugging", "InstanceFlagAdvancedDebugging", uint64(InstanceFlagAdvancedDebugging)},
	{"WGPUInstanceFlag_WithEnv", "InstanceFlagWithEnv", uint64(InstanceFlagWithEnv)},
	{"WGPUDx12Compiler_Undefined", "Dx12CompilerUndefined", uint64(Dx12CompilerUndefined)},
	{"WGPUDx12Compiler_Fxc", "Dx12CompilerFxc", uint64(Dx12CompilerFxc)},
	{"WGPUDx12Compiler_Dxc", "Dx12CompilerDxc", uint64(Dx12CompilerDxc)},
	{"WGPUGles3MinorVersion_Automatic", "Gles3MinorVersionAutomatic", uint64(Gles3MinorVersionAutomatic)},
	{"WGPUGles3MinorVersion_Version0", "Gles3MinorVersionVersion0", uint64(Gles3MinorVersionVersion0)},
	{"WGPUGles3MinorVersion_Version1", "Gles3MinorVersionVersion1", uint64(Gles3MinorVersionVersion1)},
	{"WGPUGles3MinorVersion_Version2", "Gles3MinorVersionVersion2", uint64(Gles3MinorVersionVersion2)},
	{"WGPUGLFenceBehaviour_Normal", "GLFenceBehaviourNormal", uint64(GLFenceBehaviourNormal)},
	{"WGPUGLFenceBehaviour_AutoFinish", "GLFenceBehaviourAutoFinish", uint64(GLFenceBehaviourAutoFinish)},
	{"WGPUDxcMaxShaderModel_V6_0", "DxcMaxShaderModelV6_0", uint64(DxcMaxShaderModelV6_0)},
	{"WGPUDxcMaxShaderModel_V6_1", "DxcMaxShaderModelV6_1", uint64(DxcMaxShaderModelV6_1)},
	{"WGPUDxcMaxShaderModel_V6_2", "DxcMaxShaderModelV6_2", uint64(DxcMaxShaderModelV6_2)},
	{"WGPUDxcMaxShaderModel_V6_3", "DxcMaxShaderModelV6_3", uint64(DxcMaxShaderModelV6_3)},
	{"WGPUDxcMaxShaderModel_V6_4", "DxcMaxShaderModelV6_4", uint64(DxcMaxShaderModelV6_4)},
	{"WGPUDxcMaxShaderModel_V6_5", "DxcMaxShaderModelV6_5", uint64(DxcMaxShaderModelV6_5)},
	{"WGPUDxcMaxShaderModel_V6_6", "DxcMaxShaderModelV6_6", uint64(DxcMaxShaderModelV6_6)},
	{"WGPUDxcMaxShaderModel_V6_7", "DxcMaxShaderModelV6_7", uint64(DxcMaxShaderModelV6_7)},
	{"WGPUDx12SwapchainKind_Undefined", "Dx12SwapchainKindUndefined", uint64(Dx12SwapchainKindUndefined)},
	{"WGPUDx12SwapchainKind_DxgiFromHwnd", "Dx12SwapchainKindDxgiFromHwnd", uint64(Dx12SwapchainKindDxgiFromHwnd)},
	{"WGPUDx12SwapchainKind_DxgiFromVisual", "Dx12SwapchainKindDxgiFromVisual", uint64(Dx12SwapchainKindDxgiFromVisual)},
	{"WGPUNativeDisplayHandleType_None", "NativeDisplayHandleTypeNone", uint64(NativeDisplayHandleTypeNone)},
	{"WGPUNativeDisplayHandleType_Xlib", "NativeDisplayHandleTypeXlib", uint64(NativeDisplayHandleTypeXlib)},
	{"WGPUNativeDisplayHandleType_Xcb", "NativeDisplayHandleTypeXcb", uint64(NativeDisplayHandleTypeXcb)},
	{"WGPUNativeDisplayHandleType_Wayland", "NativeDisplayHandleTypeWayland", uint64(NativeDisplayHandleTypeWayland)},
}

// allStructs are the structs the binding declares, generated and by hand.
func allStructs() []structLayout {
	return slices.Concat(generatedStructs, handStructs)
}

// allConstants are the constants the binding declares, generated and by
// hand.
func allConstants() []constantValue {
	constants := slices.Clone(generatedConstants)
	for _, c := range handConstants {
		constants = append(constants, constantValue{c.cName, c.value})
	}
	return constants
}

// table is testdata/headers.txt, read.
type table struct {
	// sizes and aligns are each struct's, and offsets each member's, by
	// "struct.member".
	sizes, aligns, offsets map[string]uint64
	constants              map[string]uint64
}

func readTable(t *testing.T) table {
	t.Helper()
	source, err := os.ReadFile(tablePath)
	if err != nil {
		t.Fatal(err)
	}
	tb := table{sizes: map[string]uint64{}, aligns: map[string]uint64{}, offsets: map[string]uint64{}, constants: map[string]uint64{}}
	for line := range strings.Lines(string(source)) {
		fields := strings.Fields(line)
		if len(fields) == 0 || strings.HasPrefix(fields[0], "#") {
			continue
		}
		number := func(i int) uint64 {
			n, err := strconv.ParseUint(fields[i], 10, 64)
			if err != nil {
				t.Fatalf("%s: %q: %v", tablePath, line, err)
			}
			return n
		}
		switch {
		case fields[0] == "struct" && len(fields) == 4:
			tb.sizes[fields[1]], tb.aligns[fields[1]] = number(2), number(3)
		case fields[0] == "member" && len(fields) == 4:
			tb.offsets[fields[1]+"."+fields[2]] = number(3)
		case fields[0] == "const" && len(fields) == 3:
			tb.constants[fields[1]] = number(2)
		default:
			t.Fatalf("%s: the line %q is none the table holds", tablePath, line)
		}
	}
	return tb
}

// goFields answers the fields of a struct but its structs.HostLayout.
func goFields(typ reflect.Type) []reflect.StructField {
	var fields []reflect.StructField
	for field := range typ.Fields() {
		if field.Name != "_" {
			fields = append(fields, field)
		}
	}
	return fields
}

func TestStructLayoutsMatchTheHeaders(t *testing.T) {
	tb := readTable(t)
	for _, s := range allStructs() {
		size, found := tb.sizes[s.cName]
		if !found {
			t.Errorf("%s: the table holds no such struct", s.cName)
			continue
		}
		if uint64(s.goType.Size()) != size || uint64(s.goType.Align()) != tb.aligns[s.cName] {
			t.Errorf("%s: %s is %d bytes aligned to %d, the C struct %d aligned to %d", s.cName, s.goType, s.goType.Size(), s.goType.Align(), size, tb.aligns[s.cName])
		}
		fields := goFields(s.goType)
		if len(fields) != len(s.members) {
			t.Errorf("%s: %s has %d fields for %d C members", s.cName, s.goType, len(fields), len(s.members))
			continue
		}
		for i, field := range fields {
			key := s.cName + "." + s.members[i]
			offset, found := tb.offsets[key]
			switch {
			case !found:
				t.Errorf("%s: the table holds no such member", key)
			case uint64(field.Offset) != offset:
				t.Errorf("%s: %s.%s is at %d, the C member at %d", key, s.goType, field.Name, field.Offset, offset)
			}
		}
	}
}

func TestConstantsMatchTheHeaders(t *testing.T) {
	tb := readTable(t)
	for _, c := range allConstants() {
		value, found := tb.constants[c.cName]
		switch {
		case !found:
			t.Errorf("%s: the table holds no such constant", c.cName)
		case c.value != value:
			t.Errorf("%s: the binding's is %#x, the header's %#x", c.cName, c.value, value)
		}
	}
}

func TestEveryConstantAndStructWrittenByHandIsCompared(t *testing.T) {
	compared := map[string]bool{}
	for _, c := range handConstants {
		compared[c.goName] = true
	}
	for _, s := range handStructs {
		compared[s.goType.Name()] = true
	}
	for _, file := range []string{"types.go", "wgpu.go"} {
		parsed, err := parser.ParseFile(token.NewFileSet(), file, nil, 0)
		if err != nil {
			t.Fatal(err)
		}
		for _, declaration := range parsed.Decls {
			general, isGeneral := declaration.(*ast.GenDecl)
			if !isGeneral {
				continue
			}
			for _, spec := range general.Specs {
				switch spec := spec.(type) {
				case *ast.ValueSpec:
					for _, name := range spec.Names {
						if general.Tok == token.CONST && !compared[name.Name] {
							t.Errorf("%s: the constant %s is in no handConstants entry", file, name.Name)
						}
					}
				case *ast.TypeSpec:
					if _, isStruct := spec.Type.(*ast.StructType); isStruct && !compared[spec.Name.Name] {
						t.Errorf("%s: the struct %s is in no handStructs entry", file, spec.Name.Name)
					}
				}
			}
		}
	}
}

// targets are the targets the binding builds for, as clang names them.
var targets = []string{
	"x86_64-pc-windows-msvc", "aarch64-pc-windows-msvc",
	"x86_64-unknown-linux-gnu", "aarch64-unknown-linux-gnu",
	"x86_64-apple-macos11", "arm64-apple-macos11",
}

// TestTheTableIsWhatTheHeadersCompileTo checks, through static assertions
// clang compiles freestanding, that every target the binding builds for lays
// the headers out as the table says, and that the table holds what the
// binding declares and nothing else. With -update it first rewrites the table
// from a program compiled and run on this machine, which needs a C library
// beside clang. It skips where there is no clang.
func TestTheTableIsWhatTheHeadersCompileTo(t *testing.T) {
	clang, err := exec.LookPath("clang")
	if err != nil {
		t.Skip("no clang to compile the headers with")
	}
	headers, err := filepath.Abs("headers")
	if err != nil {
		t.Fatal(err)
	}
	directory := t.TempDir()
	if *update {
		writeTable(t, clang, headers, directory)
	}
	committed, err := os.ReadFile(tablePath)
	if err != nil {
		t.Fatal(err)
	}
	if want := tableKeys(); !slices.Equal(tableLines(committed), want) {
		t.Errorf("%s does not name what the binding declares, %d lines: run go test -run TestTheTableIsWhatTheHeadersCompileTo -update", tablePath, len(want))
	}
	// A freestanding compile takes clang's own stdint.h and stddef.h for every
	// target, and the stub math.h gives webgpu.h the NAN it wants.
	stubs := filepath.Join(directory, "stubs")
	if err := os.Mkdir(stubs, 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(stubs, "math.h"), []byte("#define NAN __builtin_nanf(\"\")\n"), 0o644); err != nil {
		t.Fatal(err)
	}
	assertions := filepath.Join(directory, "assertions.c")
	if err := os.WriteFile(assertions, assertionProgram(t, committed), 0o644); err != nil {
		t.Fatal(err)
	}
	for _, target := range targets {
		if output, err := exec.Command(clang, "-std=c11", "-target", target, "-ffreestanding", "-fsyntax-only", "-I", stubs, "-I", headers, assertions).CombinedOutput(); err != nil {
			t.Errorf("%s lays the headers out otherwise than %s says: %v\n%s", target, tablePath, err, output)
		}
	}
}

// writeTable compiles and runs tableProgram on this machine, in directory,
// and writes what it prints to the table.
func writeTable(t *testing.T, clang, headers, directory string) {
	t.Helper()
	program := filepath.Join(directory, "table.c")
	if err := os.WriteFile(program, tableProgram(), 0o644); err != nil {
		t.Fatal(err)
	}
	executable := filepath.Join(directory, "table")
	if runtime.GOOS == "windows" {
		executable += ".exe"
	}
	if output, err := exec.Command(clang, "-std=c11", "-I", headers, "-o", executable, program).CombinedOutput(); err != nil {
		t.Fatalf("clang: %v\n%s", err, output)
	}
	computed, err := exec.Command(executable).Output()
	if err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(tablePath, append([]byte(tableHeader), computed...), 0o644); err != nil {
		t.Fatal(err)
	}
}

// tableKeys answers what each line of the table names, in the order
// tableProgram prints them: "struct name", "member struct name" and "const
// name".
func tableKeys() []string {
	var keys []string
	for _, s := range allStructs() {
		keys = append(keys, "struct "+s.cName)
		for _, m := range s.members {
			keys = append(keys, "member "+s.cName+" "+m)
		}
	}
	for _, c := range allConstants() {
		keys = append(keys, "const "+c.cName)
	}
	return keys
}

// tableLines answers what each line of table names, as tableKeys does.
func tableLines(table []byte) []string {
	var keys []string
	for line := range strings.Lines(string(table)) {
		fields := strings.Fields(line)
		if len(fields) == 0 || strings.HasPrefix(fields[0], "#") {
			continue
		}
		if fields[0] == "member" {
			keys = append(keys, strings.Join(fields[:3], " "))
		} else {
			keys = append(keys, strings.Join(fields[:2], " "))
		}
	}
	return keys
}

// tableHeader opens testdata/headers.txt.
const tableHeader = `# What headers/webgpu.h and headers/wgpu.h compile to, for every struct and
# constant the binding mirrors: "struct name size alignment", "member struct
# name offset" and "const name value". Every target the binding builds for
# compiles them alike. Written by
# go test -run TestTheTableIsWhatTheHeadersCompileTo -update, with clang.
`

// tableProgram is a C program that prints the table.
func tableProgram() []byte {
	var w bytes.Buffer
	w.WriteString("#include <stdio.h>\n#include <stddef.h>\n#include \"wgpu.h\"\n\nint main(void) {\n")
	for _, s := range allStructs() {
		fmt.Fprintf(&w, "\tprintf(\"struct %s %%zu %%zu\\n\", sizeof(%s), _Alignof(%s));\n", s.cName, s.cName, s.cName)
		for _, m := range s.members {
			fmt.Fprintf(&w, "\tprintf(\"member %s %s %%zu\\n\", offsetof(%s, %s));\n", s.cName, m, s.cName, m)
		}
	}
	for _, c := range allConstants() {
		fmt.Fprintf(&w, "\tprintf(\"const %s %%llu\\n\", (unsigned long long)(%s));\n", c.cName, c.cName)
	}
	w.WriteString("\treturn 0;\n}\n")
	return w.Bytes()
}

// assertionProgram is a C file that compiles only for a target that lays the
// headers out as table says.
func assertionProgram(t *testing.T, table []byte) []byte {
	t.Helper()
	var w bytes.Buffer
	w.WriteString("#include <stddef.h>\n#include \"wgpu.h\"\n\n")
	lines := bufio.NewScanner(bytes.NewReader(table))
	for lines.Scan() {
		fields := strings.Fields(lines.Text())
		if len(fields) == 0 || strings.HasPrefix(fields[0], "#") {
			continue
		}
		switch fields[0] {
		case "struct":
			fmt.Fprintf(&w, "_Static_assert(sizeof(%s) == %s && _Alignof(%s) == %s, \"%s\");\n", fields[1], fields[2], fields[1], fields[3], fields[1])
		case "member":
			fmt.Fprintf(&w, "_Static_assert(offsetof(%s, %s) == %s, \"%s.%s\");\n", fields[1], fields[2], fields[3], fields[1], fields[2])
		case "const":
			fmt.Fprintf(&w, "_Static_assert((unsigned long long)(%s) == %sULL, \"%s\");\n", fields[1], fields[2], fields[1])
		default:
			t.Fatalf("the table's line %q is none it holds", lines.Text())
		}
	}
	return w.Bytes()
}
