//! The clock of a run (../../clock.h).
use bevy::prelude::*;

const LOAD_SECONDS: f64 = 6.0;

#[derive(Resource, Default)]
pub struct Clock {
    times: Vec<f64>,
    start: Option<f64>,
    last: f64,
    asked: bool,
}

impl Clock {
    /// The number of characters from this frame on, 0 to end, or None for as many as before.
    pub fn frame(&mut self, now: f64) -> Option<usize> {
        if self.asked {
            let Some(start) = self.start else {
                (self.start, self.last) = (Some(now), now);
                return None;
            };
            self.times.push((now - self.last) * 1000.0);
            self.last = now;
            if now - start < LOAD_SECONDS {
                return None;
            }
        }
        let next = ask_next(&self.times);
        self.times.clear();
        (self.start, self.asked) = (None, true);
        Some(next)
    }
}

#[cfg(not(target_arch = "wasm32"))]
fn ask_next(times: &[f64]) -> usize {
    let line: Vec<String> = times.iter().map(|t| format!("{t:.4}")).collect();
    println!("BENCH {}", line.join(","));
    let mut next = String::new();
    std::io::stdin().read_line(&mut next).ok();
    next.trim().parse().unwrap_or(0)
}

#[cfg(target_arch = "wasm32")]
fn ask_next(times: &[f64]) -> usize {
    #[wasm_bindgen::prelude::wasm_bindgen]
    extern "C" {
        #[wasm_bindgen(js_name = benchNext)]
        fn bench_next(times: &[f64]) -> u32;
    }
    bench_next(times) as usize
}
