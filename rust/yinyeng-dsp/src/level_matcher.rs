//! Port of `yinyeng::LevelMatcher` (`Source/DSP/LevelMatcher.*`): bounded,
//! program-dependent gain compensation from slow dry/wet energy analysis.

// 400 ms analysis window, slower than the engine's envelopes.
const ANALYSIS_TIME_MS: f32 = 400.0;
// Slower than the analysis window so the correction glides instead of pumping.
const GAIN_TIME_MS: f32 = 500.0;
const MIN_GAIN: f32 = 0.25; // -12 dB
const MAX_GAIN: f32 = 4.0; // +12 dB
// The sqrt and divide run once per 40 us; longer holds lag level changes audibly.
const TARGET_HOLD_SECONDS: f64 = 40.0e-6;
const SILENCE_ENERGY_THRESHOLD: f32 = 1.0e-7;

fn one_pole_coefficient(sample_rate: f64, time_ms: f32) -> f32 {
    let time_seconds = f64::from(time_ms.max(0.001)) * 0.001;
    (-1.0 / (sample_rate * time_seconds)).exp() as f32
}

/// Same fields, order and defaults as the C++ class; `repr(C)` so the C++ host
/// can own the memory through the FFI crate.
#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct LevelMatcher {
    // Double so every finite float sample's square stays representable.
    pub dry_energy: f64,
    pub wet_energy: f64,
    // Double because at high oversampled rates the per-sample step rounds away in float.
    pub gain: f64,
    pub held_target: f32,
    pub target_hold: i32,
    pub target_hold_samples: i32,
    pub analysis_coefficient: f32,
    pub gain_coefficient: f32,
    pub sample_rate: f64,
}

impl Default for LevelMatcher {
    fn default() -> Self {
        Self {
            dry_energy: 1.0e-9,
            wet_energy: 1.0e-9,
            gain: 1.0,
            held_target: 1.0,
            target_hold: 0,
            target_hold_samples: 1,
            analysis_coefficient: 0.0,
            gain_coefficient: 0.0,
            sample_rate: 48000.0,
        }
    }
}

impl LevelMatcher {
    pub fn prepare(&mut self, sample_rate: f64) {
        self.sample_rate = if sample_rate.is_finite() && sample_rate > 0.0 {
            sample_rate
        } else {
            48000.0
        };
        self.analysis_coefficient = one_pole_coefficient(self.sample_rate, ANALYSIS_TIME_MS);
        self.gain_coefficient = one_pole_coefficient(self.sample_rate, GAIN_TIME_MS);
        // lround then static_cast<int>: both round half away from zero and saturate alike for real rates.
        self.target_hold_samples = 1.max((self.sample_rate * TARGET_HOLD_SECONDS).round() as i32);
        self.reset();
    }

    pub fn reset(&mut self) {
        self.dry_energy = 1.0e-9;
        self.wet_energy = 1.0e-9;
        self.gain = 1.0;
        self.held_target = 1.0;
        self.target_hold = 0;
    }

    /// Feeds already-combined dry/wet channel powers; non-finite or negative input is ignored.
    pub fn observe_energy(&mut self, dry_squared: f64, wet_squared: f64) {
        if !dry_squared.is_finite()
            || !wet_squared.is_finite()
            || dry_squared < 0.0
            || wet_squared < 0.0
        {
            return;
        }
        // C++ forms (1.0f - coefficient) in float before widening.
        let keep = f64::from(self.analysis_coefficient);
        let take = f64::from(1.0f32 - self.analysis_coefficient);
        self.dry_energy = keep * self.dry_energy + take * dry_squared;
        self.wet_energy = keep * self.wet_energy + take * wet_squared;
    }

    /// Gain for the wet path this sample; disabled relaxes smoothly toward unity.
    pub fn process_gain(&mut self, enabled: bool) -> f32 {
        self.target_hold -= 1;
        if self.target_hold <= 0 {
            self.target_hold = self.target_hold_samples;
            self.held_target = 1.0;
            let threshold = f64::from(SILENCE_ENERGY_THRESHOLD);
            if enabled && !(self.dry_energy < threshold && self.wet_energy < threshold) {
                let ratio = self.dry_energy / self.wet_energy.max(1.0e-12);
                let raw_target = ratio.max(0.0).sqrt();
                self.held_target = if raw_target.is_finite() {
                    raw_target.clamp(f64::from(MIN_GAIN), f64::from(MAX_GAIN)) as f32
                } else {
                    1.0
                };
            }
        }

        // C++ multiplies (1.0f - coefficient) * heldTarget in float, then widens for the sum.
        let step = f64::from((1.0f32 - self.gain_coefficient) * self.held_target);
        self.gain = f64::from(self.gain_coefficient) * self.gain + step;
        if !self.gain.is_finite() {
            self.gain = 1.0;
        }
        self.gain = self.gain.clamp(f64::from(MIN_GAIN), f64::from(MAX_GAIN));
        self.gain as f32
    }

