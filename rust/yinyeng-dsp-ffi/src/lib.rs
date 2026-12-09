//! C ABI over `yinyeng-dsp`. The matching header is `include/yinyeng_dsp_ffi.h`.
//!
//! Rules (plugin-rules.md "Rust to C++ FFI"): C++ owns every struct, the layer
//! never allocates, every pointer is null-checked, and nothing here can panic.
//! The workspace builds with `panic = "abort"`.

use yinyeng_dsp::LevelMatcher;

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
    }
}
