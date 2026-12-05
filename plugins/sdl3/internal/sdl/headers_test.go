//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl

import (
	"crypto/sha256"
	"encoding/hex"
	"os"
	"path/filepath"
	"testing"
)

// releaseFiles are the SHA-256 of the headers as libsdl-org/SDL's
// release-3.4.22 ships them, include/SDL3 of SDL3-3.4.22.tar.gz at 4efb4a0,
// and of its LICENSE.txt: the headers SDL_events.h, SDL_init.h, SDL_video.h,
// SDL_metal.h, SDL_hints.h, SDL_version.h, SDL_properties.h and SDL_error.h
// include, every target's.
var releaseFiles = map[string]string{
	"SDL3/SDL_atomic.h":           "42b130672823adfe1225f7b68d65919444a21b618c86b40e9d44e027db29de9e",
	"SDL3/SDL_audio.h":            "843067f18022be47c98f7a836534b0dc09ba8c23f5a07f4fe57712741478d321",
	"SDL3/SDL_begin_code.h":       "00e0196d5356ca8c38557d8d473c78735aacb4412ba0c6d1012e8df387270e28",
	"SDL3/SDL_blendmode.h":        "3a3e25b43bb2ab520b59a50c101a06f4ce17af27e2250a4dfd6cb296c973c3d1",
	"SDL3/SDL_camera.h":           "e317c60e7bff8db50358d021813661a9c7de36ac11f655f21fb45b2cf3b3cd2a",
	"SDL3/SDL_close_code.h":       "67aeed66c5310ac5dc62bc0f1c03713719f28529033cde6bb668d5964d179c27",
	"SDL3/SDL_endian.h":           "19405eb59c29e5a4eb69afdcf3c38bd678fcf5660a529ec0b8015a82ba602d91",
	"SDL3/SDL_error.h":            "c3fb65e2899d341f84ab3a0bbe99646d51efab252290fff28ce36ffc7b5f9a34",
	"SDL3/SDL_events.h":           "df509bcdb9fb84ad82ebfbd3d77eb8176e0c34ed5dc54044f8e20e97e72214f7",
	"SDL3/SDL_gamepad.h":          "93beab034992a9ff3392dfbfb461862fca22301ea5eb9f7d96c2dc37457fb487",
	"SDL3/SDL_guid.h":             "556ed320776337ef8af8fada3e3fe4a795dddc2abfb7f4813830acb3272d879e",
	"SDL3/SDL_hints.h":            "52e6464e6231737e39498819d2fcc5d78cfb4eef4eef6cc18c2d86c3ac705d1b",
	"SDL3/SDL_init.h":             "4b13bf96c7f2c2efd1bdf9d935ab0d436cd238d626f5f09bd7f27adeff27b0c7",
	"SDL3/SDL_iostream.h":         "81f8719b82f61d00a96dac7b97313115172e82e05361878dbcbaad96e334aed8",
	"SDL3/SDL_joystick.h":         "de936f3314f39bb02aaf3afc758aa3af7cf5cd2152c2265369d7dc5abca1f1bb",
	"SDL3/SDL_keyboard.h":         "5e3b9ef098feb64b3be19850e1e9498a79fe697d795d17b22581ea7f3d8988b1",
	"SDL3/SDL_keycode.h":          "398e8d68d97b1e197678401fbf900eb41860cc5bf2637fc5319779f4dee1e3a3",
	"SDL3/SDL_metal.h":            "0689f189d73dc0b9b314013f77505cbeca10d96b23556a057ee8d676b46d8983",
	"SDL3/SDL_mouse.h":            "6caff19a4841afc5cab4254e94a73de874a331a6539f87d2d2c61a7c5e5d7e5b",
	"SDL3/SDL_mutex.h":            "c0218aeee31ba40f4f2990dfff5184d22cdd39907da834027d31f75f3a50a32e",
	"SDL3/SDL_pen.h":              "30cf6dacd1a7ce079c4c2e53df32f85ecdf1f4056fce08089abc26208bb32055",
	"SDL3/SDL_pixels.h":           "a4c17ec0b7bd9ddd631cad62cb38bae7d3e1f2b9522914a816a5e86433691ade",
	"SDL3/SDL_platform_defines.h": "ab5692c00d4aca81466688a6c9abe7f5154070b6118f48a67490d81dff6ad36e",
	"SDL3/SDL_power.h":            "ed0346c3c7454da4e305feb5a650a0859053442c68b388dc60848e002b86f3e2",
	"SDL3/SDL_properties.h":       "f66e621b2b9d7d9c8126bfbc31a50f90f515ddf9e090b6e1cc6ea24b343bdd4a",
	"SDL3/SDL_rect.h":             "f5a5c39fbffd41eadbeb50e2ddfa4ffe655ff14241a23e4f20de4cce48e82d6e",
	"SDL3/SDL_scancode.h":         "c55b3c2411c35da009ab3d60b6e9d33207360d00bbfc3d438cb83cc08c61d2da",
	"SDL3/SDL_sensor.h":           "8c91002fc95799b820d07671541c97c012f77bcf8eb16f624e717142fa051c72",
	"SDL3/SDL_stdinc.h":           "e0d5fca5b28872c2bb67daed0d4c3ad38d349a5a790b85193f02b917f941ce35",
	"SDL3/SDL_surface.h":          "af7418209a81fb51bc5ae39dd330e537dc4a5ae3fbab3726dc4942bec8a9bca4",
	"SDL3/SDL_thread.h":           "b5f2b2d88729338cb0c1e95398f112bccbb343fcf960e2dae080e3695be1be76",
	"SDL3/SDL_touch.h":            "e69c97c2fc210f1e8eab7199173097b4f4196a3ea4a39e1d08a48a145cc92132",
	"SDL3/SDL_version.h":          "57699fa4dbf6bb1baccdca06b7349968275750180549652c244f954d12d003ac",
	"SDL3/SDL_video.h":            "93d9b525e8ae53620da3d6a9ea641a81ee25e2bdcada405540eb0a86ba38cffe",
	"LICENSE.txt":                 "1c040b8271b37e5076359f8fd54240e371114112924d2df81ef87c7d6a1dfdfd",
}

func TestTheHeadersAreTheReleasesOwn(t *testing.T) {
	for name, want := range releaseFiles {
		contents, err := os.ReadFile(filepath.Join("headers", name))
		if err != nil {
			t.Fatal(err)
		}
		if sum := sha256.Sum256(contents); hex.EncodeToString(sum[:]) != want {
			t.Errorf("headers/%s is not the release's: its SHA-256 is %x, want %s", name, sum, want)
		}
	}
	files, err := filepath.Glob(filepath.Join("headers", "SDL3", "*"))
	if err != nil {
		t.Fatal(err)
	}
	if len(files)+1 != len(releaseFiles) {
		t.Errorf("headers/SDL3 holds %d files, want the %d releaseFiles names", len(files), len(releaseFiles)-1)
	}
}
