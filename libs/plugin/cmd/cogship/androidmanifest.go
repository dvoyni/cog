package main

import (
	"fmt"
	"strings"
)

// androidConfigChanges is every configuration change Android 15 has, each
// handled by the running activity in place of a relaunch, so that a turn or
// a font change never restarts the game.
const androidConfigChanges = "mcc|mnc|locale|touchscreen|keyboard|keyboardHidden|navigation|screenLayout|fontScale|uiMode|orientation|density|screenSize|smallestScreenSize|layoutDirection|colorMode|fontWeightAdjustment|grammaticalGender"

// androidScreenOrientations maps each -android-orientation to the
// screenOrientation it writes, each following the system's rotation lock.
var androidScreenOrientations = map[string]string{
	"landscape": "userLandscape",
	"portrait":  "userPortrait",
	"any":       "fullUser",
}

// defaultAndroidCategory is the appCategory of an APK that -category names
// none.
const defaultAndroidCategory = "game"

// androidCategories is every appCategory Android gives an application.
var androidCategories = []string{"accessibility", "audio", "game", "image", "maps", "news", "productivity", "social", "video"}

// hostActivityName is the class of host's NativeActivity subclass, whose dex
// host's redist tree carries: the activity of an APK holding a dex.
const hostActivityName = "com.dvoyni.cog.HostActivity"

// androidManifestOptions is what an APK's manifest says of its game.
type androidManifestOptions struct {
	identifier  string
	label       string // the game's name, as the launcher shows it
	category    string // one of androidCategories
	libraryName string // the game's library, without lib and .so
	minLevel    int
	targetLevel int
	orientation string // a key of androidScreenOrientations
	version     string // empty for none
	versionCode int64
	permissions []string
	hasCode     bool // the APK holds a dex
}

// makeAndroidManifest answers the AndroidManifest.xml of an APK whose
// activity loads the game's library: host's NativeActivity subclass, with
// the application's code, when the APK holds a dex, otherwise the
// framework's NativeActivity, with none.
func makeAndroidManifest(options androidManifestOptions) []byte {
	activity := "android.app.NativeActivity"
	if options.hasCode {
		activity = hostActivityName
	}
	var manifest strings.Builder
	fmt.Fprintf(&manifest, `<?xml version="1.0" encoding="utf-8"?>
<manifest xmlns:android="http://schemas.android.com/apk/res/android"
    package="%s"
    android:versionCode="%d"`, options.identifier, options.versionCode)
	if options.version != "" {
		fmt.Fprintf(&manifest, `
    android:versionName="%s"`, escapeAndroidText(options.version))
	}
	fmt.Fprintf(&manifest, `>
  <uses-sdk android:minSdkVersion="%d" android:targetSdkVersion="%d"/>
`, options.minLevel, options.targetLevel)
	for _, permission := range options.permissions {
		fmt.Fprintf(&manifest, "  <uses-permission android:name=\"%s\"/>\n", escapeAndroidText(permission))
	}
	fmt.Fprintf(&manifest, `  <application
      android:label="%s"
      android:icon="@mipmap/%s"
      android:hasCode="%t"
      android:extractNativeLibs="false"
      android:appCategory="%s"
      android:enableOnBackInvokedCallback="false"
      android:theme="@android:style/Theme.NoTitleBar.Fullscreen">
    <activity
        android:name="%s"
        android:exported="true"
        android:launchMode="singleTask"
        android:screenOrientation="%s"
        android:configChanges="%s">
      <meta-data android:name="android.app.lib_name" android:value="%s"/>
      <intent-filter>
        <action android:name="android.intent.action.MAIN"/>
        <category android:name="android.intent.category.LAUNCHER"/>
      </intent-filter>
    </activity>
  </application>
</manifest>
`, escapeAndroidText(options.label), launcherIconName, options.hasCode, options.category, activity, androidScreenOrientations[options.orientation], androidConfigChanges, escapeAndroidText(options.libraryName))
	return []byte(manifest.String())
}

// escapeAndroidText answers text as an attribute's value that aapt2 reads
// back as text: XML-escaped, with a backslash before each backslash and
// quote, which aapt2 takes as escapes, and before a leading @ or ?, which it
// takes for a reference.
func escapeAndroidText(text string) string {
	text = strings.NewReplacer(`\`, `\\`, `"`, `\"`, `'`, `\'`).Replace(text)
	if strings.HasPrefix(text, "@") || strings.HasPrefix(text, "?") {
		text = `\` + text
	}
	return escapeXML(text)
}
