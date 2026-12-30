//! C ABI over `yinyeng-dsp`. The matching header is `include/yinyeng_dsp_ffi.h`.
//!
//! Rules (plugin-rules.md "Rust to C++ FFI"): C++ owns every struct, the layer
//! never allocates, every pointer is null-checked, and nothing here can panic.
//! The workspace builds with `panic = "abort"`.

use yinyeng_dsp::{JilesAthertonTape, LevelMatcher, Solver, YangCompressor};

/// Writes the unprepared default state into `state`.
///
/// # Safety
/// `state` must be null or point to writable memory for one `YyLevelMatcher`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn yy_level_matcher_init(state: *mut LevelMatcher) {
    if state.is_null() {
        return;
    }
    // SAFETY: non-null and, per the contract, valid for one write; it may be uninitialised.
    unsafe { state.write(LevelMatcher::default()) };
}

/// # Safety
/// `state` must be null or point to an initialised `YyLevelMatcher`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn yy_level_matcher_prepare(state: *mut LevelMatcher, sample_rate: f64) {
    // SAFETY: null is handled by as_mut; otherwise the caller guarantees a valid, unaliased struct.
    if let Some(m) = unsafe { state.as_mut() } {
        m.prepare(sample_rate);
    }
}

/// # Safety
/// `state` must be null or point to an initialised `YyLevelMatcher`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn yy_level_matcher_reset(state: *mut LevelMatcher) {
    // SAFETY: as in yy_level_matcher_prepare.
    if let Some(m) = unsafe { state.as_mut() } {
        m.reset();
    }
}

/// # Safety
/// Each pointer must be null or point to an initialised `YyLevelMatcher`; they may be equal.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn yy_level_matcher_copy_state(
    dst: *mut LevelMatcher,
    src: *const LevelMatcher,
) {
    // SAFETY: null is handled by as_ref; the copy is taken before dst is borrowed, so dst == src is fine.
    let Some(other) = (unsafe { src.as_ref() }).copied() else {
        return;
    };
    // SAFETY: as in yy_level_matcher_prepare.
    if let Some(m) = unsafe { dst.as_mut() } {
        m.copy_state_from(&other);
    }
}

/// # Safety
/// `state` must point to an initialised `YyLevelMatcher`; `dry_squared` and
/// `wet_squared` must be readable and `gains` writable for `n` values. Any null
/// pointer makes this a no-op.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn yy_level_matcher_process_block(
    state: *mut LevelMatcher,
    dry_squared: *const f64,
    wet_squared: *const f64,
    gains: *mut f32,
    n: usize,
    enabled: bool,
) {
    if dry_squared.is_null() || wet_squared.is_null() || gains.is_null() {
        return;
    }
    // SAFETY: as in yy_level_matcher_prepare.
    let Some(m) = (unsafe { state.as_mut() }) else {
        return;
    };
    for i in 0..n {
        // SAFETY: i < n, and the caller guarantees n valid values behind every pointer.
        unsafe {
            m.observe_energy(dry_squared.add(i).read(), wet_squared.add(i).read());
            gains.add(i).write(m.process_gain(enabled));
        }
    }
}

/// # Safety
/// `state` must be null or point to an initialised `YyLevelMatcher`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn yy_level_matcher_compensation_db(state: *const LevelMatcher) -> f32 {
    // SAFETY: null is handled by as_ref.
    unsafe { state.as_ref() }.map_or(0.0, LevelMatcher::compensation_db)
}

/// Writes the unprepared default state into `state`.
///
/// # Safety
/// `state` must be null or point to writable memory for one `YyJilesAthertonTape`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn yy_tape_init(state: *mut JilesAthertonTape) {
    if state.is_null() {
        return;
    }
    // SAFETY: non-null and, per the contract, valid for one write; it may be uninitialised.
    unsafe { state.write(JilesAthertonTape::default()) };
}

/// # Safety
/// `state` must be null or point to an initialised `YyJilesAthertonTape`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn yy_tape_prepare(state: *mut JilesAthertonTape, sample_rate: f64) {
    // SAFETY: as in yy_level_matcher_prepare.
    if let Some(t) = unsafe { state.as_mut() } {
        t.prepare(sample_rate);
    }
}

