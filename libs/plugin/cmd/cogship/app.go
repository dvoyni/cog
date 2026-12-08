package main

import (
	"cmp"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"slices"
	"time"

	"github.com/dvoyni/cog/libs/plugin/internal/redisttree"
)

// appOptions is what the flags of a macOS .app alone give.
type appOptions struct {
	minimumSystem string
	plistEntries  []plistEntry // each -macos-plist
	// givenFlags names each of these flags given, which another system
	// and a folder refuse.
	givenFlags []string
}

// planAppFiles answers the files cogship makes for the .app named appName,
// identified by identifier, whose executable is in executableFolder, its
// Contents/MacOS, as packaging and app say: its Info.plist and its icon,
// each a fileCopy holding its content. It prints a warning for each size of
// the icon scaled up. An Info.plist or an icon that cannot be made, and an
// icon needing the place of one of copies, are each an error.
func planAppFiles(executableFolder, appName, identifier string, packaging packagingOptions, app appOptions, copies []fileCopy) ([]fileCopy, error) {
	infoPlist, plistErr := makeInfoPlist(infoPlistOptions{
		executable:    appName,
		identifier:    identifier,
		displayName:   cmp.Or(packaging.displayName, appName),
		version:       packaging.version,
		buildVersion:  time.Now().Unix() / 60,
		category:      packaging.category,
		minimumSystem: app.minimumSystem,
		entries:       app.plistEntries,
	})
	icon, iconSource, warnings, iconErr := makeAppIcon(packaging.icons)
	if err := errors.Join(plistErr, iconErr); err != nil {
		return nil, err
	}
	for _, warning := range warnings {
		fmt.Fprintln(os.Stderr, warning)
	}
	resourceFolder, _ := redisttree.ShippedFolder("darwin", executableFolder, redisttree.KindFolderResource)
	files := []fileCopy{
		{source: "Info.plist", content: string(infoPlist), folder: filepath.Dir(executableFolder), path: "Info.plist", mode: 0o644},
		{source: iconSource, content: string(icon), folder: resourceFolder, path: appIconName + ".icns", mode: 0o644},
	}
	if problems := checkPlaces(append(slices.Clip(copies), files...)); len(problems) > 0 {
		return nil, errors.Join(problems...)
	}
	return files, nil
}
