package main

import (
	"fmt"
	"math"
	"math/rand"
)

// The rules of ../game.h.
const (
	tile       = 32
	columns    = 64
	rows       = 38
	puffCount  = 20
	sparkCount = 20
	slots      = 40
	labels     = 20
	step       = 1.0 / 60
)

var state = 1

func random() float64 {
	state = state * 16807 % 2147483647
	return float64(state) / 2147483647
}

var ground, above [rows][columns]int

func makeMap() {
	for row := range rows {
		for column := range columns {
			ground[row][column] = int(random() * 4)
			first := 4
			if random() < 0.08 || row == 0 || row == rows-1 || column == 0 || column == columns-1 {
				first = 8
			}
			above[row][column] = first + int(random()*4)
		}
	}
}

func isWallAt(x, y float64) bool { return above[int(y)/tile][int(x)/tile] >= 8 }

type person struct {
	x, y, speed, walked float64
	look, direction     int
}

func makePerson(i int) person {
	column, row := 0, 0
	for ok := true; ok; ok = above[row][column] >= 8 {
		column = 1 + int(random()*(columns-2))
		row = 1 + int(random()*(rows-2))
	}
	p := person{x: float64(column*tile+8) + random()*16, look: i % 4}
	p.y = float64(row*tile+8) + random()*16
	p.direction = int(random() * 4)
	p.speed = 40 + 60*random()
	p.walked = random() * 8
	return p
}

var dx, dy = [4]float64{0, 0, -1, 1}, [4]float64{1, -1, 0, 0}

func (p *person) step() {
	p.x += dx[p.direction] * p.speed * step
	p.y += dy[p.direction] * p.speed * step
	if isWallAt(p.x+dx[p.direction]*14, p.y+dy[p.direction]*14) {
		p.direction ^= 1
	}
	p.walked = math.Mod(p.walked+10*step, 8)
}

type particle struct {
	x, y, vx, vy, age float64
}

func makePuff(p *person, age float64) particle {
	return particle{p.x + rand.Float64()*12 - 6, p.y + 12, rand.Float64()*20 - 10, -20 - rand.Float64()*20, age}
}

func makeSpark(p *person, age float64) particle {
	sin, cos := math.Sincos(rand.Float64() * 2 * math.Pi)
	speed := 20 + rand.Float64()*60
	return particle{p.x + rand.Float64()*16 - 8, p.y - 4, cos * speed, sin * speed, age}
}

func (q *particle) step(p *person, make func(*person, float64) particle) {
	q.age += step
	if q.age >= 1 {
		*q = make(p, q.age-1)
	}
	q.x += q.vx * step
	q.y += q.vy * step
}

func camera(shown int) (x, y float64) {
	return math.Round(64 + 64*math.Sin(float64(shown)*0.01)), math.Round(68 + 68*math.Sin(float64(shown)*0.013))
}

func barLevel(bar, shown int) float64 { return 0.5 + 0.5*math.Sin(float64(shown)*0.02+float64(bar)*2) }

func writeLabel(label, shown, people int) string {
	switch {
	case label < 3:
		return fmt.Sprintf("%s %3d/100", [...]string{"Health", "Mana", "Stamina"}[label], int(100*barLevel(label, shown)))
	case label == 3:
		return fmt.Sprintf("Frame %06d", shown)
	case label == 4:
		x, y := camera(shown)
		return fmt.Sprintf("Camera %3d, %3d", int(x), int(y))
	case label == 5:
		return fmt.Sprintf("Gold %05d", 1000+shown/10)
	case label == 6:
		return fmt.Sprintf("People %d", people)
	case label < 10:
		return [...]string{"Level 7 ranger", "Find the old lantern", "Inventory"}[label-7]
	}
	return fmt.Sprint((label - 9) % 10)
}

func placeLabel(label int) (x, y float64) {
	switch {
	case label < 3:
		return 24, float64(16 + label*28)
	case label < 9:
		return 1700, float64(16 + (label-3)*22)
	case label == 9:
		return 702, 838
	}
	return float64(702 + (label-10)*52 + 5), 861
}
