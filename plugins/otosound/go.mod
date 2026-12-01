module github.com/dvoyni/cog/plugins/otosound

go 1.27

require (
	github.com/dvoyni/cog/kernel v0.0.0
	github.com/dvoyni/cog/libs/m v0.0.0
	github.com/dvoyni/cog/plugins/platform v0.0.0
	github.com/dvoyni/cog/plugins/sfx v0.0.0
	github.com/ebitengine/oto/v3 v3.5.1
	github.com/jfreymuth/oggvorbis v1.0.5
	golang.org/x/sys v0.47.0
)

// Cog's permanent forks of jfreymuth's Vorbis decoder: upstream takes none of
// their changes.
replace (
	github.com/jfreymuth/oggvorbis => github.com/dvoyni/oggvorbis v1.0.6-0.20260921150857-546236badfd4
	github.com/jfreymuth/vorbis => github.com/dvoyni/vorbis v1.0.3-0.20260921150454-ab3e6ce988a8
)
