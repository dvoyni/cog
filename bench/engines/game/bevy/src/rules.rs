//! The rules of ../../game.h. y goes down.
use bevy::prelude::*;

pub const TILE: usize = 32;
pub const COLUMNS: usize = 64;
pub const ROWS: usize = 38;
pub const STEP: f32 = 1.0 / 60.0;
pub const LABELS: usize = 20;
pub const CHANGING_LABELS: usize = 6;

#[derive(Resource)]
pub struct Random(pub u64);

impl Random {
    pub fn next(&mut self) -> f32 {
        self.0 = self.0 * 16807 % 2147483647;
        (self.0 as f64 / 2147483647.0) as f32
    }
}

/// Each layer's tiles, row by row: 0 to 3 grass, 4 to 7 what lies on it, 8 to 11 a wall.
#[derive(Resource)]
pub struct Map {
    pub ground: Vec<u16>,
    pub above: Vec<u16>,
}

impl Map {
    pub fn new(random: &mut Random) -> Self {
        let mut map = Map { ground: vec![], above: vec![] };
        for row in 0..ROWS {
            for column in 0..COLUMNS {
                map.ground.push((random.next() * 4.0) as u16);
                let is_wall =
                    random.next() < 0.08 || row == 0 || row == ROWS - 1 || column == 0 || column == COLUMNS - 1;
                map.above.push(if is_wall { 8 } else { 4 } + (random.next() * 4.0) as u16);
            }
        }
        map
    }

    fn is_wall_at(&self, at: Vec2) -> bool {
        self.above[at.y as usize / TILE * COLUMNS + at.x as usize / TILE] >= 8
    }
}

const DIRECTIONS: [Vec2; 4] = [Vec2::Y, Vec2::NEG_Y, Vec2::NEG_X, Vec2::X];

#[derive(Component)]
pub struct Person {
    pub at: Vec2,
    speed: f32,
    walked: f32,
    direction: usize,
}

impl Person {
    pub fn new(map: &Map, random: &mut Random) -> Self {
        let (column, row) = loop {
            let column = 1 + (random.next() * (COLUMNS - 2) as f32) as usize;
            let row = 1 + (random.next() * (ROWS - 2) as f32) as usize;
            if map.above[row * COLUMNS + column] < 8 {
                break (column, row);
            }
        };
        let x = (column * TILE + 8) as f32 + random.next() * 16.0;
        let y = (row * TILE + 8) as f32 + random.next() * 16.0;
        let direction = (random.next() * 4.0) as usize;
        let speed = 40.0 + 60.0 * random.next();
        Person { at: Vec2::new(x, y), speed, walked: random.next() * 8.0, direction }
    }

    pub fn step(&mut self, map: &Map) {
        let direction = DIRECTIONS[self.direction];
        self.at += direction * self.speed * STEP;
        if map.is_wall_at(self.at + direction * 14.0) {
            self.direction ^= 1;
        }
        self.walked = (self.walked + 10.0 * STEP) % 8.0;
    }

    /// Its image's place in its atlas.
    pub fn frame(&self) -> usize {
        self.direction * 8 + self.walked as usize
    }
}

#[derive(Component)]
pub struct Particle {
    pub at: Vec2,
    pub age: f32,
    velocity: Vec2,
}

/// Particles' own random numbers, so that they leave the people's as they are.
#[derive(Resource)]
pub struct ParticleRandom(pub u32);

impl ParticleRandom {
    fn next(&mut self) -> f32 {
        self.0 = self.0.wrapping_mul(1664525).wrapping_add(1013904223);
        (self.0 >> 8) as f32 / 16777216.0
    }
}

impl Particle {
    pub fn puff(person: Vec2, age: f32, random: &mut ParticleRandom) -> Self {
        let at = person + Vec2::new(random.next() * 12.0 - 6.0, 12.0);
        Particle { at, age, velocity: Vec2::new(random.next() * 20.0 - 10.0, -20.0 - random.next() * 20.0) }
    }

    pub fn spark(person: Vec2, age: f32, random: &mut ParticleRandom) -> Self {
        let velocity = Vec2::from_angle(random.next() * std::f32::consts::TAU) * (20.0 + random.next() * 60.0);
        Particle { at: person + Vec2::new(random.next() * 16.0 - 8.0, -4.0), age, velocity }
    }

    pub fn step(&mut self, person: Vec2, is_spark: bool, random: &mut ParticleRandom) {
        self.age += STEP;
        if self.age >= 1.0 {
            let make = if is_spark { Self::spark } else { Self::puff };
            *self = make(person, self.age - 1.0, random);
        }
        self.at += self.velocity * STEP;
    }
}

pub fn camera_at(shown: usize) -> Vec2 {
    let shown = shown as f32;
    Vec2::new((64.0 + 64.0 * (shown * 0.01).sin()).round(), (68.0 + 68.0 * (shown * 0.013).sin()).round())
}

pub fn bar_level(bar: usize, shown: usize) -> f32 {
    0.5 + 0.5 * (shown as f32 * 0.02 + bar as f32 * 2.0).sin()
}

pub fn write_label(label: usize, shown: usize, people: usize) -> String {
    match label {
        0..3 => {
            let name = ["Health", "Mana", "Stamina"][label];
            format!("{name} {:3}/100", (100.0 * bar_level(label, shown)) as i32)
        }
        3 => format!("Frame {shown:06}"),
        4 => format!("Camera {:3}, {:3}", camera_at(shown).x, camera_at(shown).y),
        5 => format!("Gold {:05}", 1000 + shown / 10),
        6 => format!("People {people}"),
        7 => "Level 7 ranger".into(),
        8 => "Find the old lantern".into(),
        9 => "Inventory".into(),
        _ => ((label - 9) % 10).to_string(),
    }
}

pub fn place_label(label: usize) -> Vec2 {
    let (x, y) = match label {
        0..3 => (24, 16 + label * 28),
        3..9 => (1700, 16 + (label - 3) * 22),
        9 => (702, 838),
        _ => (702 + (label - 10) * 52 + 5, 861),
    };
    Vec2::new(x as f32, y as f32)
}
