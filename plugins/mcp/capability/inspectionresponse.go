package capability

// InspectionResponse is the answer every inspection capability shares, a
// plugin's inspection of one frame as text: render's, canvas's and ui's, each
// holding the text of the layers below it. It names the inspected frame's
// render beat, and holds the text inline, or the path of the file it was
// written to when the agent named one, keeping only the beat and the path.
type InspectionResponse struct {
	// Tick is the inspected frame's render tick.
	Tick uint64 `json:"tick" jsonschema:"the inspected frame's render tick"`
	// InterpolatedTick is the update tick whose state the frame shows: a
	// capture and an inspection show one moment when theirs match.
	InterpolatedTick uint64 `json:"interpolatedTick" jsonschema:"the update tick whose state the frame shows; a capture and an inspection show one moment when theirs match"`
	// Path is the file the text was written to, set when the agent named one.
	Path string `json:"path,omitempty" jsonschema:"the file the text was written to, when you named one"`
	// Text is the inspection's text, set when the agent named no file.
	Text string `json:"text,omitempty" jsonschema:"the inspection's text, when you named no file"`
}
