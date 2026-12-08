//go:build amd64 || arm64

package host

// urlOpener is the plugin's platform.URLSocket on Android: it opens a URL
// through the Java class's openURL, Intent.ACTION_VIEW, on the activity
// alive. It shares nothing with the plugin, so platform may call it from any
// job, and it holds no reference to the plugin.
type urlOpener struct{}

// Open asks Android to open url with the app that takes it, the browser for
// https://, through Intent.ACTION_VIEW on the activity alive, and answers an
// error where no app takes it or Java throws, which logcat tells, and
// errors.ErrUnsupported in an APK with no host Java class. While no activity
// lives, as between an activity's end and the one Android makes again, it
// holds url for the next and answers nil, a failure then logged. It may be
// called from any goroutine, the activity's end waiting for the call.
func (urlOpener) Open(url string) error {
	return currentActivity.openURL(url)
}
