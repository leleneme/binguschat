// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

use std::sync::Once;

use log::{LevelFilter, Log, Metadata, Record};

const LEVEL_VARIABLE: &str = "BINGUSCHAT_VOICE_LOG";

struct StderrLog;

impl Log for StderrLog {
    fn enabled(&self, metadata: &Metadata) -> bool {
        metadata.level() <= log::max_level()
    }

    fn log(&self, record: &Record) {
        if self.enabled(record.metadata()) {
            eprintln!("{} {}: {}", record.level().as_str().to_lowercase(), record.target(), record.args());
        }
    }

    fn flush(&self) {}
}

/// Writes what the engine, LiveKit and libwebrtc log to stderr, from warnings up unless
/// BINGUSCHAT_VOICE_LOG names another level (error, warn, info, debug, trace or off).
pub fn install() {
    static INSTALL: Once = Once::new();

    INSTALL.call_once(|| {
        let level = std::env::var(LEVEL_VARIABLE).ok().and_then(|value| value.trim().parse().ok()).unwrap_or(LevelFilter::Warn);

        if log::set_logger(&StderrLog).is_ok() {
            log::set_max_level(level);
        }
    });
}
