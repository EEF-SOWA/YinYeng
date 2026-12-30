//! Port of `yinyeng::JilesAthertonTape` (`Source/DSP/JilesAthertonTape.*`): one branch of
//! Jiles-Atherton hysteresis tape after Chowdhury (DAFx-19). Pre-emphasis, record HF loss,
//! JA magnetisation (ADAA-1 on its reversible part), exact inverses, head bump and a
//! minimum-phase gap loss. Allocation-free with bounded per-sample work.

use std::f64::consts::PI;
use std::sync::LazyLock;

// Normalised JA units (Ms = a = 1). c = 0.95 keeps quiet signals out of the pinning dead zone.
const REVERSIBILITY: f64 = 0.95;
// Pinning k sets the loop width.
const PINNING: f64 = 0.5;
const INVERSE_PINNING: f64 = 1.0 / PINNING;
const SMALL_SIGNAL_SLOPE: f64 = REVERSIBILITY / 3.0;
// Saturated output at unity small-signal gain, near the 0.8 ceiling of the tanh it replaces.
const SATURATED_OUTPUT: f64 = 0.85;
const OUTPUT_SCALE: f64 = SATURATED_OUTPUT;
const DRIVE: f64 = 1.0 / (SATURATED_OUTPUT * SMALL_SIGNAL_SLOPE);
// Field steps beyond these spans split into substeps; both solvers cap at 8 evaluations.
const RK2_STEP_SPAN: f64 = 1.0 * PINNING;
const RK4_STEP_SPAN: f64 = 2.0 * PINNING;
const RK2_MAX_SUBSTEPS: i32 = 4;
const RK4_MAX_SUBSTEPS: i32 = 2;
const EMPHASIS_ZERO_HZ: f64 = 3183.1;
const EMPHASIS_GAIN: f64 = 2.5;
const RECORD_LOSS_POLE_HZ: f64 = 9000.0;
const RECORD_LOSS_ZERO_HZ: f64 = 36000.0;
const HEAD_BUMP_HZ: f64 = 60.0;
const HEAD_BUMP_Q: f64 = 1.0;
const HEAD_BUMP_DB: f64 = 1.2;
const GAP_LOSS_POLE_HZ: f64 = 28000.0;
const GAP_LOSS_ZERO_HZ: f64 = 42000.0;
// Leaky inverse of the ADAA droop; r = 0.5 bounds its Nyquist lift.
const DROOP_POLE: f64 = 0.5;
// Below this field step the ADAA quotient is mostly rounding; the trapezoid mean replaces it.
const ADAA_MIN_STEP: f64 = 1.0e-4;
const MAX_CORNER_FRACTION: f64 = 0.45;
const LEAK_MS: f64 = 200.0;
const SILENCE_FLOOR: f64 = 1.0e-6;
const SILENCE_HOLD_MS: f64 = 5.0;
const DEMAG_MS: f64 = 1.0;
const SILENCE_FLUSH: f64 = 1.0e-6;
const TINY_STATE: f64 = 1.0e-20;

const LANGEVIN_TABLE_SIZE: usize = 1024;
const LANGEVIN_TABLE_MAX: f64 = 16.0;
const LANGEVIN_TABLE_STEP: f64 = LANGEVIN_TABLE_MAX / LANGEVIN_TABLE_SIZE as f64;

// std::min / std::max semantics (first argument on ties and signed zeros), not IEEE minNum/maxNum.
fn cpp_min(a: f64, b: f64) -> f64 {
    if b < a { b } else { a }
}
fn cpp_max(a: f64, b: f64) -> f64 {
    if a < b { b } else { a }
}
fn cpp_clamp(v: f64, lo: f64, hi: f64) -> f64 {
    if v < lo {
        lo
    } else if hi < v {
        hi
    } else {
        v
    }
}

fn flush_tiny(value: f64) -> f64 {
    if value.abs() < TINY_STATE { 0.0 } else { value }
}

