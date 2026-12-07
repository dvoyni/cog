package headless_test

import (
	"bytes"
	"encoding/binary"
	"errors"
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/plugins/sfx/headless"
)

// A comment header longer than a page, as one carrying cover art is, is
// joined from the pages it spans: the loop tags after the art are read.
func TestPrepareReadsACommentHeaderThatSpansPages(t *testing.T) {
	packet := makeCommentPacket("ART="+strings.Repeat("x", 100_000), "LOOPSTART=11025", "LOOPEND=33075")

	prepared, _, err := headless.NewBackend(48000).Prepare(nil, makeStream(t, packet))
	if err != nil {
		t.Fatalf("preparing a stream whose comments span pages: %v", err)
	}
	region, ok := prepared.LoopRegion().Get()
	if !ok || region.Start != convertToSeconds(11025) || region.End != convertToSeconds(33075) {
		t.Fatalf("the region is %v, present %v, want 11025 to 33075 frames", region, ok)
	}
	if prepared.Duration() != clipDuration {
		t.Fatalf("Duration = %v, want %v", prepared.Duration(), clipDuration)
	}
}

// A comment header that ends early costs the clip only the comments past its
// end, whichever of its lengths lies.
func TestACommentHeaderThatEndsEarlyCostsOnlyItsTags(t *testing.T) {
	backend := headless.NewBackend(48000)
	whole := makeCommentPacket("TITLE=Pleasant Moments", "LOOPSTART=11025")
	for length := len("\x03vorbis"); length < len(whole)-1; length++ {
		prepared, _, err := backend.Prepare(nil, makeStream(t, whole[:length]))
		if err != nil {
			t.Fatalf("a comment header cut to %d bytes failed the clip: %v", length, err)
		}
		if prepared.LoopRegion().Present() || prepared.LoopRegionErr() != nil {
			t.Fatalf("a comment header cut to %d bytes answered a loop region", length)
		}
	}

	endless := bytes.Clone(whole)
	binary.LittleEndian.PutUint32(endless[len("\x03vorbis"):], 0xffffffff)
	if _, _, err := backend.Prepare(nil, makeStream(t, endless)); err != nil {
		t.Fatalf("a vendor string longer than its packet failed the clip: %v", err)
	}
}

// A clip cut short anywhere is prepared or refused, and never panics. One cut
// inside its first two packets is not Ogg Vorbis.
func TestPrepareTakesAClipCutShortAnywhere(t *testing.T) {
	backend := headless.NewBackend(48000)
	clip := readFixture(t)
	for length := range len(clip) {
		_, _, err := backend.Prepare(nil, clip[:length])
		var refused headless.ErrNotOggVorbis
		if length < 58 && !errors.As(err, &refused) {
			t.Fatalf("a clip cut to %d bytes answered %v, want an ErrNotOggVorbis", length, err)
		}
	}
}

// makeStream builds an Ogg stream of the fixture's identification header, the
// comment header packet given, over as many pages as it takes, and a last page
// of no audio at the fixture's length.
func makeStream(t *testing.T, comments []byte) []byte {
	t.Helper()
	clip := readFixture(t)
	head, body := measurePage(t, clip)
	stream := bytes.Clone(clip[:head+body])
	for segments := range slices.Chunk(makeLacing(len(comments)), 255) {
		size := 0
		for _, segment := range segments {
			size += int(segment)
		}
		stream = append(stream, makePage(t, 0, 0, segments, comments[:size])...)
		comments = comments[size:]
	}
	return append(stream, makePage(t, 4, clipFrames, nil, nil)...)
}

// makeCommentPacket builds a Vorbis comment header packet of the comments.
func makeCommentPacket(comments ...string) []byte {
	return appendComments([]byte("\x03vorbis\x00\x00\x00\x00\x00\x00\x00\x00\x01"), comments)
}

// makePage builds an Ogg page, its checksum sealed.
func makePage(t *testing.T, flags byte, granule uint64, segments, body []byte) []byte {
	t.Helper()
	page := make([]byte, 27, 27+len(segments)+len(body))
	copy(page, "OggS")
	page[5] = flags
	binary.LittleEndian.PutUint64(page[6:], granule)
	page[26] = byte(len(segments))
	page = append(page, segments...)
	page = append(page, body...)
	sealPage(t, page)
	return page
}