    pub fn current_gain(&self) -> f32 {
        self.gain as f32
    }

    pub fn compensation_db(&self) -> f32 {
        20.0 * self.current_gain().max(1.0e-6).log10()
    }

    /// Copies the running state but keeps this instance's rate-derived coefficients.
    pub fn copy_state_from(&mut self, other: &Self) {
        self.dry_energy = other.dry_energy;
        self.wet_energy = other.wet_energy;
        self.gain = other.gain;
        self.held_target = other.held_target;
        self.target_hold = other.target_hold;
    }
}

#[cfg(test)]
mod tests {
    // Ports of Tests/LevelMatcherTests.cpp; bit parity with C++ is the CTest's job.
    use super::*;

    fn observe(m: &mut LevelMatcher, dry: f32, wet: f32) {
        if !dry.is_finite() || !wet.is_finite() {
            return;
        }
        let (d, w) = (f64::from(dry), f64::from(wet));
        m.observe_energy(d * d, w * w);
    }

    fn prepared(rate: f64) -> LevelMatcher {
        let mut m = LevelMatcher::default();
        m.prepare(rate);
        m
    }

    fn sine_run(m: &mut LevelMatcher, samples: i32) {
        for i in 0..samples {
            let phase = i as f32 * 0.1;
            observe(m, 0.2 * phase.sin(), 0.4 * phase.sin());
            m.process_gain(true);
        }
    }

    #[test]
    fn converges_to_fair_comparison() {
        let mut m = prepared(48000.0);
        sine_run(&mut m, 48000 * 3);
        assert!((m.current_gain() - 0.5).abs() < 0.06);
        assert!((0.25..=4.0).contains(&m.current_gain()));
    }

    #[test]
    fn does_not_pump_on_transients() {
        let mut m = prepared(48000.0);
        let mut previous = m.current_gain();
        for i in 0..48000 {
            let x = if i % 4800 == 0 { 0.9 } else { 0.0 };
            observe(&mut m, x, x);
            let gain = m.process_gain(true);
            assert!((gain - previous).abs() < 0.0005);
            previous = gain;
        }
    }

    #[test]
    fn silence_gives_finite_unity_gain() {
        let mut m = prepared(48000.0);
        for _ in 0..48000 {
            observe(&mut m, 0.0, 0.0);
            assert!(m.process_gain(true).is_finite());
        }
        assert!((m.current_gain() - 1.0).abs() < 0.05);
    }

    #[test]
    fn recovers_after_large_finite_sample() {
        let mut m = prepared(48000.0);
        observe(&mut m, 1.0e20, 2.0e20);
        m.process_gain(true);
        sine_run(&mut m, 48000 * 3);
        assert!(m.current_gain().is_finite());
        assert!((m.current_gain() - 0.5).abs() < 0.06);
    }

    #[test]
    fn gain_reaches_target_at_every_rate() {
        for rate in [48000.0, 192000.0, 384000.0] {
            for (dry, wet, target) in [(0.2f32, 0.4f32, 0.5f32), (0.4, 0.2, 2.0)] {
                let mut m = prepared(rate);
                for _ in 0..(rate * 10.0) as i32 {
                    observe(&mut m, dry, wet);
                    m.process_gain(true);
                }
                assert!((m.current_gain() - target).abs() < 1.0e-4);
            }
        }
    }

    #[test]
    fn disabled_relaxes_to_unity_and_bad_input_is_ignored() {
        let mut m = prepared(48000.0);
        sine_run(&mut m, 48000);
        let before = m;
        m.observe_energy(f64::NAN, 1.0);
        m.observe_energy(1.0, -1.0);
        assert_eq!(m.dry_energy, before.dry_energy);
        for _ in 0..48000 * 5 {
            m.process_gain(false);
        }
        assert!((m.current_gain() - 1.0).abs() < 1.0e-3);
        assert!(m.compensation_db().abs() < 0.01);
    }

    #[test]
    fn bad_rate_falls_back_and_copy_keeps_coefficients() {
        let a = prepared(-1.0);
        assert_eq!(a.sample_rate, 48000.0);
        assert_eq!(a.target_hold_samples, 2); // lround(48000 * 40e-6) = lround(1.92)
        let mut b = prepared(96000.0);
        let mut src = prepared(48000.0);
        sine_run(&mut src, 4800);
        b.copy_state_from(&src);
        assert_eq!(b.gain, src.gain);
        assert_eq!(b.sample_rate, 96000.0);
        assert_ne!(b.gain_coefficient, src.gain_coefficient);
    }
}