#[derive(Clone, Copy)]
struct LangevinNode {
    antiderivative: f64,
    value: f64,
    slope: f64,
}

// Langevin L(q) = coth q - 1/q, F = ln(sinh q / q) and L' on a Hermite table.
// Built on first construction (forced in `Default`), never on the audio thread.
static LANGEVIN_TABLE: LazyLock<[LangevinNode; LANGEVIN_TABLE_SIZE + 1]> = LazyLock::new(|| {
    let mut nodes = [LangevinNode {
        antiderivative: 0.0,
        value: 0.0,
        slope: 0.0,
    }; LANGEVIN_TABLE_SIZE + 1];
    for (index, node) in nodes.iter_mut().enumerate() {
        let q = LANGEVIN_TABLE_STEP * index as f64;
        if q < 0.05 {
            // coth q - 1/q cancels here; the series is exact to ~1e-15.
            let q2 = q * q;
            node.antiderivative =
                q2 * (1.0 / 6.0 - q2 * (1.0 / 180.0 - q2 * (1.0 / 2835.0 - q2 / 37800.0)));
            node.value = q * (1.0 / 3.0 - q2 * (1.0 / 45.0 - q2 * (2.0 / 945.0 - q2 / 4725.0)));
            node.slope = 1.0 / 3.0 - q2 * (1.0 / 15.0 - q2 * (2.0 / 189.0 - q2 / 675.0));
            continue;
        }
        let coth = 1.0 / q.tanh();
        node.antiderivative = (q.sinh() / q).ln();
        node.value = coth - 1.0 / q;
        node.slope = 1.0 / (q * q) - (coth * coth - 1.0);
    }
    nodes
});

/// Evaluated on |q| so L stays exactly odd and F exactly even. Returns (L, F).
fn langevin(q: f64) -> (f64, f64) {
    let magnitude = q.abs();
    if magnitude.is_nan() || magnitude >= LANGEVIN_TABLE_MAX {
        // Past the table coth q is 1 to double precision.
        return (
            (1.0 - 1.0 / magnitude).copysign(q),
            magnitude - (2.0 * magnitude).ln(),
        );
    }
    let position = magnitude / LANGEVIN_TABLE_STEP;
    let index = position as usize;
    let t = position - index as f64;
    // INFALLIBLE: magnitude < 16 keeps index <= 1023, so index + 1 is in the 1025-node table.
    let (lower, upper) = (LANGEVIN_TABLE[index], LANGEVIN_TABLE[index + 1]);
    let u = 1.0 - t;
    let h00 = (1.0 + 2.0 * t) * u * u;
    let h10 = t * u * u * LANGEVIN_TABLE_STEP;
    let h01 = t * t * (3.0 - 2.0 * t);
    let h11 = -t * t * u * LANGEVIN_TABLE_STEP;
    let value =
        (h00 * lower.value + h10 * lower.slope + h01 * upper.value + h11 * upper.slope).copysign(q);
    let antiderivative = h00 * lower.antiderivative
        + h10 * lower.value
        + h01 * upper.antiderivative
        + h11 * upper.value;
    (value, antiderivative)
}

fn corner_tan(hz: f64, sample_rate: f64) -> f64 {
    (PI * cpp_min(hz, MAX_CORNER_FRACTION * sample_rate) / sample_rate).tan()
}

fn per_sample_decay(ms: f64, sample_rate: f64) -> f64 {
    (-1000.0 / (ms * sample_rate)).exp()
}

// Mi relaxes toward (1 - c) L(H) at rate 1/k, only in the direction the field moves.
fn irreversible_slope(directed: f64, value: f64, target_scale: f64) -> f64 {
    cpp_max(target_scale * value - directed, 0.0)
}

