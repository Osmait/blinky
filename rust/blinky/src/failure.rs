use crate::sys;
use std::ffi::{c_char, c_void, CStr};
use std::ptr;
use std::sync::OnceLock;

/// What is told before the program stops, because the core found that it is wrong itself or that it is
/// used wrong. With the safe part of this crate it would be an error of ours.
#[derive(Clone, Copy, Debug)]
pub struct Failure<'a> {
    /// What was not true.
    pub condition: &'a str,
    pub file: &'a str,
    pub line: u32,
}

static HANDLER: OnceLock<fn(&Failure<'_>)> = OnceLock::new();

/// Who is told, for the whole program and once: `false` if there was one already. An app writes it in
/// its log, and calls this before anything else.
pub fn on_failure(handler: fn(&Failure<'_>)) -> bool {
    let is_first = HANDLER.set(handler).is_ok();
    if is_first {
        // SAFETY: the function is there until the end.
        unsafe { sys::blk_failure_handler_set(Some(tell), ptr::null_mut()) };
    }
    is_first
}

unsafe extern "C" fn tell(
    _: *mut c_void,
    condition: *const c_char,
    file: *const c_char,
    line: u32,
) {
    // SAFETY: both texts live until this returns, and end with a zero.
    let (condition, file) = unsafe { (CStr::from_ptr(condition), CStr::from_ptr(file)) };
    if let Some(handler) = HANDLER.get() {
        handler(&Failure {
            condition: &condition.to_string_lossy(),
            file: &file.to_string_lossy(),
            line,
        });
    }
}
