package main

import (
	"strings"
	"testing"
)

func TestTheManifestNamesTheGameItsCategoryLibraryLevelsOrientationVersionAndPermissions(t *testing.T) {
	written := makeAndroidManifest(androidManifestOptions{
		identifier:  "com.example.gameandco",
		label:       "Game & Co",
		category:    "audio",
		libraryName: "game",
		minLevel:    30,
		targetLevel: 36,
		orientation: "landscape",
		version:     "1.2.3",
		versionCode: 29945543,
		permissions: []string{"android.permission.INTERNET", "android.permission.VIBRATE"},
	})
	want := `<?xml version="1.0" encoding="utf-8"?>
<manifest xmlns:android="http://schemas.android.com/apk/res/android"
    package="com.example.gameandco"
    android:versionCode="29945543"
    android:versionName="1.2.3">
  <uses-sdk android:minSdkVersion="30" android:targetSdkVersion="36"/>
  <uses-permission android:name="android.permission.INTERNET"/>
  <uses-permission android:name="android.permission.VIBRATE"/>
  <application
      android:label="Game &amp; Co"
      android:icon="@mipmap/ic_launcher"
      android:hasCode="false"
      android:extractNativeLibs="false"
      android:appCategory="audio"
      android:enableOnBackInvokedCallback="false"
      android:theme="@android:style/Theme.NoTitleBar.Fullscreen">
    <activity
        android:name="android.app.NativeActivity"
        android:exported="true"
        android:launchMode="singleTask"
        android:screenOrientation="userLandscape"
        android:configChanges="mcc|mnc|locale|touchscreen|keyboard|keyboardHidden|navigation|screenLayout|fontScale|uiMode|orientation|density|screenSize|smallestScreenSize|layoutDirection|colorMode|fontWeightAdjustment|grammaticalGender">
      <meta-data android:name="android.app.lib_name" android:value="game"/>
      <intent-filter>
        <action android:name="android.intent.action.MAIN"/>
        <category android:name="android.intent.category.LAUNCHER"/>
      </intent-filter>
    </activity>
  </application>
</manifest>
`
	if string(written) != want {
		t.Errorf("the manifest is\n%s\nwant\n%s", written, want)
	}
}

func TestWithoutAVersionTheManifestHasNoVersionNameAndAnyOrientationIsFullUser(t *testing.T) {
	written := string(makeAndroidManifest(androidManifestOptions{identifier: "com.example.game", label: "Game", category: "game", libraryName: "game", minLevel: 29, targetLevel: 35, orientation: "any", versionCode: 1}))
	if strings.Contains(written, "versionName") || !strings.Contains(written, `android:screenOrientation="fullUser"`) {
		t.Errorf("the manifest is\n%s\nwant no versionName and the orientation fullUser", written)
	}
}

func TestWithADexTheManifestHasCodeAndHostsActivity(t *testing.T) {
	written := string(makeAndroidManifest(androidManifestOptions{identifier: "com.example.game", label: "Game", category: "game", libraryName: "game", minLevel: 29, targetLevel: 35, orientation: "any", versionCode: 1, hasCode: true}))
	for _, want := range []string{`android:hasCode="true"`, `<activity
        android:name="com.dvoyni.cog.HostActivity"`} {
		if !strings.Contains(written, want) {
			t.Errorf("the manifest is\n%s\nwant it to hold %s", written, want)
		}
	}
}

func TestTextIsEscapedForXMLAndForAapt2(t *testing.T) {
	for text, want := range map[string]string{
		"Game & Co":   "Game &amp; Co",
		`Say "hi"`:    `Say \&#34;hi\&#34;`,
		"Bob's <Run>": `Bob\&#39;s &lt;Run&gt;`,
		`back\slash`:  `back\\slash`,
		"@string/app": `\@string/app`,
		"?attr":       `\?attr`,
		"Mail @ home": "Mail @ home",
	} {
		if got := escapeAndroidText(text); got != want {
			t.Errorf("%q is escaped %q, want %q", text, got, want)
		}
	}
}
