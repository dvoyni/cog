//go:build js && wasm

// Command demo is the engine and the cases behind the page. PROTOTYPE
// (cog#981): throwaway.
package main

import (
	"encoding/json"
	"syscall/js"

	"passes/cases"
	"passes/engine"
)

type node struct {
	Name    string     `json:"name"`
	Kind    string     `json:"kind"`
	Depth   int        `json:"depth"`
	Rect    [4]float32 `json:"rect"`
	Content [4]float32 `json:"content"`
	Clip    [4]float32 `json:"clip"`
	Exact   [2]float32 `json:"exact"`
	Minimum [2]float32 `json:"minimum"`
	Lines   []string   `json:"lines,omitempty"`
	Picture [2]float32 `json:"picture"`
}

type result struct {
	Screen [2]float32    `json:"screen"`
	Nodes  []node        `json:"nodes"`
	Checks []cases.Check `json:"checks"`
}

func main() {
	js.Global().Set("passesCases", js.FuncOf(func(js.Value, []js.Value) any {
		type described struct {
			Key, Title, About string
			Knobs             []cases.Knob
			Steps             []cases.Step
		}
		var all []described
		for _, c := range cases.All {
			all = append(all, described{c.Key, c.Title, c.About, c.Knobs, c.Steps})
		}
		return encode(all)
	}))
	js.Global().Set("passesRun", js.FuncOf(func(_ js.Value, args []js.Value) any {
		for _, c := range cases.All {
			if c.Key != args[0].String() {
				continue
			}
			values := cases.Values{}
			if err := json.Unmarshal([]byte(args[1].String()), &values); err != nil {
				return err.Error()
			}
			scale := float32(args[3].Float())
			tree := c.Run(values, engine.ShortfallRule(args[2].Int()), scale)
			out := result{Screen: [2]float32{c.Screen.X, c.Screen.Y}, Checks: c.Check(tree, values)}
			for _, root := range tree.Roots() {
				walk(tree, root, 0, &out.Nodes)
			}
			return encode(out)
		}
		return "{}"
	}))
	select {}
}

func walk(t *cases.Tree, e *cases.Element, depth int, out *[]node) {
	if !e.Drawn() {
		return
	}
	r, content, clip := t.Rect(e), t.Content(e), t.Clip(e)
	exact, minimum := t.Sizes(e)
	n := node{
		Name: e.Label(), Depth: depth,
		Rect:    [4]float32{r.X, r.Y, r.Width, r.Height},
		Content: [4]float32{content.X, content.Y, content.Width, content.Height},
		Clip:    [4]float32{clip.X, clip.Y, clip.Width, clip.Height},
		Exact:   [2]float32{exact.X, exact.Y},
		Minimum: [2]float32{minimum.X, minimum.Y},
	}
	n.Kind = [...]string{"overlay", "horizontal", "vertical", "grid"}[e.Kind()]
	switch visual := e.Shows().(type) {
	case *cases.Text:
		n.Kind = "text"
		visual.Lines(content.Width, func(line string) { n.Lines = append(n.Lines, line) })
	case *cases.Picture:
		n.Kind = "picture"
		n.Picture = [2]float32{visual.Width, visual.Height}
	case *cases.Panel:
		n.Kind = "panel"
	case *cases.Fixed:
		n.Kind = "box"
	}
	*out = append(*out, n)
	for c := e.FirstChild(); c != nil; c = c.Next() {
		walk(t, c, depth+1, out)
	}
}

func encode(v any) string {
	bytes, err := json.Marshal(v)
	if err != nil {
		return err.Error()
	}
	return string(bytes)
}
