//! Port of `yinyeng::YangCompressor` (`Source/DSP/YangCompressor.*`): program-dependent
//! gain for the YANG (even) residual. Feedforward RMS detector on x^2 only (so -x gives
//! the same gains), rational opto-cell law with bounded depth, two-stage release.
//! Gain is unity below the knee and never above 1.

// RMS window: a 100 Hz sine leaves well under 0.1 dB of gain ripple.
const DETECTOR_MS: f64 = 6.0;
// Opto-like attack, slower than the sag and grid charge so it shapes the body.
const ATTACK_MS: f64 = 8.0;
const FAST_RELEASE_MS: f64 = 90.0;
// The slow cell charges only under held compression: the program-dependent release.
const SLOW_CHARGE_MS: f64 = 700.0;
const SLOW_RELEASE_MS: f64 = 1600.0;
// Mean square of a -6 dBFS-peak sine, which gets half the depth.
const THRESHOLD_MEAN_SQUARE: f64 = 0.125;
// 1 - 10^(-4/20): bounded 4 dB depth.
const DEPTH: f64 = 0.369_042_655_519_806_75;
// 30 dB above threshold the law is saturated; clamping bounds the hold and keeps x^2 finite.
const DETECTOR_CEILING: f64 = 1000.0 * THRESHOLD_MEAN_SQUARE;
// Below these the gain rounds to exactly 1.0f; flushing keeps states out of denormals.
const MEAN_SQUARE_FLOOR: f64 = 1.0e-15;
const REDUCTION_FLOOR: f64 = 1.0e-9;

fn one_pole_coefficient(sample_rate: f64, time_ms: f64) -> f64 {
    (-1.0 / (sample_rate * time_ms * 0.001)).exp()
}

fn target_reduction(mean_square: f64) -> f64 {
    DEPTH * mean_square / (mean_square + THRESHOLD_MEAN_SQUARE)
}

/// Same fields, order and defaults as the C++ class; `repr(C)` so the C++ host can own it.
#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct YangCompressor {
    pub detector_coefficient: f64,
    pub attack_coefficient: f64,
    pub fast_release_coefficient: f64,
    pub slow_charge_coefficient: f64,
    pub slow_release_coefficient: f64,
    // Double: the slow stages step by ~1e-6 per sample at 384 kHz.
    pub mean_square: f64,
    // Reductions (1 - gain) so release decays toward exact zero.
    pub fast_reduction: f64,
    pub slow_reduction: f64,
}

impl YangCompressor {
    pub fn prepare(&mut self, sample_rate: f64) {
        let rate = if sample_rate.is_finite() && sample_rate > 0.0 {
            sample_rate
        } else {
            48000.0
        };
        self.detector_coefficient = one_pole_coefficient(rate, DETECTOR_MS);
        self.attack_coefficient = one_pole_coefficient(rate, ATTACK_MS);
        self.fast_release_coefficient = one_pole_coefficient(rate, FAST_RELEASE_MS);
        self.slow_charge_coefficient = one_pole_coefficient(rate, SLOW_CHARGE_MS);
        self.slow_release_coefficient = one_pole_coefficient(rate, SLOW_RELEASE_MS);
        self.reset();
    }

    pub fn reset(&mut self) {
        self.mean_square = 0.0;
        self.fast_reduction = 0.0;
        self.slow_reduction = 0.0;
    }

    pub fn copy_state_from(&mut self, other: &Self) {
        self.mean_square = other.mean_square;
        self.fast_reduction = other.fast_reduction;
        self.slow_reduction = other.slow_reduction;
    }

    pub fn current_gain(&self) -> f32 {
        let reduction = if self.fast_reduction > self.slow_reduction {
            self.fast_reduction
        } else {
            self.slow_reduction
        };
        (1.0 - reduction) as f32
    }

    /// Gain to multiply into the even residual this sample.
    pub fn next_gain(&mut self, detector_input: f32) -> f32 {
        let x = f64::from(detector_input);
        // Written so a NaN square takes the ceiling instead of poisoning the state.
        let squared = if x * x < DETECTOR_CEILING {
            x * x
        } else {
            DETECTOR_CEILING
        };
        self.mean_square = self.detector_coefficient * self.mean_square
            + (1.0 - self.detector_coefficient) * squared;
        if self.mean_square < MEAN_SQUARE_FLOOR {
            self.mean_square = 0.0;
        }

        let target = target_reduction(self.mean_square);
        let fast_coefficient = if target > self.fast_reduction {
            self.attack_coefficient
        } else {
            self.fast_release_coefficient
        };
        self.fast_reduction = target + fast_coefficient * (self.fast_reduction - target);
        if self.fast_reduction < REDUCTION_FLOOR {
            self.fast_reduction = 0.0;
        }

        let slow_coefficient = if self.fast_reduction > self.slow_reduction {
            self.slow_charge_coefficient
        } else {
            self.slow_release_coefficient
        };
        self.slow_reduction =
            self.fast_reduction + slow_coefficient * (self.slow_reduction - self.fast_reduction);
        if self.slow_reduction < REDUCTION_FLOOR {
            self.slow_reduction = 0.0;
        }
        self.current_gain()
    }

