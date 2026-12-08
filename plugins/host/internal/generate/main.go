// Command generate compiles host's Java class, redist/android/lib's
// HostActivity.java, into the classes.dex beside it, which cogship packs into
// a game's APK: javac against the Android platform's android.jar, then the
// build-tools' d8. Run it with go generate in host's folder. The SDK is
// ANDROID_HOME's, and javac and java are JAVA_HOME's, else PATH's.
//
// It pins what the dex's bytes depend on, so that CI, rebuilding it, finds the
// committed one unchanged: the build-tools' version, whose d8 writes its
// version into the dex, the platform's, the Java release javac targets, and
// the JDK whose javac compiles it, which it checks before compiling: JDK 21's
// stores an anonymous class's captured local before its outer instance, and
// JDK 25's after, so the two make different dexes.
package main

import (
	"errors"
	"fmt"
	"io/fs"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
)

// buildToolsVersion is the build-tools release whose d8 makes the dex.
const buildToolsVersion = "37.0.0"

// platformLevel is the Android platform whose android.jar javac compiles
// against: cogship's default target.
const platformLevel = 35

// minLevel is the lowest Android API level the dex runs on: cogship's
// lowest minimum.
const minLevel = 29

// javaRelease is the Java release javac targets, which d8 takes in.
const javaRelease = "11"

// jdkMajorVersion is the major version of the JDK whose javac compiles the
// class.
const jdkMajorVersion = "25"

// sourceFolder is the folder, under host's, of the Java source and its dex.
const sourceFolder = "redist/android/lib"

func main() {
	if err := generate(); err != nil {
		fmt.Fprintln(os.Stderr, "generate:", err)
		os.Exit(1)
	}
}

// generate compiles sourceFolder's Java source into its classes.dex, which
// d8 writes there, walking the classes in lexical order.
func generate() error {
	sdk := os.Getenv("ANDROID_HOME")
	if sdk == "" {
		return errors.New("ANDROID_HOME names no Android SDK")
	}
	androidJar := filepath.Join(sdk, "platforms", fmt.Sprintf("android-%d", platformLevel), "android.jar")
	d8Jar := filepath.Join(sdk, "build-tools", buildToolsVersion, "lib", "d8.jar")
	if _, err := os.Stat(androidJar); err != nil {
		return fmt.Errorf("%w: install it with sdkmanager \"platforms;android-%d\"", err, platformLevel)
	}
	if _, err := os.Stat(d8Jar); err != nil {
		return fmt.Errorf("%w: install it with sdkmanager \"build-tools;%s\"", err, buildToolsVersion)
	}
	classes, err := os.MkdirTemp("", "host-classes-")
	if err != nil {
		return err
	}
	defer os.RemoveAll(classes)
	sources, err := filepath.Glob(filepath.Join(sourceFolder, "*.java"))
	if err != nil {
		return err
	}
	javac := findJavaTool("javac")
	if err := checkJavacVersion(javac); err != nil {
		return err
	}
	javacArguments := append([]string{"--release", javaRelease, "-classpath", androidJar, "-d", classes}, sources...)
	if err := run(javac, javacArguments...); err != nil {
		return err
	}
	var classFiles []string
	err = filepath.WalkDir(classes, func(file string, entry fs.DirEntry, err error) error {
		if err == nil && strings.HasSuffix(file, ".class") {
			classFiles = append(classFiles, file)
		}
		return err
	})
	if err != nil {
		return err
	}
	d8Arguments := append([]string{"-cp", d8Jar, "com.android.tools.r8.D8", "--release", "--min-api", fmt.Sprint(minLevel), "--lib", androidJar, "--output", sourceFolder}, classFiles...)
	return run(findJavaTool("java"), d8Arguments...)
}

// findJavaTool answers the path of the JDK's tool name: in JAVA_HOME's bin, else
// the bare name, which PATH resolves.
func findJavaTool(name string) string {
	if home := os.Getenv("JAVA_HOME"); home != "" {
		return filepath.Join(home, "bin", name)
	}
	return name
}

// checkJavacVersion answers an error naming javac's version unless javac is
// of a JDK of jdkMajorVersion.
func checkJavacVersion(javac string) error {
	output, err := exec.Command(javac, "-version").Output()
	if err != nil {
		return fmt.Errorf("%s -version: %w", javac, err)
	}
	version := strings.TrimPrefix(strings.TrimSpace(string(output)), "javac ")
	major, _, _ := strings.Cut(version, ".")
	major, _, _ = strings.Cut(major, "-")
	if major != jdkMajorVersion {
		return fmt.Errorf("javac %s is not of JDK %s, whose javac made the committed dex: set JAVA_HOME to a JDK %s", version, jdkMajorVersion, jdkMajorVersion)
	}
	return nil
}

// run runs program with arguments, its output on the command's, and answers
// an error naming it when it fails.
func run(program string, arguments ...string) error {
	command := exec.Command(program, arguments...)
	command.Stdout = os.Stdout
	command.Stderr = os.Stderr
	if err := command.Run(); err != nil {
		return fmt.Errorf("%s: %w", program, err)
	}
	return nil
}
