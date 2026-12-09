//! Rust port of YinYeng's DSP core (`Source/DSP`), one module at a time.
//! Each module keeps the C++ arithmetic, including its float/double mix, so the
//! C ABI parity CTest can compare bit for bit.

mod jiles_atherton_tape;
mod level_matcher;
mod odd_order_shaper;
mod yang_compressor;

pub use jiles_atherton_tape::{Biquad, JilesAthertonTape, Solver};
pub use level_matcher::LevelMatcher;
pub use odd_order_shaper::OddOrderShaper;
pub use yang_compressor::YangCompressor;