/// # Safety
/// `state` must be null or point to an initialised `YyJilesAthertonTape`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn yy_tape_reset(state: *mut JilesAthertonTape) {
    // SAFETY: as in yy_level_matcher_prepare.
    if let Some(t) = unsafe { state.as_mut() } {
        t.reset();
    }
}

/// # Safety
/// `state` must be null or point to an initialised `YyJilesAthertonTape`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn yy_tape_set_solver(state: *mut JilesAthertonTape, rk4: bool) {
    // SAFETY: as in yy_level_matcher_prepare.
    if let Some(t) = unsafe { state.as_mut() } {
        t.set_solver(if rk4 { Solver::Rk4 } else { Solver::Rk2 });
    }
}

/// # Safety
/// Each pointer must be null or point to an initialised `YyJilesAthertonTape`; they may be equal.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn yy_tape_copy_state(
    dst: *mut JilesAthertonTape,
    src: *const JilesAthertonTape,
) {
    // SAFETY: as in yy_level_matcher_copy_state.
    let Some(other) = (unsafe { src.as_ref() }).copied() else {
        return;
    };
    // SAFETY: as in yy_level_matcher_prepare.
    if let Some(t) = unsafe { dst.as_mut() } {
        t.copy_state_from(&other);
    }
}

/// Processes `n` samples in place.
///
/// # Safety
/// `state` must point to an initialised `YyJilesAthertonTape` and `samples` must be
/// readable and writable for `n` floats, not overlapping `state`. A null `state`, or a
/// null `samples` with `n > 0`, makes this a no-op; an empty idle block (`n == 0`,
/// `amount <= 0` or non-finite) still resets non-fresh state to match C++.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn yy_tape_process_block(
    state: *mut JilesAthertonTape,
    samples: *mut f32,
    n: usize,
    amount: f32,
) {
    // SAFETY: as in yy_level_matcher_prepare.
    let Some(t) = (unsafe { state.as_mut() }) else {
        return;
    };
    if n > 0 && samples.is_null() {
        return;
    }
    if !amount.is_finite() || amount <= 0.0 {
        if !t.fresh {
            t.reset();
        }
        return;
    }
    if n == 0 {
        return;
    }
    for i in 0..n {
        // SAFETY: non-null, and the caller guarantees n floats that do not alias state.
        let slot = unsafe { samples.add(i) };
        let value = unsafe { *slot };
        unsafe { slot.write(t.process(value, amount)) };
    }
}

/// Writes the unprepared default state into `state`.
///
/// # Safety
/// `state` must be null or point to writable memory for one `YyYangCompressor`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn yy_yang_compressor_init(state: *mut YangCompressor) {
    if state.is_null() {
        return;
    }
    // SAFETY: non-null and, per the contract, valid for one write; it may be uninitialised.
    unsafe { state.write(YangCompressor::default()) };
}

/// # Safety
/// `state` must be null or point to an initialised `YyYangCompressor`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn yy_yang_compressor_prepare(state: *mut YangCompressor, sample_rate: f64) {
    // SAFETY: as in yy_level_matcher_prepare.
    if let Some(c) = unsafe { state.as_mut() } {
        c.prepare(sample_rate);
    }
}

/// # Safety
/// `state` must be null or point to an initialised `YyYangCompressor`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn yy_yang_compressor_reset(state: *mut YangCompressor) {
    // SAFETY: as in yy_level_matcher_prepare.
    if let Some(c) = unsafe { state.as_mut() } {
        c.reset();
    }
}

/// # Safety
/// Each pointer must be null or point to an initialised `YyYangCompressor`; they may be equal.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn yy_yang_compressor_copy_state(
    dst: *mut YangCompressor,
    src: *const YangCompressor,
) {
    // SAFETY: as in yy_level_matcher_copy_state.
    let Some(other) = (unsafe { src.as_ref() }).copied() else {
        return;
    };
    // SAFETY: as in yy_level_matcher_prepare.
    if let Some(c) = unsafe { dst.as_mut() } {
        c.copy_state_from(&other);
    }
}

