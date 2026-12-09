//! Rust port of YinYeng's DSP core (`Source/DSP`), one module at a time.
//! Each module keeps the C++ arithmetic, including its float/double mix, so the
//! C ABI parity CTest can compare bit for bit.

mod level_matcher;

pub use level_matcher::LevelMatcher;
