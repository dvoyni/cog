package ui

// storeChunkLength is how many places a chunkedStore allocates at once.
const storeChunkLength = 64

// chunkedStore hands out places for values of E, in chunks that never move, so the
// pointers to them stay good as it grows, and takes them all back at once.
type chunkedStore[E any] struct {
	chunks    []*[storeChunkLength]E
	usedCount int
}

// take answers the next place, zero, adding a chunk when those there are, are full.
func (store *chunkedStore[E]) take() *E {
	chunkIndex := store.usedCount / storeChunkLength
	if chunkIndex == len(store.chunks) {
		store.chunks = append(store.chunks, new([storeChunkLength]E))
	}
	place := &store.chunks[chunkIndex][store.usedCount%storeChunkLength]
	store.usedCount++
	return place
}

// clear lets go of what the places hold, which are free again.
func (store *chunkedStore[E]) clear() {
	for _, chunk := range store.chunks {
		used := chunk[:min(store.usedCount, storeChunkLength)]
		clear(used)
		store.usedCount -= len(used)
	}
}
