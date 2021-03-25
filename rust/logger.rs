// Copyright 2021, The Android Open Source Project
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

//! Provides a universal logger interface that allows logging both on-device (using android_logger)
//! and on-host (using env_logger).

extern crate log;

use std::ffi::CString;
use std::fmt;
use std::sync::atomic::{AtomicBool, Ordering};

static LOGGER_INITIALIZED: AtomicBool = AtomicBool::new(false);

pub(crate) type FormatFn =
    Box<dyn Fn(&mut dyn fmt::Write, &log::Record) -> fmt::Result + Sync + Send>;

/// Logger configuration, opportunistically mapped to configuration parameters for android_logger
/// or env_logger where available.
#[derive(Default)]
pub struct Config {
    log_level: Option<log::Level>,
    #[allow(dead_code)] // Field is only used on device, and ignored on host.
    filter: Option<env_logger::filter::Filter>,
    #[allow(dead_code)] // Field is only used on device, and ignored on host.
    tag: Option<CString>,
    #[allow(dead_code)] // Field is only used on device, and ignored on host.
    custom_format: Option<FormatFn>,
}

/// Based on android_logger::Config
impl Config {
    /// Change the minimum log level.
    ///
    /// All values above the set level are logged. For example, if
    /// `Warn` is set, the `Error` is logged too, but `Info` isn't.
    pub fn with_min_level(mut self, level: log::Level) -> Self {
        self.log_level = Some(level);
        self
    }

    /// Set a filter. Only used on device
    pub fn with_filter(mut self, filter: env_logger::filter::Filter) -> Self {
        self.filter = Some(filter);
        self
    }

    /// Set a log tag. Only used on device.
    pub fn with_tag<S: Into<Vec<u8>>>(mut self, tag: S) -> Self {
        self.tag = Some(CString::new(tag).expect("Can't convert tag to CString"));
        self
    }

    /// Set the format function for formatting the log output. Only used on device.
    /// ```
    /// # use universal_logger::Config;
    /// universal_logger::init(
    ///     Config::default()
    ///         .with_min_level(log::Level::Trace)
    ///         .format(|f, record| write!(f, "my_app: {}", record.args()))
    /// )
    /// ```
    pub fn format<F>(mut self, format: F) -> Self
    where
        F: Fn(&mut dyn fmt::Write, &log::Record) -> fmt::Result + Sync + Send + 'static,
    {
        self.custom_format = Some(Box::new(format));
        self
    }
}

/// Initializes logging on host. Ignores subsequent calls if logging is already initialized.
#[cfg(not(target_os = "android"))]
pub fn init(config: Config) {
    // Return immediately if the logger is already initialized.
    if LOGGER_INITIALIZED.fetch_or(true, Ordering::SeqCst) {
        return;
    }

    let mut builder = env_logger::Builder::new();
    if let Some(log_level) = config.log_level {
        builder.filter_level(log_level.to_level_filter());
    }

    builder.parse_default_env().init()
}

/// Initializes logging on device. Ignores subsequent calls if logging is already initialized.
#[cfg(target_os = "android")]
pub fn init(config: Config) {
    extern crate android_logger;

    // Return immediately if the logger is already initialized.
    if LOGGER_INITIALIZED.fetch_or(true, Ordering::SeqCst) {
        return;
    }

    // We do not have access to the private variables in android_logger::Config, so we have to use
    // the builder instead.
    let mut builder = android_logger::Config::default();
    if let Some(log_level) = config.log_level {
        builder = builder.with_min_level(log_level);
    }
    if let Some(filter) = config.filter {
        builder = builder.with_filter(filter);
    }
    if let Some(tag) = config.tag {
        builder = builder.with_tag(tag);
    }
    if let Some(custom_format) = config.custom_format {
        builder = builder.format(custom_format);
    }

    android_logger::init_once(builder)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::env;

    #[test]
    fn default_init() {
        env::remove_var("RUST_LOG");
        init(Default::default());

        if cfg!(target_os = "android") {
            // android_logger has default log level "off"
            assert_eq!(log::max_level(), log::LevelFilter::Off);
        } else {
            // env_logger has default log level "error"
            assert_eq!(log::max_level(), log::LevelFilter::Error);
        }
    }

    #[test]
    fn env_log_level() {
        env::set_var("RUST_LOG", "debug");
        init(Default::default());

        if cfg!(target_os = "android") {
            // android_logger does not read from environment variables
            assert_eq!(log::max_level(), log::LevelFilter::Off);
        } else {
            // env_logger reads its log level from the "RUST_LOG" environment variable
            assert_eq!(log::max_level(), log::LevelFilter::Debug);
        }
    }

    #[test]
    fn config_log_level() {
        init(
            Config::default()
                .with_min_level(log::Level::Trace));
        // Setting the level through the Config struct should impact both host and device
        assert_eq!(log::max_level(), log::LevelFilter::Trace);
    }
}
