// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

//! The microphone's last processing step, in the vendored webrtc-sys: RNNoise and the gate.

pub const MIN_THRESHOLD_DB: f32 = -100.0;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Suppression {
    Off,
    Low,
    High,
}

impl Suppression {
    pub fn from_c(value: i32) -> Option<Self> {
        match value {
            0 => Some(Self::Off),
            1 => Some(Self::Low),
            2 => Some(Self::High),
            _ => None,
        }
    }
}

unsafe extern "C" {
    fn binguschat_capture_set_suppression(level: i32);
    fn binguschat_capture_set_gate(automatic: bool, threshold_db: f32);
    fn binguschat_capture_set_echo_cancellation(enabled: bool);
    fn binguschat_capture_take_level(peak_db: *mut f32, open: *mut bool) -> u32;
}

pub fn set_suppression(suppression: Suppression) {
    let level = match suppression {
        Suppression::Off => 0,
        Suppression::Low => 1,
        Suppression::High => 2,
    };

    unsafe { binguschat_capture_set_suppression(level) };
}

pub fn set_gate(automatic: bool, threshold_db: f32) {
    let threshold_db = if threshold_db.is_nan() { MIN_THRESHOLD_DB } else { threshold_db.clamp(MIN_THRESHOLD_DB, 0.0) };
    unsafe { binguschat_capture_set_gate(automatic, threshold_db) };
}

/// Off while the microphone is played back locally; a call that starts sending turns it on again.
pub fn set_echo_cancellation(enabled: bool) {
    unsafe { binguschat_capture_set_echo_cancellation(enabled) };
}

/// The loudest level since the last call in dBFS, and whether the gate let anything through; None
/// when no microphone audio was processed meanwhile.
pub fn take_level() -> Option<(f32, bool)> {
    let mut peak_db = MIN_THRESHOLD_DB;
    let mut open = false;
    let frames = unsafe { binguschat_capture_take_level(&mut peak_db, &mut open) };

    (frames > 0).then_some((peak_db, open))
}