/// Advances Mi along the field ramp from `previous_field` (L = `previous_value`) to `field` (L = `value`).
fn magnetise(
    irreversible: f64,
    previous_field: f64,
    previous_value: f64,
    field: f64,
    value: f64,
    rk4: bool,
) -> f64 {
    let step = field - previous_field;
    if step == 0.0 {
        return irreversible;
    }
    let direction = if step > 0.0 { 1.0 } else { -1.0 };
    let inverse_span = if rk4 {
        1.0 / RK4_STEP_SPAN
    } else {
        1.0 / RK2_STEP_SPAN
    };
    let max_substeps = if rk4 {
        RK4_MAX_SUBSTEPS
    } else {
        RK2_MAX_SUBSTEPS
    };
    let count = 1 + cpp_min(step.abs() * inverse_span, f64::from(max_substeps - 1)) as i32;
    let h = if count == 1 {
        step
    } else {
        step / f64::from(count)
    };
    let length = h.abs() * INVERSE_PINNING;
    let target_scale = direction * (1.0 - REVERSIBILITY);
    let mut u = direction * irreversible;
    // One Heun step is the common case on programme material.
    if count == 1 && !rk4 {
        let k1 = irreversible_slope(u, previous_value, target_scale);
        let k2 = irreversible_slope(u + length * k1, value, target_scale);
        return direction
            * cpp_clamp(
                u + 0.5 * length * (k1 + k2),
                REVERSIBILITY - 1.0,
                1.0 - REVERSIBILITY,
            );
    }
    let mut start_value = previous_value;
    for index in 0..count {
        let start = previous_field + h * f64::from(index);
        let end_value = if index + 1 < count {
            langevin(start + h).0
        } else {
            value
        };
        if rk4 {
            let mid_value = langevin(start + 0.5 * h).0;
            let k1 = irreversible_slope(u, start_value, target_scale);
            let k2 = irreversible_slope(u + 0.5 * length * k1, mid_value, target_scale);
            let k3 = irreversible_slope(u + 0.5 * length * k2, mid_value, target_scale);
            let k4 = irreversible_slope(u + length * k3, end_value, target_scale);
            u += length * (k1 + 2.0 * k2 + 2.0 * k3 + k4) / 6.0;
        } else {
            // Heun keeps the irreversible kick when the predictor overshoots.
            let k1 = irreversible_slope(u, start_value, target_scale);
            let k2 = irreversible_slope(u + length * k1, end_value, target_scale);
            u += 0.5 * length * (k1 + k2);
        }
        u = cpp_clamp(u, REVERSIBILITY - 1.0, 1.0 - REVERSIBILITY);
        start_value = end_value;
    }
    direction * u
}

/// Same fields as the C++ `Biquad`.
#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Biquad {
    pub b0: f64,
    pub b1: f64,
    pub b2: f64,
    pub a1: f64,
    pub a2: f64,
    pub s1: f64,
    pub s2: f64,
}

impl Default for Biquad {
    fn default() -> Self {
        Self {
            b0: 1.0,
            b1: 0.0,
            b2: 0.0,
            a1: 0.0,
            a2: 0.0,
            s1: 0.0,
            s2: 0.0,
        }
    }
}

impl Biquad {
    fn process(&mut self, input: f64) -> f64 {
        let output = self.b0 * input + self.s1;
        self.s1 = self.b1 * input - self.a1 * output + self.s2;
        self.s2 = self.b2 * input - self.a2 * output;
        output
    }

    // For sections with b2 = a2 = 0, whose s2 stays zero.
    fn process_first_order(&mut self, input: f64) -> f64 {
        let output = self.b0 * input + self.s1;
        self.s1 = self.b1 * input - self.a1 * output;
        output
    }

    fn flush(&mut self) {
        self.s1 = flush_tiny(self.s1);
        self.s2 = flush_tiny(self.s2);
    }

    fn clear(&mut self) {
        self.s1 = 0.0;
        self.s2 = 0.0;
    }