/// Processes `n` samples. `detector_input` and `gains` may be the same buffer.
///
/// # Safety
/// `state` must point to an initialised `YyYangCompressor`; `detector_input` must be
/// readable and `gains` writable for `n` floats. Any null pointer makes this a no-op.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn yy_yang_compressor_process_block(
    state: *mut YangCompressor,
    detector_input: *const f32,
    gains: *mut f32,
    n: usize,
) {
    if detector_input.is_null() || gains.is_null() {
        return;
    }
    // SAFETY: as in yy_level_matcher_prepare.
    let Some(c) = (unsafe { state.as_mut() }) else {
        return;
    };
    // Raw reads and writes, not slices: in-place calls alias the buffers.
    for i in 0..n {
        // SAFETY: i < n, and the caller guarantees n valid floats behind both pointers.
        unsafe {
            gains
                .add(i)
                .write(c.next_gain(detector_input.add(i).read()))
        };
    }
}

/// # Safety
/// `state` must be null or point to an initialised `YyYangCompressor`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn yy_yang_compressor_current_gain(state: *const YangCompressor) -> f32 {
    // SAFETY: null is handled by as_ref.
    unsafe { state.as_ref() }.map_or(1.0, YangCompressor::current_gain)
}

#[unsafe(no_mangle)]
pub extern "C" fn yy_yang_compressor_static_gain(sine_peak: f32) -> f32 {
    YangCompressor::static_gain(sine_peak)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::mem::{align_of, offset_of, size_of};

    #[test]
    fn layout_matches_c_header() {
        assert_eq!(size_of::<LevelMatcher>(), 56);
        assert_eq!(align_of::<LevelMatcher>(), 8);
        assert_eq!(offset_of!(LevelMatcher, held_target), 24);
        assert_eq!(offset_of!(LevelMatcher, gain_coefficient), 40);
        assert_eq!(offset_of!(LevelMatcher, sample_rate), 48);
        assert_eq!(size_of::<JilesAthertonTape>(), 472);
        assert_eq!(size_of::<YangCompressor>(), 64);
        assert_eq!(offset_of!(YangCompressor, mean_square), 40);
        assert_eq!(offset_of!(JilesAthertonTape, pre_emphasis), 8);
        assert_eq!(offset_of!(JilesAthertonTape, irreversible), 400);
        assert_eq!(offset_of!(JilesAthertonTape, silence_hold_samples), 448);
        assert_eq!(offset_of!(JilesAthertonTape, fresh), 464);
    }

    #[test]
    fn null_pointers_are_no_ops() {
        let mut m = LevelMatcher::default();
        let (d, w, mut g) = ([1.0f64], [1.0f64], [0.0f32]);
        unsafe {
            yy_level_matcher_init(std::ptr::null_mut());
            yy_level_matcher_prepare(std::ptr::null_mut(), 48000.0);
            yy_level_matcher_copy_state(&mut m, std::ptr::null());
            yy_level_matcher_process_block(
                &mut m,
                std::ptr::null(),
                w.as_ptr(),
                g.as_mut_ptr(),
                1,
                true,
            );
            yy_level_matcher_process_block(
                std::ptr::null_mut(),
                d.as_ptr(),
                w.as_ptr(),
                g.as_mut_ptr(),
                1,
                true,
            );
            assert_eq!(yy_level_matcher_compensation_db(std::ptr::null()), 0.0);
        }
        assert_eq!(g, [0.0]);
        assert_eq!(m, LevelMatcher::default());

        // An empty idle block with a null buffer still resets non-fresh state, matching C++.
        let mut t = JilesAthertonTape::default();
        t.prepare(48000.0);
        let mut sample = [0.5f32];
        unsafe {
            yy_tape_process_block(&mut t, sample.as_mut_ptr(), 1, 1.0);
            assert!(!t.fresh);
            yy_tape_process_block(&mut t, std::ptr::null_mut(), 0, 0.0);
        }
        assert!(t.fresh);
        assert_eq!(t.irreversible, 0.0);
    }
}
