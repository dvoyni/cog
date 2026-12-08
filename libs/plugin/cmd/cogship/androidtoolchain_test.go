package main

import (
	"errors"
	"path/filepath"
	"strconv"
	"strings"
	"testing"
)

func TestAToolchainIsFoundInTheFoldersGivenOrTheirVariablesTheNewestNDKAndBuildTools(t *testing.T) {
	sdk := writeTestSDK(t, []string{"9.0.0", "28.2.1", "29.0.14206865"}, []string{"36.0.0-rc1", "35.0.0", "37.0.0"}, 35)
	jdk := writeTestJDK(t)
	for _, test := range []struct {
		name      string
		options   apkOptions
		variables map[string]string
	}{
		{"flags", apkOptions{sdk: sdk, jdk: jdk, targetLevel: 35}, nil},
		{"variables", apkOptions{targetLevel: 35}, map[string]string{"ANDROID_HOME": sdk, "JAVA_HOME": jdk}},
		{"flags before variables", apkOptions{sdk: sdk, jdk: jdk, targetLevel: 35}, map[string]string{"ANDROID_HOME": "missing", "JAVA_HOME": "missing"}},
	} {
		t.Run(test.name, func(t *testing.T) {
			toolchain, err := findAndroidToolchain(test.options, variables(test.variables).get, noLookPath)
			if err != nil {
				t.Fatal(err)
			}
			bin := ndkBin(filepath.Join(sdk, "ndk", "29.0.14206865"))
			buildTools := filepath.Join(sdk, "build-tools", "37.0.0")
			want := androidToolchain{
				clang:      filepath.Join(bin, "clang"+executableSuffix()),
				clangPlus:  filepath.Join(bin, "clang++"+executableSuffix()),
				aapt2:      filepath.Join(buildTools, "aapt2"+executableSuffix()),
				zipalign:   filepath.Join(buildTools, "zipalign"+executableSuffix()),
				apksigner:  filepath.Join(buildTools, "lib", "apksigner.jar"),
				androidJar: filepath.Join(sdk, "platforms", "android-35", "android.jar"),
				java:       filepath.Join(jdk, "bin", "java"+executableSuffix()),
				keytool:    filepath.Join(jdk, "bin", "keytool"+executableSuffix()),
			}
			if toolchain != want {
				t.Errorf("found %+v, want %+v", toolchain, want)
			}
		})
	}
}

func TestANDKGivenIsTakenOverTheSDKs(t *testing.T) {
	sdk := writeTestSDK(t, []string{"29.0.14206865"}, []string{"35.0.0"}, 35)
	ndk := filepath.Join(t.TempDir(), "ndk")
	writeNDK(t, ndk)
	toolchain, err := findAndroidToolchain(apkOptions{sdk: sdk, jdk: writeTestJDK(t), targetLevel: 35}, variables{"ANDROID_NDK_HOME": ndk}.get, noLookPath)
	if err != nil {
		t.Fatal(err)
	}
	if !strings.HasPrefix(toolchain.clang, ndk) {
		t.Errorf("clang is %s, want ANDROID_NDK_HOME's, under %s", toolchain.clang, ndk)
	}
}

func TestWithoutAJDKFolderJavaAndKeytoolAreTakenFromPath(t *testing.T) {
	sdk := writeTestSDK(t, []string{"29.0.14206865"}, []string{"35.0.0"}, 35)
	toolchain, err := findAndroidToolchain(apkOptions{sdk: sdk, targetLevel: 35}, noVariables, func(name string) (string, error) {
		return "/path/" + name, nil
	})
	if err != nil {
		t.Fatal(err)
	}
	if toolchain.java != "/path/java" || toolchain.keytool != "/path/keytool" {
		t.Errorf("java is %s and keytool %s, want PATH's", toolchain.java, toolchain.keytool)
	}
}