    // First-order shelf (zero at zero_hz, pole at pole_hz) by the prewarped bilinear transform.
    fn first_order_shelf(zero_hz: f64, pole_hz: f64, sample_rate: f64) -> Self {
        let zero = 1.0 / corner_tan(zero_hz, sample_rate);
        let pole = 1.0 / corner_tan(pole_hz, sample_rate);
        let norm = 1.0 / (pole + 1.0);
        Self {
            b0: (zero + 1.0) * norm,
            b1: (1.0 - zero) * norm,
            a1: (1.0 - pole) * norm,
            ..Self::default()
        }
    }

    // Minimum-phase shelf: swapping zero and pole gives the exact stable inverse.
    fn inverse_of(shelf: &Self) -> Self {
        Self {
            b0: 1.0 / shelf.b0,
            b1: shelf.a1 / shelf.b0,
            a1: shelf.b1 / shelf.b0,
            ..Self::default()
        }
    }
}

#[repr(i32)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Solver {
    #[default]
    Rk2 = 0,
    Rk4 = 1,
}

/// Same fields, order and defaults as the C++ class; `repr(C)` so the C++ host can own it.
#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct JilesAthertonTape {
    // Stored as i32 rather than Solver so C callers passing an unvalidated int32_t cannot trigger enum UB.
    pub solver: i32,
    pub pre_emphasis: Biquad,
    pub de_emphasis: Biquad,
    pub record_loss: Biquad,
    pub record_inverse: Biquad,
    pub head_bump: Biquad,
    pub gap_loss: Biquad,
    pub droop_compensation: Biquad,
    pub irreversible: f64,
    pub previous_field: f64,
    // Langevin L and F at previous_field, shared with the next sample's ADAA and first RK stage.
    pub previous_value: f64,
    pub previous_antiderivative: f64,
    pub leak_coefficient: f64,
    pub demag_coefficient: f64,
    pub silence_hold_samples: usize,
    pub quiet_samples: usize,
    pub fresh: bool,
}

impl Default for JilesAthertonTape {
    fn default() -> Self {
        // C++ builds the table at load time; building it at construction keeps it off the audio thread.
        LazyLock::force(&LANGEVIN_TABLE);
        Self {
            solver: Solver::Rk2 as i32,
            pre_emphasis: Biquad::default(),
            de_emphasis: Biquad::default(),
            record_loss: Biquad::default(),
            record_inverse: Biquad::default(),
            head_bump: Biquad::default(),
            gap_loss: Biquad::default(),
            droop_compensation: Biquad::default(),
            irreversible: 0.0,
            previous_field: 0.0,
            previous_value: 0.0,
            previous_antiderivative: 0.0,
            leak_coefficient: 1.0,
            demag_coefficient: 1.0,
            silence_hold_samples: 0,
            quiet_samples: 0,
            fresh: true,
        }
    }
}

