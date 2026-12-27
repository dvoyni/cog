//! The paragraphs of ../../paragraph.h.
use bevy::prelude::*;

const WORDS: &str = "\
     the engine draws a page of text again in every frame and each line breaks where its words no longer \
     fit so that old river stone light under quiet morning garden window travel between mountain summer \
     little yellow lantern harbour winter silver branches remember distance machine number measure \
     carefully with from over paper letters sentence paragraph because nothing stays same for long enough \
     here";
pub const LENGTH: usize = 500;

#[derive(Resource)]
pub struct Random(u64);

impl Default for Random {
    fn default() -> Self {
        Random(1)
    }
}

impl Random {
    fn next(&mut self) -> f32 {
        self.0 = self.0 * 16807 % 2147483647;
        (self.0 as f64 / 2147483647.0) as f32
    }
}

pub struct Paragraph {
    pub text: String,
    /// Its top left, from the page's, down.
    pub at: Vec2,
    pub color: Color,
}

pub fn make_paragraph(i: usize, random: &mut Random) -> Paragraph {
    let color = Color::srgb(0.6 + 0.4 * random.next(), 0.6 + 0.4 * random.next(), 0.6 + 0.4 * random.next());
    let words: Vec<&str> = WORDS.split(' ').collect();
    let mut text = format!("Paragraph {:04} has been drawn 000000 times.", i + 1);
    while text.len() < LENGTH - 1 {
        text.push(' ');
        text.push_str(words[(random.next() * 64.0) as usize % 64]);
    }
    text.truncate(LENGTH - 1);
    text.push('.');
    let shift = i / 20 % 8 * 2;
    Paragraph { text, at: Vec2::new((i % 4 * 480 + 4 + shift) as f32, (i / 4 % 5 * 216 + 4 + shift) as f32), color }
}

/// How far up a still page stands at its nth frame.
pub fn page_offset(shown: usize) -> f32 {
    let at = shown % 200;
    (if at < 100 { at } else { 200 - at }) as f32
}
