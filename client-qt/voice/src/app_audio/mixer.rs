// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

use std::collections::{HashMap, VecDeque};
use std::time::{Duration, Instant};

use super::{FRAME_SAMPLES, FrameCallback};

// A stream that sent nothing for this long has paused, and is no longer waited for.
const IDLE: Duration = Duration::from_millis(200);

// The most one stream may get ahead while another lags: past it the lagging one is filled with silence.
const MAX_LAG_SAMPLES: usize = FRAME_SAMPLES * 10;

const MAX_QUEUED_SAMPLES: usize = FRAME_SAMPLES * 50;

struct Queue {
    samples: VecDeque<f32>,
    last: Instant,
}

/// Every stream comes from the same audio graph, so they deliver at the same pace: a frame goes out
/// once each stream still playing has one.
pub struct Mixer {
    queues: HashMap<u32, Queue>,
    output: FrameCallback,
    mixed: Vec<f32>,
    frame: Vec<i16>,
}

impl Mixer {
    pub fn new(output: FrameCallback) -> Self {
        Self { queues: HashMap::new(), output, mixed: vec![0.0; FRAME_SAMPLES], frame: vec![0; FRAME_SAMPLES] }
    }

    pub fn push(&mut self, id: u32, bytes: &[u8]) {
        let queue = self.queues.entry(id).or_insert_with(|| Queue { samples: VecDeque::new(), last: Instant::now() });

        queue.samples.extend(bytes.as_chunks::<4>().0.iter().map(|sample| f32::from_le_bytes(*sample)));
        queue.last = Instant::now();

        if queue.samples.len() > MAX_QUEUED_SAMPLES {
            let excess = queue.samples.len() - MAX_QUEUED_SAMPLES;
            queue.samples.drain(..excess);
        }

        self.drain();
    }

    pub fn remove(&mut self, id: u32) {
        self.queues.remove(&id);
        self.drain();
    }

    fn drain(&mut self) {
        let now = Instant::now();

        for queue in self.queues.values_mut() {
            if now.duration_since(queue.last) > IDLE {
                queue.samples.clear();
            }
        }

        loop {
            let playing = || self.queues.values().filter(|queue| now.duration_since(queue.last) <= IDLE);

            let Some(fewest) = playing().map(|queue| queue.samples.len()).min() else { return };
            let most = playing().map(|queue| queue.samples.len()).max().unwrap_or(0);

            if fewest < FRAME_SAMPLES && most < MAX_LAG_SAMPLES {
                return;
            }

            self.mixed.fill(0.0);

            for queue in self.queues.values_mut().filter(|queue| now.duration_since(queue.last) <= IDLE) {
                let count = queue.samples.len().min(FRAME_SAMPLES);

                for (mixed, sample) in self.mixed.iter_mut().zip(queue.samples.drain(..count)) {
                    *mixed += sample;
                }
            }

            for (out, mixed) in self.frame.iter_mut().zip(&self.mixed) {
                *out = (mixed.clamp(-1.0, 1.0) * f32::from(i16::MAX)) as i16;
            }

            (self.output)(&self.frame);
        }
    }
}