impl JilesAthertonTape {
    pub fn prepare(&mut self, sample_rate: f64) {
        let sample_rate = if sample_rate.is_finite() && sample_rate > 0.0 {
            sample_rate
        } else {
            48000.0
        };
        self.pre_emphasis = Biquad::first_order_shelf(
            EMPHASIS_ZERO_HZ,
            EMPHASIS_GAIN * EMPHASIS_ZERO_HZ,
            sample_rate,
        );
        self.de_emphasis = Biquad::inverse_of(&self.pre_emphasis);
        self.record_loss =
            Biquad::first_order_shelf(RECORD_LOSS_ZERO_HZ, RECORD_LOSS_POLE_HZ, sample_rate);
        self.record_inverse = Biquad::inverse_of(&self.record_loss);
        // The drive and output scale ride in the record-loss pair's numerators.
        self.record_loss.b0 *= DRIVE;
        self.record_loss.b1 *= DRIVE;
        self.record_inverse.b0 *= OUTPUT_SCALE;
        self.record_inverse.b1 *= OUTPUT_SCALE;
        self.gap_loss = Biquad::first_order_shelf(GAP_LOSS_ZERO_HZ, GAP_LOSS_POLE_HZ, sample_rate);

        let omega = 2.0 * PI * HEAD_BUMP_HZ / sample_rate;
        let gain = 10.0f64.powf(HEAD_BUMP_DB / 40.0);
        let alpha = omega.sin() / (2.0 * HEAD_BUMP_Q);
        let a0 = 1.0 + alpha / gain;
        let b1 = -2.0 * omega.cos() / a0;
        self.head_bump = Biquad {
            b0: (1.0 + alpha * gain) / a0,
            b1,
            b2: (1.0 - alpha * gain) / a0,
            a1: b1,
            a2: (1.0 - alpha / gain) / a0,
            ..Biquad::default()
        };
        self.droop_compensation = Biquad {
            b0: 1.0 + DROOP_POLE,
            a1: DROOP_POLE,
            ..Biquad::default()
        };

        self.leak_coefficient = per_sample_decay(LEAK_MS, sample_rate);
        self.demag_coefficient = per_sample_decay(DEMAG_MS, sample_rate);
        self.silence_hold_samples = (SILENCE_HOLD_MS * 0.001 * sample_rate) as usize;
        self.reset();
    }

    pub fn reset(&mut self) {
        for section in self.sections() {
            section.clear();
        }
        self.irreversible = 0.0;
        self.previous_field = 0.0;
        self.previous_value = 0.0;
        self.previous_antiderivative = 0.0;
        self.quiet_samples = 0;
        self.fresh = true;
    }

    pub fn set_solver(&mut self, solver: Solver) {
        self.solver = solver as i32;
    }

    /// The magnetisation is rate-independent, so a quality-path takeover carries it over.
    pub fn copy_state_from(&mut self, other: &Self) {
        self.irreversible = other.irreversible;
        self.fresh = other.fresh && self.fresh;
    }

    pub fn irreversible_magnetisation(&self) -> f64 {
        self.irreversible
    }

    /// `amount` (0..1) blends input to taped; amount <= 0 (or NaN) returns input bit-exact
    /// and drops the magnetic state.
    pub fn process(&mut self, input: f32, amount: f32) -> f32 {
        if !amount.is_finite() || amount <= 0.0 {
            if !self.fresh {
                self.reset();
            }
            return input;
        }
        self.process_taped(input, amount.min(1.0))
    }

    pub fn process_block(&mut self, samples: &mut [f32], amount: f32) {
        if !amount.is_finite() || amount <= 0.0 {
            if !self.fresh {
                self.reset();
            }
            return;
        }
        let amount = amount.min(1.0);
        for sample in samples {
            *sample = self.process_taped(*sample, amount);
        }
    }

    fn sections(&mut self) -> [&mut Biquad; 7] {
        [
            &mut self.pre_emphasis,
            &mut self.de_emphasis,
            &mut self.head_bump,
            &mut self.record_loss,
            &mut self.record_inverse,
            &mut self.gap_loss,
            &mut self.droop_compensation,
        ]
    }

