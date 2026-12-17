//! # m3gui: Material 3 Expressive GUI for Rust
//!
//! A safe wrapper over the C++ m3gui framework. The model is state + messages:
//! `view` turns your state into a tree of [`Element`]s, widgets emit messages, `update` changes the state.
//!
//! ```no_run
//! use m3gui::*;
//!
//! #[derive(Clone)]
//! enum Msg { Plus }
//!
//! fn main() {
//!     App::new(0u32).title("Counter").run(
//!         |count, Msg::Plus, _| *count += 1,
//!         |count, _| col![
//!             text(format!("Pressed {count} times")).headline_small(),
//!             button("Press me").on_press(Msg::Plus),
//!         ]
//!         .padding(24.0),
//!     );
//! }
//! ```
//!
//! See `docs/rust.md` in the repository for the full guide.

#![deny(unsafe_op_in_unsafe_fn)]

mod ffi;
mod roles;
mod runtime;
mod widgets;

pub use roles::Role;
pub use runtime::{App, Ctx, Sender};
pub use widgets::*;

use std::ffi::CString;
use std::marker::PhantomData;
use std::ptr::NonNull;

/// An RGBA color. [`Color::DEFAULT`] means "let the widget pick the theme color".
#[derive(Clone, Copy, Debug, PartialEq, Eq, Default)]
pub struct Color(u32);

impl Color {
    /// The widget's own theme default (also what a fully transparent black maps to).
    pub const DEFAULT: Color = Color(0);
    /// `0xRRGGBB`, fully opaque.
    pub const fn rgb(v: u32) -> Color {
        Color((v << 8) | 0xff)
    }
    /// `0xRRGGBBAA`.
    pub const fn rgba(v: u32) -> Color {
        Color(v)
    }
    /// The packed `0xRRGGBBAA` value.
    pub const fn to_rgba(self) -> u32 {
        self.0
    }
    /// Same color with a new opacity, `0.0..=1.0`.
    pub fn alpha(self, a: f32) -> Color {
        Color((self.0 & 0xffff_ff00) | (a.clamp(0.0, 1.0) * 255.0 + 0.5) as u32)
    }
}

/// Cross-axis / box alignment.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Align {
    #[default]
    Start,
    Center,
    End,
    Stretch,
}

/// Main-axis distribution inside [`column`](fn@crate::column) / [`row`](fn@crate::row).
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Arrange {
    #[default]
    Start,
    Center,
    End,
    SpaceBetween,
    SpaceAround,
    SpaceEvenly,
}

/// Opens a `http(s)` link in the default browser.
pub fn open_url(url: &str) {
    let u = cstr(url);
    // SAFETY: a valid NUL-terminated string that the callee copies.
    unsafe { ffi::m3_open_url(u.as_ptr()) }
}

pub(crate) fn cstr(s: &str) -> CString {
    // interior NULs cannot cross the C boundary: drop them
    CString::new(s).unwrap_or_else(|_| CString::new(s.replace('\0', "")).unwrap_or_default())
}

/// A widget description. Cheap, rebuilt on every frame; `M` is your message type.
///
/// Elements are tied to the UI thread (they are not `Send`).
#[must_use = "an element does nothing until it is put into the view tree"]
pub struct Element<M> {
    raw: NonNull<ffi::RawElement>,
    _message: PhantomData<fn() -> M>,
}

impl<M> Element<M> {
    pub(crate) fn from_raw(raw: *mut ffi::RawElement) -> Self {
        Element { raw: NonNull::new(raw).expect("m3gui returned a null element"), _message: PhantomData }
    }
    /// Gives up ownership: the C++ side consumes the element.
    pub(crate) fn into_raw(self) -> *mut ffi::RawElement {
        let p = self.raw.as_ptr();
        std::mem::forget(self);
        p
    }
    pub(crate) fn ptr(&self) -> *mut ffi::RawElement {
        self.raw.as_ptr()
    }
}

impl<M> Drop for Element<M> {
    fn drop(&mut self) {
        // SAFETY: we own the element and nothing else refers to it.
        unsafe { ffi::m3_element_free(self.raw.as_ptr()) }
    }
}

/// Layout modifiers available on every element and widget builder.
///
/// Call widget-specific methods (`.tonal()`, `.icon()`, ...) first: a modifier turns a builder into an [`Element`].
pub trait Layout<M>: Into<Element<M>> {
    /// Same padding on all sides (dp).
    fn padding(self, v: f32) -> Element<M> {
        self.pad(v, v, v, v)
    }
    /// Left, top, right, bottom padding (dp).
    fn pad(self, l: f32, t: f32, r: f32, b: f32) -> Element<M> {
        let e = self.into();
        // SAFETY (all modifiers): `e` is a live element we own.
        unsafe { ffi::m3_padding(e.ptr(), l, t, r, b) }
        e
    }
    fn width(self, w: f32) -> Element<M> {
        let e = self.into();
        unsafe { ffi::m3_width(e.ptr(), w) }
        e
    }
    fn height(self, h: f32) -> Element<M> {
        let e = self.into();
        unsafe { ffi::m3_height(e.ptr(), h) }
        e
    }
    fn size(self, w: f32, h: f32) -> Element<M> {
        self.width(w).height(h)
    }
    fn fill_width(self) -> Element<M> {
        let e = self.into();
        unsafe { ffi::m3_fill_width(e.ptr()) }
        e
    }
    fn fill_height(self) -> Element<M> {
        let e = self.into();
        unsafe { ffi::m3_fill_height(e.ptr()) }
        e
    }
    fn fill(self) -> Element<M> {
        self.fill_width().fill_height()
    }
    /// Takes a share of the free space in a row or column.
    fn flex(self, weight: f32) -> Element<M> {
        let e = self.into();
        unsafe { ffi::m3_flex(e.ptr(), weight) }
        e
    }
    /// Overrides the parent's cross-axis alignment for this child.
    fn align(self, a: Align) -> Element<M> {
        let e = self.into();
        unsafe { ffi::m3_align(e.ptr(), a as i32) }
        e
    }
    /// Stable identity for items that move between frames (keeps their state with them).
    fn key(self, k: impl AsRef<str>) -> Element<M> {
        let e = self.into();
        let k = cstr(k.as_ref());
        unsafe { ffi::m3_key(e.ptr(), k.as_ptr()) }
        e
    }
}
impl<M, T: Into<Element<M>>> Layout<M> for T {}

/// A vertical stack: `col![a, b, c]`. Use [`Column`] methods for spacing and alignment.
#[macro_export]
macro_rules! col {
    ($($child:expr),* $(,)?) => { $crate::column(::std::vec![$($crate::Element::from($child)),*]) };
}
/// A horizontal stack: `row![a, b, c]`.
#[macro_export]
macro_rules! row {
    ($($child:expr),* $(,)?) => { $crate::row(::std::vec![$($crate::Element::from($child)),*]) };
}
/// Children drawn on top of each other: `stack![content, dialog]`.
#[macro_export]
macro_rules! stack {
    ($($child:expr),* $(,)?) => { $crate::stack(::std::vec![$($crate::Element::from($child)),*]) };
}
