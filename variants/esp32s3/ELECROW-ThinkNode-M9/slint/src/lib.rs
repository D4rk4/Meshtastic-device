#![cfg_attr(target_os = "none", no_std)]

extern crate alloc;
use alloc::{boxed::Box, rc::Rc, vec::Vec};
use core::{ffi::{c_char, CStr}, time::Duration};
use slint::{ComponentHandle, PhysicalSize, SharedString, VecModel};
use slint::platform::{self, Platform, PlatformError, WindowAdapter};
use slint::platform::software_renderer::{MinimalSoftwareWindow, RepaintBufferType, Rgb565Pixel};

slint::include_modules!();

#[cfg(target_os = "none")]
mod esp {
    use core::alloc::{GlobalAlloc, Layout};

    extern "C" {
        fn m9_alloc(size: usize, align: usize) -> *mut u8;
        fn m9_free(ptr: *mut u8);
        fn abort() -> !;
    }
    struct Heap;
    unsafe impl GlobalAlloc for Heap {
        unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
            m9_alloc(layout.size(), layout.align())
        }
        unsafe fn dealloc(&self, ptr: *mut u8, _: Layout) { m9_free(ptr) }
    }
    #[global_allocator]
    static ALLOC: Heap = Heap;

    #[panic_handler]
    fn panic(_: &core::panic::PanicInfo) -> ! { unsafe { abort() } }
}

struct Panel(Rc<MinimalSoftwareWindow>);
impl Platform for Panel {
    fn create_window_adapter(&self) -> Result<Rc<dyn WindowAdapter>, PlatformError> {
        Ok(self.0.clone())
    }
    fn duration_since_start(&self) -> Duration {
        #[cfg(target_os = "none")]
        unsafe {
            extern "C" { fn esp_timer_get_time() -> i64; }
            Duration::from_micros(esp_timer_get_time() as u64)
        }
        #[cfg(not(target_os = "none"))]
        { Duration::ZERO }
    }
}

pub struct Display {
    window: Rc<MinimalSoftwareWindow>,
    ui: M9Window,
}

#[repr(C)]
pub struct Marker {
    x: i32,
    y: i32,
    flags: u32,
}

#[repr(C)]
pub struct Frame {
    mode: i32,
    selected: i32,
    grid_x: i32,
    grid_y: i32,
    heading: *const c_char,
    extra: *const c_char,
    name: *const c_char,
    radio: *const c_char,
    titles: [*const c_char; 6],
    details: [*const c_char; 6],
    buttons: [*const c_char; 4],
    count: u32,
    markers: [Marker; 32],
}

const _: () = assert!(core::mem::size_of::<Marker>() == 12);
#[cfg(target_pointer_width = "32")]
const _: () = assert!(core::mem::size_of::<Frame>() == 484);

// Owned by the display task for the lifetime of the firmware.
#[no_mangle]
pub extern "C" fn m9_create() -> *mut Display {
    let window = MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    if platform::set_platform(Box::new(Panel(window.clone()))).is_err() {
        return core::ptr::null_mut();
    }
    let Ok(ui) = M9Window::new() else { return core::ptr::null_mut() };
    window.set_size(PhysicalSize::new(320, 224));
    if ui.show().is_err() { return core::ptr::null_mut(); }
    Box::into_raw(Box::new(Display { window, ui }))
}

/// # Safety
/// Caller owns one non-reentrant display task. Frame strings are NUL-terminated and live
/// through this call. The exclusive RGB565 buffer holds at least 320 * 224 pixels.
#[no_mangle]
pub unsafe extern "C" fn m9_render(display: *mut Display, frame: *const Frame, pixels: *mut Rgb565Pixel) -> bool {
    if display.is_null() || frame.is_null() || pixels.is_null() { return false; }
    let display = &mut *display;
    let f = &*frame;
    let ui = &display.ui;
    let text = |p: *const c_char| -> SharedString {
        if p.is_null() { return SharedString::default(); }
        CStr::from_ptr(p).to_str().unwrap_or("?").into()
    };
    platform::update_timers_and_animations();
    ui.set_mode(f.mode);
    ui.set_selected(f.selected);
    ui.set_heading(text(f.heading));
    ui.set_extra(text(f.extra));
    ui.set_name(text(f.name));
    ui.set_radio(text(f.radio));
    ui.set_grid_x(f.grid_x);
    ui.set_grid_y(f.grid_y);
    ui.set_buttons(Rc::new(VecModel::from(f.buttons.map(text).to_vec())).into());
    let mut rows = Vec::new();
    if f.mode == 0 {
        for i in 0..6 {
            rows.push(MenuEntry { title: text(f.titles[i]), detail: text(f.details[i]) });
        }
    }
    ui.set_items(Rc::new(VecModel::from(rows)).into());
    let pins: Vec<MapPin> = f.markers.iter().take(f.count as usize).map(|p| MapPin {
        px: p.x, py: p.y, own: p.flags & 1 != 0, active: p.flags & 2 != 0,
    }).collect();
    ui.set_markers(Rc::new(VecModel::from(pins)).into());
    display.window.request_redraw();
    display.window.draw_if_needed(|renderer| {
        renderer.render(core::slice::from_raw_parts_mut(pixels, 320 * 224), 320);
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn test_repaint_map_without_display_server() {
        // A reused home frame used to mask transitions that forgot to request a repaint.
        let display = m9_create();
        assert!(!display.is_null());
        let mut frame: Frame = unsafe { core::mem::zeroed() };
        let mut pixels = vec![Rgb565Pixel::default(); 320 * 224];
        unsafe {
            assert!(m9_render(display, &frame, pixels.as_mut_ptr()));
            let home = pixels.clone();
            frame.mode = 2;
            frame.count = 1;
            frame.markers[0] = Marker { x: 100, y: 80, flags: 2 };
            assert!(m9_render(display, &frame, pixels.as_mut_ptr()));
            assert!(home != pixels);
            assert_ne!(pixels[100 * 320 + 100], pixels[100 * 320 + 111]);
            assert!(m9_render(display, &frame, pixels.as_mut_ptr()));
        }
    }
}