    fn process_taped(&mut self, input: f32, amount: f32) -> f32 {
        self.fresh = false;
        let dry = if input.is_finite() { input } else { 0.0 };
        let x = f64::from(dry);
        self.quiet_samples = if x.abs() < SILENCE_FLOOR {
            self.quiet_samples
                .saturating_add(1)
                .min(self.silence_hold_samples.saturating_add(1))
        } else {
            0
        };
        let silent = self.quiet_samples > self.silence_hold_samples;

        let field = self
            .record_loss
            .process_first_order(self.pre_emphasis.process_first_order(x));
        let (value, antiderivative) = langevin(field);
        let step = field - self.previous_field;
        // ADAA-1 on the static reversible curve: the mean of L over the field ramp.
        let reversible_mean = if step.abs() > ADAA_MIN_STEP {
            (antiderivative - self.previous_antiderivative) / step
        } else {
            0.5 * (value + self.previous_value)
        };
        let previous_irreversible = self.irreversible;
        self.irreversible = magnetise(
            self.irreversible,
            self.previous_field,
            self.previous_value,
            field,
            value,
            self.solver == Solver::Rk4 as i32,
        );
        // The trapezoid mean keeps the irreversible part on the ADAA output's half-sample timing.
        let magnetisation =
            REVERSIBILITY * reversible_mean + 0.5 * (self.irreversible + previous_irreversible);
        let decay = if silent {
            self.demag_coefficient
        } else {
            self.leak_coefficient
        };
        self.irreversible = flush_tiny(self.irreversible * decay);
        self.previous_field = field;
        self.previous_value = value;
        self.previous_antiderivative = antiderivative;

        let played = self
            .de_emphasis
            .process_first_order(self.record_inverse.process_first_order(magnetisation));
        let bumped = self
            .head_bump
            .process(self.droop_compensation.process_first_order(played));
        let taped = self.gap_loss.process_first_order(bumped);
        // Filter states decay toward denormals only on quiet input, so they are flushed only then.
        if self.quiet_samples > 0 {
            for section in self.sections() {
                section.flush();
            }
        }
        if silent && taped.abs() < SILENCE_FLUSH {
            self.reset();
            return dry - amount * dry;
        }
        dry + amount * (taped as f32 - dry)
    }
}

#[cfg(test)]
mod tests {
    // Ports of the state, bound and symmetry checks in Tests/JilesAthertonTapeTests.cpp; the
    // spectral checks stay in C++, and parity with C++ is the CTest's job.
    use super::*;

    fn prepared(rate: f64) -> JilesAthertonTape {
        let mut t = JilesAthertonTape::default();
        t.prepare(rate);
        t
    }

    fn sine(amplitude: f32, hz: f32, rate: f32, n: usize) -> Vec<f32> {
        (0..n)
            .map(|i| amplitude * (2.0 * std::f32::consts::PI * hz * i as f32 / rate).sin())
            .collect()
    }

    #[test]
    fn amount_zero_is_bit_exact_and_drops_state() {
        let mut t = prepared(96000.0);
        for x in sine(0.9, 100.0, 96000.0, 4800) {
            assert!(t.process(x, 1.0).is_finite());
        }
        for x in [0.25f32, -1.5, 3.0e38, f32::MIN_POSITIVE] {
            assert_eq!(t.process(x, 0.0).to_bits(), x.to_bits());
        }
        assert_eq!(t.irreversible_magnetisation(), 0.0);
        assert_eq!(t.process(-0.0, 0.0).to_bits(), (-0.0f32).to_bits());
        assert!(t.process(f32::NAN, f32::NAN).is_nan()); // NaN amount is the idle path
    }

    #[test]
    fn silence_returns_to_exact_zero() {
        let mut t = prepared(96000.0);
        for _ in 0..4800 {
            assert_eq!(t.process(0.0, 1.0), 0.0);
        }
        for x in sine(2.0, 1000.0, 96000.0, 9600) {
            t.process(x, 1.0);
        }
        let zero_at = (0..96000).find(|_| t.process(0.0, 1.0) == 0.0 && t.fresh);
        assert!(
            zero_at.is_some_and(|i| i < 9600),
            "no exact zero within 100 ms: {zero_at:?}"
        );
    }

    #[test]
    fn finite_and_bounded_for_huge_input_nan_and_dc() {
        for solver in [Solver::Rk2, Solver::Rk4] {
            let mut t = prepared(48000.0);
            t.set_solver(solver);
            for x in [3.0e38f32, -3.0e38, f32::INFINITY, f32::NAN, 1.0e-30] {
                for _ in 0..2000 {
                    let y = t.process(x, 1.0);
                    assert!(y.is_finite() && y.abs() < 5.0);
                }
            }
            for _ in 0..96000 {
                assert!(t.process(0.7, 1.0).is_finite());
            }
        }
    }