func TestAMissingPartOfTheToolchainNamesWhereCogshipLookedAndItsPackage(t *testing.T) {
	for _, test := range []struct {
		name      string
		options   func(t *testing.T) apkOptions
		wantNamed []string
	}{
		{"no SDK", func(t *testing.T) apkOptions {
			return apkOptions{jdk: writeTestJDK(t), targetLevel: 35}
		}, []string{"-android-sdk", "ANDROID_HOME"}},
		{"an SDK that is no folder", func(t *testing.T) apkOptions {
			return apkOptions{sdk: filepath.Join(t.TempDir(), "missing"), jdk: writeTestJDK(t), targetLevel: 35}
		}, []string{"missing"}},
		{"no NDK", func(t *testing.T) apkOptions {
			return apkOptions{sdk: writeTestSDK(t, nil, []string{"35.0.0"}, 35), jdk: writeTestJDK(t), targetLevel: 35}
		}, []string{"-android-ndk", "ANDROID_NDK_HOME", "ndk", `"ndk;29.0.14206865"`}},
		{"an NDK without clang", func(t *testing.T) apkOptions {
			return apkOptions{sdk: writeTestSDK(t, nil, []string{"35.0.0"}, 35), ndk: t.TempDir(), jdk: writeTestJDK(t), targetLevel: 35}
		}, []string{"clang", `"ndk;29.0.14206865"`}},
		{"no build-tools", func(t *testing.T) apkOptions {
			return apkOptions{sdk: writeTestSDK(t, []string{"29.0.14206865"}, nil, 35), jdk: writeTestJDK(t), targetLevel: 35}
		}, []string{"build-tools", `"build-tools;35.0.0"`}},
		{"no android.jar of the target", func(t *testing.T) apkOptions {
			return apkOptions{sdk: writeTestSDK(t, []string{"29.0.14206865"}, []string{"35.0.0"}, 35), jdk: writeTestJDK(t), targetLevel: 36}
		}, []string{filepath.Join("android-36", "android.jar"), `"platforms;android-36"`}},
		{"no JDK", func(t *testing.T) apkOptions {
			return apkOptions{sdk: writeTestSDK(t, []string{"29.0.14206865"}, []string{"35.0.0"}, 35), targetLevel: 35}
		}, []string{"-jdk", "JAVA_HOME", "PATH", "java", "keytool"}},
		{"a JDK without java", func(t *testing.T) apkOptions {
			return apkOptions{sdk: writeTestSDK(t, []string{"29.0.14206865"}, []string{"35.0.0"}, 35), jdk: t.TempDir(), targetLevel: 35}
		}, []string{"java"}},
	} {
		t.Run(test.name, func(t *testing.T) {
			_, err := findAndroidToolchain(test.options(t), noVariables, noLookPath)
			if err == nil {
				t.Fatal("answered no error")
			}
			for _, named := range test.wantNamed {
				if !strings.Contains(err.Error(), named) {
					t.Errorf("%q does not name %s", err, named)
				}
			}
		})
	}
}

// variables answers the value of a variable it holds, and empty for any
// other, as os.Getenv does.
type variables map[string]string

// noVariables answers every variable empty.
func noVariables(string) string { return "" }

// noLookPath finds no program on PATH.
func noLookPath(name string) (string, error) {
	return "", errors.New(name + " is not on PATH")
}

// writeTestSDK writes an SDK in a temporary folder holding an NDK's
// compilers for each of ndkVersions, the build-tools' programs for each of
// buildToolsVersions, and android.jar of targetLevel, and answers its folder.
func writeTestSDK(t *testing.T, ndkVersions, buildToolsVersions []string, targetLevel int) string {
	t.Helper()
	sdk := t.TempDir()
	for _, version := range ndkVersions {
		writeNDK(t, filepath.Join(sdk, "ndk", version))
	}
	for _, version := range buildToolsVersions {
		buildTools := filepath.Join(sdk, "build-tools", version)
		for _, file := range []string{"aapt2" + executableSuffix(), "zipalign" + executableSuffix(), filepath.Join("lib", "apksigner.jar")} {
			writeFile(t, filepath.Join(buildTools, file), version)
		}
	}
	writeFile(t, filepath.Join(sdk, "platforms", "android-"+strconv.Itoa(targetLevel), "android.jar"), "")
	return sdk
}

// writeNDK writes an NDK's clang and clang++ in folder.
func writeNDK(t *testing.T, folder string) {
	t.Helper()
	writeFile(t, filepath.Join(ndkBin(folder), "clang"+executableSuffix()), "")
	writeFile(t, filepath.Join(ndkBin(folder), "clang++"+executableSuffix()), "")
}

// writeTestJDK writes a JDK's java and keytool in a temporary folder and
// answers its folder.
func writeTestJDK(t *testing.T) string {
	t.Helper()
	jdk := t.TempDir()
	writeFile(t, filepath.Join(jdk, "bin", "java"+executableSuffix()), "")
	writeFile(t, filepath.Join(jdk, "bin", "keytool"+executableSuffix()), "")
	return jdk
}

// get answers name's value.
func (v variables) get(name string) string { return v[name] }