    pub fn process_block(&mut self, detector_input: &[f32], gains: &mut [f32]) {
        for (gain, &x) in gains.iter_mut().zip(detector_input) {
            *gain = self.next_gain(x);
        }
    }

    /// Settled gain for a steady sine of this peak amplitude (the static curve).
    pub fn static_gain(sine_peak: f32) -> f32 {
        let peak = f64::from(sine_peak);
        if !peak.is_finite() {
            return if peak.is_nan() {
                1.0
            } else {
                (1.0 - DEPTH) as f32
            };
        }
        (1.0 - target_reduction(0.5 * peak * peak)) as f32
    }
}

#[cfg(test)]
mod tests {
    // Ports of the state, bound and curve checks in Tests/YangCompressorTests.cpp; the
    // spectral and timing checks stay in C++, and parity with C++ is the CTest's job.
    use super::*;

    fn prepared(rate: f64) -> YangCompressor {
        let mut c = YangCompressor::default();
        c.prepare(rate);
        c
    }

    fn sine(amplitude: f32, hz: f32, rate: f32, n: usize) -> Vec<f32> {
        (0..n)
            .map(|i| amplitude * (2.0 * std::f32::consts::PI * hz * i as f32 / rate).sin())
            .collect()
    }

    fn run(c: &mut YangCompressor, input: &[f32]) -> Vec<f32> {
        input.iter().map(|&x| c.next_gain(x)).collect()
    }

    #[test]
    fn sign_blind_detector() {
        let x = sine(1.3, 100.0, 48000.0, 48000);
        let negated: Vec<f32> = x.iter().map(|v| -v).collect();
        assert_eq!(
            run(&mut prepared(48000.0), &x),
            run(&mut prepared(48000.0), &negated)
        );
    }

    #[test]
    fn silence_is_exact_and_decays_to_fresh_state() {
        let mut c = prepared(48000.0);
        for _ in 0..4800 {
            assert_eq!(c.next_gain(0.0), 1.0);
        }
        run(&mut c, &sine(2.0, 100.0, 48000.0, 96000));
        let unity_at = (0..48000 * 40).find(|_| c.next_gain(0.0) == 1.0 && c.slow_reduction == 0.0);
        assert!(
            unity_at.is_some_and(|i| i < 48000 * 33),
            "no exact unity within 33 s: {unity_at:?}"
        );
        let probe = sine(0.7, 300.0, 48000.0, 4800);
        assert_eq!(run(&mut c, &probe), run(&mut prepared(48000.0), &probe));
    }

    #[test]
    fn finite_and_bounded() {
        let floor = (1.0 - DEPTH) as f32;
        let mut c = prepared(96000.0);
        for x in [f32::NAN, f32::INFINITY, -3.0e38, 1.0e-30, 0.0, 50.0] {
            for _ in 0..9600 {
                let g = c.next_gain(x);
                assert!(g.is_finite() && g <= 1.0 && g >= floor, "{x}: {g}");
            }
        }
    }

    #[test]
    fn long_dc_settles_on_the_static_curve() {
        for dc in [0.1f32, 0.5, 1.0, 4.0] {
            let mut c = prepared(48000.0);
            let mut settled = 0.0;
            for _ in 0..48000 * 30 {
                settled = c.next_gain(dc);
            }
            assert_eq!(c.next_gain(dc), settled);
            // DC of level a has the mean square of a sine of peak a * sqrt(2).
            let expected = YangCompressor::static_gain(dc * std::f32::consts::SQRT_2);
            assert!(
                (settled - expected).abs() < 1.0e-5,
                "{dc}: {settled} vs {expected}"
            );
        }
    }

    #[test]
    fn static_curve_is_monotone_and_bounded() {
        let mut previous = 1.0f32;
        for db in -40..=30 {
            let g = YangCompressor::static_gain(10f32.powf(db as f32 / 20.0));
            assert!(g <= previous && g >= (1.0 - DEPTH) as f32);
            previous = g;
        }
        assert!(YangCompressor::static_gain(0.01) > 0.99);
    }

    #[test]
    fn blocks_reset_and_copy_are_bit_identical() {
        let x = sine(1.5, 97.0, 48000.0, 30000);
        let mut c = prepared(48000.0);
        let expected = run(&mut c, &x);
        c.reset();
        let mut out = vec![0.0; x.len()];
        let mut pos = 0;
        for n in [1usize, 16, 4096, 7, 333, 0, 2048].iter().cycle() {
            if pos == x.len() {
                break;
            }
            let end = (pos + n).min(x.len());
            c.process_block(&x[pos..end], &mut out[pos..end]);
            pos = end;
        }
        assert_eq!(out, expected);

        let mut source = prepared(48000.0);
        run(&mut source, &x[..10000]);
        let mut copy = prepared(48000.0);
        copy.copy_state_from(&source);
        assert_eq!(run(&mut copy, &x[10000..]), run(&mut source, &x[10000..]));
    }
}
