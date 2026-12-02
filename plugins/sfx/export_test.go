package sfx

// VoicesRequest is sfx_voices's request, for sfx's tests to call the
// capability through a capability.Caller.
type VoicesRequest = voicesRequest

// VoicesResponse is sfx_voices's answer, for sfx's tests to call the
// capability through a capability.Caller: it carries the ring of endings,
// which has no game-facing type.
type VoicesResponse = voicesResponse

// EndingEntry is one ending of the ring as sfx_voices answers it, for sfx's
// tests to compare them.
type EndingEntry = endingEntry

// BusVolumeEntry is a bus off unity as sfx_voices answers it, for sfx's tests
// to compare them.
type BusVolumeEntry = busVolumeEntry