    #[test]
    fn quiet_1k_is_unity_gain() {
        let mut t = prepared(96000.0);
        let x = sine(0.01, 1000.0, 96000.0, 96000);
        let y: Vec<f32> = x.iter().map(|&v| t.process(v, 1.0)).collect();
        let rms = |s: &[f32]| {
            (s.iter().map(|v| f64::from(*v).powi(2)).sum::<f64>() / s.len() as f64).sqrt()
        };
        let gain_db = 20.0 * (rms(&y[48000..]) / rms(&x[48000..])).log10();
        assert!(gain_db.abs() < 0.2, "quiet 1 kHz gain {gain_db} dB");
    }

    #[test]
    fn blocks_reset_and_odd_symmetry_are_bit_exact() {
        let x: Vec<f32> = sine(1.5, 97.0, 96000.0, 20000)
            .iter()
            .zip(sine(0.4, 7311.0, 96000.0, 20000))
            .map(|(a, b)| a + b)
            .collect();
        let mut t = prepared(96000.0);
        let reference: Vec<f32> = x.iter().map(|&v| t.process(v, 0.8)).collect();
        assert_ne!(t.irreversible_magnetisation(), 0.0);

        t.reset();
        let mut out = x.clone();
        let mut pos = 0;
        for n in [1usize, 16, 4096, 7, 333, 0, 2048].iter().cycle() {
            if pos == out.len() {
                break;
            }
            let end = (pos + n).min(out.len());
            t.process_block(&mut out[pos..end], 0.8);
            pos = end;
        }
        assert_eq!(out, reference);

        let mut flipped = prepared(96000.0);
        // sine(0) = +0 negates to -0, and the dry blend -0 + a * (0 - -0) rounds back to +0.
        for (i, (&v, &r)) in x.iter().zip(&reference).enumerate() {
            let y = flipped.process(-v, 0.8);
            assert!(
                y.to_bits() == (-r).to_bits() || (i == 0 && y == 0.0 && r == 0.0),
                "index {i}: {y} vs {r}"
            );
        }
    }

    #[test]
    fn copy_state_carries_magnetisation() {
        let mut source = prepared(96000.0);
        for x in sine(1.5, 50.0, 96000.0, 3000) {
            source.process(x, 1.0);
        }
        let mut target = prepared(48000.0);
        target.copy_state_from(&source);
        assert_eq!(
            target.irreversible_magnetisation(),
            source.irreversible_magnetisation()
        );
        assert_ne!(target.irreversible_magnetisation(), 0.0);
        assert!(!target.fresh);
        assert!(target.process(0.3, 1.0).is_finite());
    }

    #[test]
    fn bad_rates_and_amounts_stay_finite() {
        for rate in [0.0, -48000.0, f64::NAN, f64::INFINITY] {
            let mut t = prepared(rate);
            for i in 0..512 {
                assert!(t.process(if i < 256 { 0.5 } else { 0.0 }, 1.0).is_finite());
            }
        }
        let mut t = prepared(48000.0);
        assert!(t.process(0.5, 1.0).is_finite());
        assert_eq!(t.process(0.25, f32::INFINITY).to_bits(), 0.25f32.to_bits());
        assert!(t.fresh);
        assert!(t.process(0.5, 4.0).is_finite());
    }

    #[test]
    fn cpp_min_max_keep_signed_zero_order() {
        assert_eq!(cpp_max(-0.0, 0.0).to_bits(), (-0.0f64).to_bits());
        assert_eq!(cpp_min(0.0, -0.0).to_bits(), 0.0f64.to_bits());
        assert_eq!(cpp_clamp(5.0, -1.0, 1.0), 1.0);
    }
}
