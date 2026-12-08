package headless

// NewBackend answers a backend whose device reports sampleRate, for the
// package's tests of the backend itself, which need no kernel; a test of the
// plugin takes its backend through Config.TakeBackend.
var NewBackend = newBackend
