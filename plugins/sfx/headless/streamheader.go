package headless

import (
	"bytes"
	"encoding/binary"
	"errors"
)

// The layout of an Ogg page: its header's size without the segment table, the
// most a whole page can take, the pattern it begins with, and the flag of a
// stream's last one.
const (
	oggPageHeaderSize = 27
	maxOggPageSize    = oggPageHeaderSize + 255 + 255*255
	oggCapturePattern = "OggS"
	oggPageFlagLast   = 4
)

// The layout of a Vorbis header packet: a type byte with the signature after
// it, then for an identification header a version, a channel count, a rate,
// three bitrates, the block sizes and the framing bit.
const (
	vorbisIdentificationPrefix = "\x01vorbis"
	vorbisCommentPrefix        = "\x03vorbis"
	vorbisIdentificationSize   = 23
)

// streamHeader is what an Ogg Vorbis stream says about itself: its format and
// its comments, from its first two packets, and its length, from its last
// page.
type streamHeader struct {
	sampleRate int
	channels   int
	// frames is zero when no length could be read.
	frames   int64
	comments []string
}

// readStreamHeader reads encoded's identification and comment headers and its
// last page's granule position. It reads no setup header, decodes no samples
// and checks no checksum, so it answers for a stream whose audio is corrupt.
func readStreamHeader(encoded []byte) (streamHeader, error) {
	packets, err := readPackets(encoded, 2)
	if err != nil {
		return streamHeader{}, err
	}
	identification, ok := bytes.CutPrefix(packets[0], []byte(vorbisIdentificationPrefix))
	if !ok || len(identification) < vorbisIdentificationSize {
		return streamHeader{}, errors.New("vorbis: no identification header")
	}
	if binary.LittleEndian.Uint32(identification) != 0 || identification[vorbisIdentificationSize-1]&1 == 0 {
		return streamHeader{}, errors.New("vorbis: malformed identification header")
	}
	comments, ok := bytes.CutPrefix(packets[1], []byte(vorbisCommentPrefix))
	if !ok {
		return streamHeader{}, errors.New("vorbis: no comment header")
	}
	return streamHeader{
		sampleRate: int(binary.LittleEndian.Uint32(identification[5:])),
		channels:   int(identification[4]),
		frames:     readLastGranule(encoded),
		comments:   readComments(comments),
	}, nil
}

// readPackets answers encoded's first count packets, each joined from the
// pages it spans.
func readPackets(encoded []byte, count int) ([][]byte, error) {
	var packets [][]byte
	var packet []byte
	for {
		page, err := readOggPage(encoded)
		if err != nil {
			return nil, err
		}
		if len(encoded) < page.size {
			return nil, errors.New("ogg: page cut short")
		}
		body := encoded[page.size-page.bodySize : page.size]
		for _, size := range page.segments {
			packet = append(packet, body[:size]...)
			body = body[size:]
			if size == 255 {
				continue
			}
			packets = append(packets, packet)
			if len(packets) == count {
				return packets, nil
			}
			packet = nil
		}
		encoded = encoded[page.size:]
	}
}

// readLastGranule answers the granule position of encoded's last page, which
// is the stream's length in frames, or zero when the pages at its end will not
// parse. It looks in no more of encoded than the largest page takes, whatever
// the stream's length. A last page whose body is cut short still counts.
func readLastGranule(encoded []byte) int64 {
	tail := encoded[max(0, len(encoded)-maxOggPageSize):]
	tail = tail[max(0, bytes.Index(tail, []byte(oggCapturePattern))):]
	var granule int64
	for len(tail) > 0 {
		page, err := readOggPage(tail)
		if err != nil {
			return 0
		}
		granule = page.granule
		if page.last {
			break
		}
		tail = tail[min(page.size, len(tail)):]
	}
	return granule
}

// readComments answers the comments of a comment header's packet, after its
// prefix: the vendor string, a count, and each comment behind its length. A
// packet that ends early answers the comments before its end.
func readComments(packet []byte) []string {
	_, rest, ok := cutLengthPrefixed(packet)
	if !ok || len(rest) < 4 {
		return nil
	}
	count := binary.LittleEndian.Uint32(rest)
	rest = rest[4:]
	var comments []string
	for range count {
		var comment []byte
		comment, rest, ok = cutLengthPrefixed(rest)
		if !ok {
			break
		}
		comments = append(comments, string(comment))
	}
	return comments
}

// cutLengthPrefixed cuts the bytes data begins with, behind their 32-bit
// length, and reports whether data holds all of them.
func cutLengthPrefixed(data []byte) (cut, rest []byte, ok bool) {
	if len(data) < 4 {
		return nil, nil, false
	}
	length := uint64(binary.LittleEndian.Uint32(data))
	data = data[4:]
	if uint64(len(data)) < length {
		return nil, nil, false
	}
	return data[:length], data[length:], true
}

// oggPage is an Ogg page's header.
type oggPage struct {
	// granule is the position the last packet ending on the page ends at, in
	// frames.
	granule int64
	// last says the page is its stream's last.
	last bool
	// segments is the sizes the page's body is cut into. A packet ends at the
	// first below 255.
	segments []byte
	// bodySize is the sum of segments.
	bodySize int
	// size is the whole page's.
	size int
}

// readOggPage reads the header of the page data begins with. data need not
// hold the page's body.
func readOggPage(data []byte) (oggPage, error) {
	if len(data) < oggPageHeaderSize {
		return oggPage{}, errors.New("ogg: page header cut short")
	}
	if string(data[:4]) != oggCapturePattern {
		return oggPage{}, errors.New("ogg: no page where one should begin")
	}
	if data[4] != 0 {
		return oggPage{}, errors.New("ogg: unsupported version")
	}
	headerSize := oggPageHeaderSize + int(data[26])
	if len(data) < headerSize {
		return oggPage{}, errors.New("ogg: page header cut short")
	}
	page := oggPage{
		granule:  int64(binary.LittleEndian.Uint64(data[6:])),
		last:     data[5]&oggPageFlagLast != 0,
		segments: data[oggPageHeaderSize:headerSize],
	}
	for _, size := range page.segments {
		page.bodySize += int(size)
	}
	page.size = headerSize + page.bodySize
	return page, nil
}
