//! Port of `yinyeng::OddOrderShaper` (`Source/DSP/OddOrderShaper.*`): the odd-only
//! arctan shaper S(x) = atan(g x) / g whose curvature g rises with the program
//! envelope, antialiased with ADAA-1 on its closed-form antiderivative.

// pi/2 gives the rest curve tanh's unit slope and unit ceiling.
const REST_CURVATURE: f64 = std::f64::consts::FRAC_PI_2; // C++ literal 1.5707963267948966, same bits
// Hot program doubles the curvature.
const DENSITY_DEPTH: f64 = 1.0;
// Envelope at which half the depth is in; squared, so the law ignores sign.
const DENSITY_KNEE: f64 = 1.0;
// Below this step the divided difference loses precision; the midpoint is exact to O(step^2).
const ADAA_MIN_STEP: f64 = 1.0e-6;
// Inaudible inputs are zeroed so the history never holds denormals.
const FLUSH_FLOOR: f64 = 1.0e-30;

fn curvature(envelope: f64) -> f64 {
    let e2 = envelope * envelope;
    REST_CURVATURE * (1.0 + DENSITY_DEPTH * e2 / (e2 + DENSITY_KNEE * DENSITY_KNEE))
}

fn shape(x: f64, g: f64) -> f64 {
    (g * x).atan() / g
}

// Even in x, so the divided difference stays exactly odd.
fn antiderivative(x: f64, g: f64) -> f64 {
    let gx = g * x;
    (x * gx.atan() - (gx * gx).ln_1p() / (2.0 * g)) / g
}

/// Same single field as the C++ class; `repr(C)` so the C++ host can own it.
#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct OddOrderShaper {
    pub last_input: f64,
}

impl OddOrderShaper {
    /// The curve has no rate-dependent constant; prepare only resets.
    pub fn prepare(&mut self, _sample_rate: f64) {
        self.reset();
    }

    pub fn reset(&mut self) {
        self.last_input = 0.0;
    }

    pub fn copy_state_from(&mut self, other: &Self) {
        self.last_input = other.last_input;
    }

    /// `antialias` false returns the direct curve but still tracks the history.
    pub fn process(&mut self, input: f32, envelope: f32, antialias: bool) -> f32 {
        let mut x = f64::from(input);
        if x.abs() < FLUSH_FLOOR {
            x = 0.0;
        }
        let g = curvature(f64::from(envelope));
        let x0 = self.last_input;
        self.last_input = x;
        if !antialias {
            return shape(x, g) as f32;
        }
        let step = x - x0;
        if step.abs() < ADAA_MIN_STEP {
            return shape(0.5 * (x + x0), g) as f32;
        }
        ((antiderivative(x, g) - antiderivative(x0, g)) / step) as f32
    }

    pub fn process_block(&mut self, input: &[f32], envelope: &[f32], output: &mut [f32]) {
        for ((y, &x), &e) in output.iter_mut().zip(input).zip(envelope) {
            *y = self.process(x, e, true);
        }
    }
}

#[cfg(test)]
mod tests {
    // Ports of the state and bound checks in Tests/OddOrderShaperTests.cpp; the harmonic
    // tables stay in C++, and parity with C++ is the CTest's job.
    use super::*;

    fn lcg_noise(seed: &mut u32, scale: f32) -> f32 {
        *seed = seed.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
        ((*seed >> 8) as f32 / 8_388_608.0 - 1.0) * scale
    }

    #[test]
    fn silence_stays_exactly_silent() {
        let mut s = OddOrderShaper::default();
        s.prepare(96000.0);
        for _ in 0..4096 {
            assert_eq!(s.process(0.0, 0.0, true), 0.0);
            assert_eq!(s.process(0.0, 0.7, true), 0.0);
        }
        for i in 0..96000 {
            let x = 4.0 * (2.0 * std::f32::consts::PI * 440.0 * i as f32 / 96000.0).sin();
            s.process(x, 4.0, true);
        }
        s.process(0.0, 4.0, true); // the one-sample ADAA tail
        for i in 0..96000 {
            assert_eq!(
                s.process(0.0, 4.0 * (-(i as f32) / 7680.0).exp(), true),
                0.0
            );
        }
        assert_eq!(s.process(1.0e-35, 1.0, true), 0.0);
    }

    #[test]
    fn finite_and_bounded_for_hot_inputs() {
        let mut s = OddOrderShaper::default();
        let mut seed = 12345u32;
        for env in [0.0f32, -1.0, 1.0, 100.0, 1.0e6] {
            for _ in 0..48000 {
                let y = s.process(lcg_noise(&mut seed, 100.0), env, true);
                assert!(y.is_finite() && y.abs() <= 1.0);
            }
            for i in 0..4800 {
                let y = s.process(if i & 1 == 1 { 100.0 } else { -100.0 }, env, true);
                assert!(y.is_finite() && y.abs() <= 1.0);
            }
        }
        for dc in [100.0f32, -100.0, 1.0e-3, 3.0e38] {
            s.reset();
            let mut first = 0.0;
            for i in 0..96000 {
                let y = s.process(dc, dc.abs(), true);
                assert!(y.is_finite() && y.abs() <= 1.0);
                if i == 1 {
                    first = y;
                } else if i > 1 {
                    assert_eq!(y, first);
                }
            }
        }
    }

    #[test]
    fn small_signal_slope_is_unity() {
        let mut s = OddOrderShaper::default();
        let y = s.process(1.0e-4, 0.0, false);
        assert!((y / 1.0e-4 - 1.0).abs() < 1.0e-6);
    }

    #[test]
    fn sign_flip_is_bit_exact() {
        let (mut plus, mut minus) = (OddOrderShaper::default(), OddOrderShaper::default());
        let mut seed = 777u32;
        for i in 0..200_000 {
            let x = lcg_noise(&mut seed, if (i / 1000) % 7 == 0 { 50.0 } else { 1.5 });
            let env = 2.0 * (0.001 * i as f32).sin().abs();
            let antialias = (i / 5000) % 4 != 3;
            assert_eq!(
                plus.process(x, env, antialias),
                -minus.process(-x, env, antialias)
            );
        }
    }

    #[test]
    fn block_sizes_reset_and_copy_are_bit_identical() {
        let x: Vec<f32> = (0..40000)
            .map(|i| {
                let t = i as f32 / 96000.0;
                2.0 * (2.0 * std::f32::consts::PI * 97.0 * t).sin()
                    + 0.5 * (2.0 * std::f32::consts::PI * 3311.0 * t).sin()
            })
            .collect();
        let env: Vec<f32> = x.iter().map(|v| v.abs()).collect();
        let mut s = OddOrderShaper::default();
        let mut reference = vec![0.0; x.len()];
        s.process_block(&x, &env, &mut reference);

        for plan in [
            &[1usize][..],
            &[16],
            &[4096],
            &[1, 16, 4096, 7, 333, 0, 2048],
        ] {
            s.reset();
            let mut out = vec![0.0; x.len()];
            let mut pos = 0;
            for n in plan.iter().cycle() {
                if pos == x.len() {
                    break;
                }
                let end = (pos + n).min(x.len());
                s.process_block(&x[pos..end], &env[pos..end], &mut out[pos..end]);
                pos = end;
            }
            assert_eq!(out, reference);
        }

        s.reset();
        let mut again = vec![0.0; x.len()];
        s.process_block(&x[..1000], &env[..1000], &mut again[..1000]);
        let mut copy = OddOrderShaper::default();
        copy.copy_state_from(&s);
        copy.process_block(&x[1000..], &env[1000..], &mut again[1000..]);
        assert_eq!(again, reference);
    }
}
