// Package headless is a plugin binding sfx.BackendSocket to a backend that
// plays nothing, for tests and for runs no one hears, such as a game's
// server, which lists it in place of otosound. Its device is ready, named
// "headless", at the rate Config.SampleRate gives and at zero latency, and it
// accepts every flush's changes and keeps none of them. Its Prepare reads a
// clip's Ogg headers for its rate, channels, length and loop region, decoding
// no samples, so a voice under it still ends when its clip says it would. It
// reports nothing. A test reaches its Backend through Config.TakeBackend.
//
//	supervisor.Spawn(config, workerCount,
//		platform.NewPlugin(),
//		metronome.NewPlugin(),
//		sfx.NewPlugin(),
//		headless.NewPlugin(), // in place of otosound
//		game,
//	)
//
// See ../docs/design.md.
package headless
