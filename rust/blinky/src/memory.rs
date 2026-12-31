//! The memory of the core is the one of the app: whatever its `#[global_allocator]` is.
use crate::sys;
use std::alloc::{alloc, dealloc, Layout};
use std::ffi::c_void;
use std::ptr;

pub(crate) const ALLOCATOR: sys::blk_allocator = sys::blk_allocator {
    context: ptr::null_mut(),
    allocate: Some(allocate),
    release: Some(release),
};

fn layout(size: u64, alignment: u64) -> Option<Layout> {
    let size = usize::try_from(size).ok()?.max(1);
    Layout::from_size_align(size, usize::try_from(alignment).ok()?).ok()
}

unsafe extern "C" fn allocate(_: *mut c_void, size: u64, alignment: u64) -> *mut c_void {
    match layout(size, alignment) {
        // SAFETY: its size is not zero.
        Some(layout) => unsafe { alloc(layout) }.cast(),
        None => ptr::null_mut(),
    }
}

unsafe extern "C" fn release(_: *mut c_void, memory: *mut c_void, size: u64, alignment: u64) {
    if let (false, Some(layout)) = (memory.is_null(), layout(size, alignment)) {
        // SAFETY: the core gives back what `allocate` gave, with the same size and alignment.
        unsafe { dealloc(memory.cast(), layout) };
    }
}
