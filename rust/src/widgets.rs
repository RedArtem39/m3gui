//! Widget constructors. Coordinates and sizes are in dp.
use crate::runtime::{callback, emit};
use crate::{cstr, ffi, Align, Arrange, Color, Element};
use std::ffi::{CStr, CString};
use std::os::raw::{c_char, c_void};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::ptr::{null, null_mut};

// ================================================================ helpers
fn el<M>(raw: *mut ffi::RawElement) -> Element<M> {
    Element::from_raw(raw)
}
fn raws<M>(kids: Vec<Element<M>>) -> Vec<*mut ffi::RawElement> {
    kids.into_iter().map(Element::into_raw).collect()
}
fn opt_raw<M>(e: Option<Element<M>>) -> *mut ffi::RawElement {
    e.map_or(null_mut(), Element::into_raw)
}
/// An optional callback passed by pointer; C++ takes ownership of the closure.
fn cb_ptr(c: &Option<ffi::Cb>) -> *const ffi::Cb {
    c.as_ref().map_or(null(), |c| c as *const ffi::Cb)
}
fn on<M: Clone + 'static>(msg: M) -> ffi::Cb {
    callback(move |_| emit(msg.clone()))
}
fn on_value<M: 'static, T>(read: impl Fn(&ffi::Value) -> T + 'static, f: impl Fn(T) -> M + 'static) -> ffi::Cb {
    callback(move |v| emit(f(read(v))))
}
fn string_of(v: &ffi::Value) -> String {
    if v.s.is_null() {
        return String::new();
    }
    // SAFETY: C++ passes a NUL-terminated string valid for the duration of the call.
    unsafe { CStr::from_ptr(v.s) }.to_string_lossy().into_owned()
}
fn flag(v: &ffi::Value) -> bool {
    v.i != 0
}
fn index(v: &ffi::Value) -> usize {
    v.i.max(0) as usize
}

/// Owned C strings plus the `m3_item` array pointing into them.
struct Items {
    _owned: Vec<[CString; 3]>,
    raw: Vec<ffi::Item>,
}
fn items(list: impl IntoIterator<Item = (String, String, String, i32)>) -> Items {
    let mut owned = Vec::new();
    let mut flags = Vec::new();
    for (a, b, c, f) in list {
        owned.push([cstr(&a), cstr(&b), cstr(&c)]);
        flags.push(f);
    }
    // CString heap buffers do not move when `owned` does, so the pointers stay valid
    let raw = owned
        .iter()
        .zip(flags)
        .map(|(s, flags)| ffi::Item { a: s[0].as_ptr(), b: s[1].as_ptr(), c: s[2].as_ptr(), flags })
        .collect();
    Items { _owned: owned, raw }
}

// ================================================================ layout
macro_rules! flex_builder {
    ($(#[$doc:meta])* $name:ident, $vertical:expr, $cross:expr) => {
        $(#[$doc])*
        #[must_use]
        pub struct $name<M> {
            kids: Vec<Element<M>>,
            spacing: f32,
            cross: Align,
            arrange: Arrange,
        }
        impl<M> $name<M> {
            /// Gap between children.
            pub fn spacing(mut self, s: f32) -> Self {
                self.spacing = s;
                self
            }
            /// Cross-axis alignment of the children.
            pub fn cross(mut self, a: Align) -> Self {
                self.cross = a;
                self
            }
            pub fn arrange(mut self, a: Arrange) -> Self {
                self.arrange = a;
                self
            }
            pub fn push(mut self, child: impl Into<Element<M>>) -> Self {
                self.kids.push(child.into());
                self
            }
        }
        impl<M> From<$name<M>> for Element<M> {
            fn from(b: $name<M>) -> Self {
                let k = raws(b.kids);
                // SAFETY: the array holds owned elements which the callee consumes.
                el(unsafe { ffi::m3_flex_box($vertical, k.as_ptr(), k.len(), b.spacing, b.cross as i32, b.arrange as i32) })
            }
        }
    };
}
flex_builder!(/** Vertical stack, see [`column()`]. */ Column, 1, Align::Start);
flex_builder!(/** Horizontal stack, see [`row()`]. */ Row, 0, Align::Center);

pub fn column<M>(kids: Vec<Element<M>>) -> Column<M> {
    Column { kids, spacing: 0.0, cross: Align::Start, arrange: Arrange::Start }
}
pub fn row<M>(kids: Vec<Element<M>>) -> Row<M> {
    Row { kids, spacing: 0.0, cross: Align::Center, arrange: Arrange::Start }
}
/// Children on top of each other; put overlays (dialogs, sheets) here.
pub fn stack<M>(kids: Vec<Element<M>>) -> Element<M> {
    aligned(kids, Align::Start, Align::Start)
}
/// A [`stack`] whose children are aligned horizontally and vertically.
pub fn aligned<M>(kids: Vec<Element<M>>, horizontal: Align, vertical: Align) -> Element<M> {
    let k = raws(kids);
    el(unsafe { ffi::m3_box(k.as_ptr(), k.len(), horizontal as i32, vertical as i32) })
}
/// Centers one child in the available space.
pub fn center<M>(child: impl Into<Element<M>>) -> Element<M> {
    aligned(vec![child.into()], Align::Center, Align::Center)
}
/// Vertical scrolling.
pub fn scroll<M>(child: impl Into<Element<M>>) -> Element<M> {
    el(unsafe { ffi::m3_scroll(child.into().into_raw(), 0) })
}
/// Horizontal scrolling.
pub fn hscroll<M>(child: impl Into<Element<M>>) -> Element<M> {
    el(unsafe { ffi::m3_scroll(child.into().into_raw(), 1) })
}
pub fn spacer<M>(width: f32, height: f32) -> Element<M> {
    el(unsafe { ffi::m3_spacer(width, height) })
}
/// A flexible gap that pushes the following siblings to the end.
pub fn filler<M>() -> Element<M> {
    let e: Element<M> = spacer(0.0, 0.0);
    unsafe { ffi::m3_flex(e.ptr(), 1.0) }
    e
}
/// Flows children onto several lines.
pub fn wrap<M>(spacing: f32, kids: Vec<Element<M>>) -> Element<M> {
    let k = raws(kids);
    el(unsafe { ffi::m3_wrap(k.as_ptr(), k.len(), spacing, spacing) })
}
/// Equal-width columns.
pub fn grid<M>(columns: usize, spacing: f32, kids: Vec<Element<M>>) -> Element<M> {
    let k = raws(kids);
    el(unsafe { ffi::m3_grid(columns.min(1000) as i32, k.as_ptr(), k.len(), spacing) })
}

type ItemBuilder<M> = Box<dyn Fn(usize) -> Element<M>>;
unsafe extern "C" fn build_item<M>(data: *mut c_void, i: i32) -> *mut ffi::RawElement {
    // SAFETY: `data` is the Box<ItemBuilder<M>> owned by the list.
    let f = unsafe { &*(data as *const ItemBuilder<M>) };
    match catch_unwind(AssertUnwindSafe(|| f(i.max(0) as usize).into_raw())) {
        Ok(e) => e,
        Err(_) => std::process::abort(),
    }
}
unsafe extern "C" fn drop_builder<M>(data: *mut c_void) {
    // SAFETY: called once by C++ for the box created in `lazy_list`.
    drop(unsafe { Box::from_raw(data as *mut ItemBuilder<M>) });
}
/// A virtualised list: only visible rows are built. `item` must own what it captures
/// (share large data with `Rc`/`Arc`).
pub fn lazy_list<M: 'static>(count: usize, item_height: f32, item: impl Fn(usize) -> Element<M> + 'static) -> Element<M> {
    let data: *mut ItemBuilder<M> = Box::into_raw(Box::new(Box::new(item)));
    el(unsafe {
        ffi::m3_lazy_list(count.min(i32::MAX as usize) as i32, item_height, data as *mut c_void, build_item::<M>, drop_builder::<M>)
    })
}
/// Content whose height animates between shown and hidden.
pub fn expandable<M>(open: bool, content: impl Into<Element<M>>) -> Element<M> {
    el(unsafe { ffi::m3_expandable(open as i32, content.into().into_raw()) })
}

// ================================================================ text, icons, pictures
/// Material 3 type scale.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum TextRole {
    DisplayLarge,
    DisplayMedium,
    DisplaySmall,
    HeadlineLarge,
    HeadlineMedium,
    HeadlineSmall,
    TitleLarge,
    TitleMedium,
    TitleSmall,
    BodyLarge,
    BodyMedium,
    BodySmall,
    LabelLarge,
    LabelMedium,
    LabelSmall,
}

/// A text widget, see [`text`].
#[must_use]
pub struct Text {
    s: String,
    role: TextRole,
    bold: bool,
    color: Color,
    centered: bool,
}
pub fn text(s: impl Into<String>) -> Text {
    Text { s: s.into(), role: TextRole::BodyLarge, bold: false, color: Color::DEFAULT, centered: false }
}
macro_rules! text_roles {
    ($($f:ident => $r:ident),*) => { impl Text { $(pub fn $f(mut self) -> Self { self.role = TextRole::$r; self })* } };
}
text_roles!(display_large => DisplayLarge, display_small => DisplaySmall, headline_large => HeadlineLarge,
    headline_medium => HeadlineMedium, headline_small => HeadlineSmall, title_large => TitleLarge,
    title_medium => TitleMedium, title_small => TitleSmall, body_medium => BodyMedium, body_small => BodySmall,
    label_large => LabelLarge, label_medium => LabelMedium, label_small => LabelSmall);
impl Text {
    pub fn role(mut self, r: TextRole) -> Self {
        self.role = r;
        self
    }
    /// The "emphasized" (heavier) variant of the style.
    pub fn emphasized(mut self) -> Self {
        self.bold = true;
        self
    }
    pub fn color(mut self, c: Color) -> Self {
        self.color = c;
        self
    }
    /// Centers the lines inside the text's width (combine with `.fill_width()`).
    pub fn centered(mut self) -> Self {
        self.centered = true;
        self
    }
}
impl<M> From<Text> for Element<M> {
    fn from(t: Text) -> Self {
        let s = cstr(&t.s);
        let e: Element<M> = el(unsafe { ffi::m3_text(s.as_ptr(), t.role as i32, t.bold as i32, t.color.to_rgba(), t.centered as i32) });
        if t.centered {
            unsafe { ffi::m3_fill_width(e.ptr()) }
        }
        e
    }
}

/// A Material Symbols icon by its ligature name, e.g. `"favorite"`.
pub fn icon<M>(name: &str, size: f32, color: Color) -> Element<M> {
    let n = cstr(name);
    el(unsafe { ffi::m3_icon(n.as_ptr(), size, color.to_rgba(), 0.0) })
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Fit {
    Fill,
    Contain,
    Cover,
    None,
}
/// A PNG image from disk (cached by path).
pub fn image<M>(path: &str, fit: Fit, corner: f32) -> Element<M> {
    let p = cstr(path);
    el(unsafe { ffi::m3_image(p.as_ptr(), fit as i32, corner) })
}

/// Material 3 Expressive shapes.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Shape {
    Circle,
    Square,
    Slanted,
    Arch,
    Fan,
    Arrow,
    SemiCircle,
    Oval,
    Pill,
    Triangle,
    Diamond,
    ClamShell,
    Pentagon,
    Gem,
    Sunny,
    VerySunny,
    Cookie4,
    Cookie6,
    Cookie7,
    Cookie9,
    Cookie12,
    Ghostish,
    Clover4,
    Clover8,
    Burst,
    SoftBurst,
    Boom,
    SoftBoom,
    Flower,
    Puffy,
    PuffyDiamond,
    PixelCircle,
    PixelTriangle,
    Bun,
    Heart,
}
impl Shape {
    /// All shapes, in the order of androidx `MaterialShapes`.
    pub const ALL: [Shape; 35] = [
        Shape::Circle,
        Shape::Square,
        Shape::Slanted,
        Shape::Arch,
        Shape::Fan,
        Shape::Arrow,
        Shape::SemiCircle,
        Shape::Oval,
        Shape::Pill,
        Shape::Triangle,
        Shape::Diamond,
        Shape::ClamShell,
        Shape::Pentagon,
        Shape::Gem,
        Shape::Sunny,
        Shape::VerySunny,
        Shape::Cookie4,
        Shape::Cookie6,
        Shape::Cookie7,
        Shape::Cookie9,
        Shape::Cookie12,
        Shape::Ghostish,
        Shape::Clover4,
        Shape::Clover8,
        Shape::Burst,
        Shape::SoftBurst,
        Shape::Boom,
        Shape::SoftBoom,
        Shape::Flower,
        Shape::Puffy,
        Shape::PuffyDiamond,
        Shape::PixelCircle,
        Shape::PixelTriangle,
        Shape::Bun,
        Shape::Heart,
    ];
}
/// A filled shape with an optional centered child (pass `None` for the shape alone).
pub fn shape<M>(shape: Shape, size: f32, color: Color, child: Option<Element<M>>) -> Element<M> {
    el(unsafe { ffi::m3_shape(shape as i32, size, color.to_rgba(), opt_raw(child)) })
}
pub fn divider<M>() -> Element<M> {
    el(unsafe { ffi::m3_divider(0) })
}
pub fn vertical_divider<M>() -> Element<M> {
    el(unsafe { ffi::m3_divider(1) })
}
/// A badge on the corner of `child`; `None` is a small dot.
pub fn badged<M>(child: impl Into<Element<M>>, count: Option<u32>) -> Element<M> {
    let n = count.map_or(-1, |c| c.min(i32::MAX as u32) as i32);
    el(unsafe { ffi::m3_badged(child.into().into_raw(), n) })
}
pub fn avatar<M>(initials: &str, size: f32) -> Element<M> {
    let s = cstr(initials);
    el(unsafe { ffi::m3_avatar(s.as_ptr(), size) })
}
pub fn list_subheader<M>(label: &str) -> Element<M> {
    let s = cstr(label);
    el(unsafe { ffi::m3_list_subheader(s.as_ptr()) })
}

/// See [`list_item`].
#[must_use]
pub struct ListItem<M> {
    headline: String,
    supporting: String,
    selected: bool,
    press: Option<ffi::Cb>,
    leading: Option<Element<M>>,
    trailing: Option<Element<M>>,
}
pub fn list_item<M>(headline: impl Into<String>) -> ListItem<M> {
    ListItem { headline: headline.into(), supporting: String::new(), selected: false, press: None, leading: None, trailing: None }
}
impl<M: Clone + 'static> ListItem<M> {
    pub fn supporting(mut self, s: impl Into<String>) -> Self {
        self.supporting = s.into();
        self
    }
    pub fn selected(mut self, v: bool) -> Self {
        self.selected = v;
        self
    }
    pub fn leading(mut self, e: impl Into<Element<M>>) -> Self {
        self.leading = Some(e.into());
        self
    }
    pub fn trailing(mut self, e: impl Into<Element<M>>) -> Self {
        self.trailing = Some(e.into());
        self
    }
    pub fn on_press(mut self, msg: M) -> Self {
        drop_cb(self.press.replace(on(msg)));
        self
    }
}
impl<M> From<ListItem<M>> for Element<M> {
    fn from(b: ListItem<M>) -> Self {
        let (h, s) = (cstr(&b.headline), cstr(&b.supporting));
        el(unsafe {
            ffi::m3_list_item(h.as_ptr(), s.as_ptr(), b.selected as i32, cb_ptr(&b.press), opt_raw(b.leading), opt_raw(b.trailing))
        })
    }
}

/// Frees a callback that was replaced before it reached C++.
fn drop_cb(c: Option<ffi::Cb>) {
    if let Some(ffi::Cb { data, drop: Some(d), .. }) = c {
        // SAFETY: the callback was never handed over, so we are its only owner.
        unsafe { d(data) }
    }
}

// ================================================================ surfaces
/// See [`surface`] and [`card`].
#[must_use]
pub struct Surface<M> {
    color: Color,
    corners: [f32; 4],
    press: Option<ffi::Cb>,
    child: Element<M>,
}
/// A filled container with rounded corners (surfaceContainer by default).
pub fn surface<M>(child: impl Into<Element<M>>) -> Surface<M> {
    Surface { color: Color::DEFAULT, corners: [12.0; 4], press: None, child: child.into() }
}
/// Corner radii of item `i` of `n` in a grouped list: large outside, small between items.
pub fn group_corners(i: usize, n: usize) -> [f32; 4] {
    let top = if i == 0 { 20.0 } else { 4.0 };
    let bottom = if i + 1 == n { 20.0 } else { 4.0 };
    [top, top, bottom, bottom]
}
impl<M: Clone + 'static> Surface<M> {
    pub fn color(mut self, c: Color) -> Self {
        self.color = c;
        self
    }
    pub fn corner(mut self, r: f32) -> Self {
        self.corners = [r; 4];
        self
    }
    /// Top-left, top-right, bottom-right, bottom-left.
    pub fn corners(mut self, c: [f32; 4]) -> Self {
        self.corners = c;
        self
    }
    pub fn on_press(mut self, msg: M) -> Self {
        drop_cb(self.press.replace(on(msg)));
        self
    }
}
impl<M> From<Surface<M>> for Element<M> {
    fn from(b: Surface<M>) -> Self {
        let [tl, tr, br, bl] = b.corners;
        el(unsafe { ffi::m3_surface(b.color.to_rgba(), tl, tr, br, bl, cb_ptr(&b.press), b.child.into_raw()) })
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum CardKind {
    Filled,
    Elevated,
    Outlined,
}
pub fn card<M>(kind: CardKind, child: impl Into<Element<M>>) -> Element<M> {
    el(unsafe { ffi::m3_card(kind as i32, null(), child.into().into_raw()) })
}
pub fn clickable_card<M: Clone + 'static>(kind: CardKind, child: impl Into<Element<M>>, msg: M) -> Element<M> {
    let cb = on(msg);
    el(unsafe { ffi::m3_card(kind as i32, &cb, child.into().into_raw()) })
}

// ================================================================ buttons
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Variant {
    Filled,
    Tonal,
    Elevated,
    Outlined,
    Text,
    Standard,
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Size {
    Xs,
    S,
    M,
    L,
    Xl,
}

macro_rules! variants {
    () => {
        pub fn variant(mut self, v: Variant) -> Self {
            self.variant = v;
            self
        }
        pub fn tonal(self) -> Self {
            self.variant(Variant::Tonal)
        }
        pub fn outlined(self) -> Self {
            self.variant(Variant::Outlined)
        }
        pub fn button_size(mut self, s: Size) -> Self {
            self.size = s;
            self
        }
    };
}

/// See [`button`] and [`toggle_button`].
#[must_use]
pub struct Button {
    label: String,
    icon: String,
    trailing: String,
    sublabel: String,
    variant: Variant,
    size: Size,
    enabled: bool,
    toggle: Option<bool>,
}
pub fn button(label: impl Into<String>) -> Button {
    Button {
        label: label.into(),
        icon: String::new(),
        trailing: String::new(),
        sublabel: String::new(),
        variant: Variant::Filled,
        size: Size::S,
        enabled: true,
        toggle: None,
    }
}
pub fn toggle_button(label: impl Into<String>, checked: bool) -> Button {
    Button { toggle: Some(checked), ..button(label) }
}
impl Button {
    variants!();
    pub fn icon(mut self, name: &str) -> Self {
        self.icon = name.into();
        self
    }
    pub fn trailing_icon(mut self, name: &str) -> Self {
        self.trailing = name.into();
        self
    }
    /// A second, smaller line.
    pub fn sublabel(mut self, s: impl Into<String>) -> Self {
        self.sublabel = s.into();
        self
    }
    pub fn text_style(self) -> Self {
        self.variant(Variant::Text)
    }
    pub fn enabled(mut self, v: bool) -> Self {
        self.enabled = v;
        self
    }

    fn build<M>(self, cb: Option<ffi::Cb>) -> Element<M> {
        let (l, i, t, s) = (cstr(&self.label), cstr(&self.icon), cstr(&self.trailing), cstr(&self.sublabel));
        let d = ffi::ButtonDesc {
            label: l.as_ptr(),
            icon: i.as_ptr(),
            trailing_icon: t.as_ptr(),
            sublabel: s.as_ptr(),
            variant: self.variant as i32,
            size: self.size as i32,
            enabled: self.enabled as i32,
            toggle: self.toggle.is_some() as i32,
            checked: self.toggle.unwrap_or(false) as i32,
            height: 0.0,
        };
        el(unsafe { ffi::m3_button(&d, cb_ptr(&cb)) })
    }
    /// Finishes a push button.
    pub fn on_press<M: Clone + 'static>(self, msg: M) -> Element<M> {
        self.build(Some(on(msg)))
    }
    /// Finishes a toggle button.
    pub fn on_toggle<M: 'static>(self, f: impl Fn(bool) -> M + 'static) -> Element<M> {
        self.build(Some(on_value(flag, f)))
    }
}
/// A button without a message does nothing when pressed.
impl<M> From<Button> for Element<M> {
    fn from(b: Button) -> Self {
        b.build(None)
    }
}

/// See [`icon_button`].
#[must_use]
pub struct IconButton {
    icon: String,
    variant: Variant,
    size: Size,
}
pub fn icon_button(icon: &str) -> IconButton {
    IconButton { icon: icon.into(), variant: Variant::Standard, size: Size::S }
}
impl IconButton {
    variants!();
    pub fn on_press<M: Clone + 'static>(self, msg: M) -> Element<M> {
        let i = cstr(&self.icon);
        let cb = on(msg);
        el(unsafe { ffi::m3_icon_button(i.as_ptr(), self.variant as i32, self.size as i32, 0, 0, &cb) })
    }
    pub fn on_toggle<M: 'static>(self, checked: bool, f: impl Fn(bool) -> M + 'static) -> Element<M> {
        let i = cstr(&self.icon);
        let cb = on_value(flag, f);
        el(unsafe { ffi::m3_icon_button(i.as_ptr(), self.variant as i32, self.size as i32, 1, checked as i32, &cb) })
    }
}

/// Buttons that react to each other's presses.
pub fn button_group<M>(buttons: Vec<Element<M>>) -> Element<M> {
    group(0, buttons)
}
/// A segmented control. Only pass buttons made with [`button`] or [`toggle_button`].
pub fn connected_group<M>(buttons: Vec<Element<M>>) -> Element<M> {
    group(1, buttons)
}
fn group<M>(connected: i32, buttons: Vec<Element<M>>) -> Element<M> {
    let k = raws(buttons);
    el(unsafe { ffi::m3_button_group(connected, k.as_ptr(), k.len()) })
}
pub fn split_button<M: Clone + 'static>(label: &str, icon: &str, menu_open: bool, press: M, menu: M) -> Element<M> {
    let (l, i) = (cstr(label), cstr(icon));
    let (a, b) = (on(press), on(menu));
    el(unsafe { ffi::m3_split_button(l.as_ptr(), i.as_ptr(), menu_open as i32, &a, &b) })
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum FabSize {
    Small,
    Medium,
    Large,
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum FabColor {
    Primary,
    Secondary,
    Tertiary,
    Surface,
    Filled,
}
pub fn fab<M: Clone + 'static>(icon: &str, size: FabSize, color: FabColor, msg: M) -> Element<M> {
    let i = cstr(icon);
    let cb = on(msg);
    el(unsafe { ffi::m3_fab(i.as_ptr(), null(), size as i32, color as i32, 1, &cb) })
}
pub fn extended_fab<M: Clone + 'static>(icon: &str, label: &str, expanded: bool, msg: M) -> Element<M> {
    let (i, l) = (cstr(icon), cstr(label));
    let cb = on(msg);
    el(unsafe { ffi::m3_fab(i.as_ptr(), l.as_ptr(), 1, 0, expanded as i32, &cb) })
}

// ================================================================ selection
pub fn switch<M: 'static>(checked: bool, f: impl Fn(bool) -> M + 'static) -> Element<M> {
    let cb = on_value(flag, f);
    el(unsafe { ffi::m3_switch(checked as i32, &cb) })
}
pub fn checkbox<M: 'static>(checked: bool, f: impl Fn(bool) -> M + 'static) -> Element<M> {
    let cb = on_value(flag, f);
    el(unsafe { ffi::m3_checkbox(checked as i32, 0, &cb) })
}
/// Checkbox with a third "partly checked" state.
pub fn tristate_checkbox<M: 'static>(checked: bool, indeterminate: bool, f: impl Fn(bool) -> M + 'static) -> Element<M> {
    let cb = on_value(flag, f);
    el(unsafe { ffi::m3_checkbox(checked as i32, indeterminate as i32, &cb) })
}
pub fn radio<M: Clone + 'static>(selected: bool, msg: M) -> Element<M> {
    let cb = on(msg);
    el(unsafe { ffi::m3_radio(selected as i32, &cb) })
}
/// `steps` > 0 makes the slider discrete.
pub fn slider<M: 'static>(value: f32, range: std::ops::RangeInclusive<f32>, steps: u32, f: impl Fn(f32) -> M + 'static) -> Element<M> {
    let cb = on_value(|v| v.f, f);
    el(unsafe { ffi::m3_slider(value, *range.start(), *range.end(), steps.min(10_000) as i32, &cb) })
}
pub fn range_slider<M: 'static>(
    values: (f32, f32),
    range: std::ops::RangeInclusive<f32>,
    steps: u32,
    f: impl Fn(f32, f32) -> M + 'static,
) -> Element<M> {
    let cb = callback(move |v| emit(f(v.f, v.g)));
    el(unsafe { ffi::m3_range_slider(values.0, values.1, *range.start(), *range.end(), steps.min(10_000) as i32, &cb) })
}

fn chip<M>(kind: i32, label: &str, icon: &str, selected: bool, cb: ffi::Cb) -> Element<M> {
    let (l, i) = (cstr(label), cstr(icon));
    el(unsafe { ffi::m3_chip(kind, l.as_ptr(), i.as_ptr(), selected as i32, &cb) })
}
pub fn assist_chip<M: Clone + 'static>(label: &str, icon: &str, msg: M) -> Element<M> {
    chip(0, label, icon, false, on(msg))
}
pub fn filter_chip<M: 'static>(label: &str, selected: bool, f: impl Fn(bool) -> M + 'static) -> Element<M> {
    chip(1, label, "", selected, on_value(flag, f))
}
/// A removable chip.
pub fn input_chip<M: Clone + 'static>(label: &str, icon: &str, remove: M) -> Element<M> {
    chip(2, label, icon, false, on(remove))
}
pub fn suggestion_chip<M: Clone + 'static>(label: &str, msg: M) -> Element<M> {
    chip(3, label, "", false, on(msg))
}

fn tab_row<M: 'static>(
    tabs: &[(&str, &str)],
    selected: usize,
    scrollable: bool,
    f: impl Fn(usize) -> M + 'static,
) -> Element<M> {
    let it = items(tabs.iter().map(|(l, i)| (l.to_string(), i.to_string(), String::new(), 0)));
    let cb = on_value(index, f);
    el(unsafe { ffi::m3_tabs(it.raw.as_ptr(), it.raw.len(), selected as i32, 0, scrollable as i32, &cb) })
}
/// Tabs given as `(label, icon)`; use `""` for no icon.
pub fn tabs<M: 'static>(list: &[(&str, &str)], selected: usize, f: impl Fn(usize) -> M + 'static) -> Element<M> {
    tab_row(list, selected, false, f)
}
pub fn scrollable_tabs<M: 'static>(list: &[(&str, &str)], selected: usize, f: impl Fn(usize) -> M + 'static) -> Element<M> {
    tab_row(list, selected, true, f)
}
fn navigation<M: 'static>(list: &[(&str, &str)], selected: usize, rail: bool, f: impl Fn(usize) -> M + 'static) -> Element<M> {
    let it = items(list.iter().map(|(i, l)| (i.to_string(), l.to_string(), String::new(), 0)));
    let cb = on_value(index, f);
    el(unsafe { ffi::m3_navigation(it.raw.as_ptr(), it.raw.len(), selected as i32, rail as i32, &cb) })
}
/// Bottom navigation; items are `(icon, label)`.
pub fn navigation_bar<M: 'static>(list: &[(&str, &str)], selected: usize, f: impl Fn(usize) -> M + 'static) -> Element<M> {
    navigation(list, selected, false, f)
}
/// Side navigation; items are `(icon, label)`.
pub fn navigation_rail<M: 'static>(list: &[(&str, &str)], selected: usize, f: impl Fn(usize) -> M + 'static) -> Element<M> {
    navigation(list, selected, true, f)
}
/// An exposed dropdown menu. `set_open` is emitted when the menu wants to open or close.
pub fn dropdown<M: 'static>(
    label: &str,
    value: &str,
    options: &[&str],
    open: bool,
    set_open: impl Fn(bool) -> M + 'static,
    pick: impl Fn(usize) -> M + 'static,
) -> Element<M> {
    let (l, v) = (cstr(label), cstr(value));
    let owned: Vec<CString> = options.iter().map(|o| cstr(o)).collect();
    let ptrs: Vec<*const c_char> = owned.iter().map(|o| o.as_ptr()).collect();
    let (a, b) = (on_value(flag, set_open), on_value(index, pick));
    el(unsafe { ffi::m3_dropdown(l.as_ptr(), v.as_ptr(), ptrs.as_ptr(), ptrs.len(), open as i32, &a, &b) })
}

// ================================================================ text input
/// See [`text_field`] and [`text_area`].
#[must_use]
pub struct TextField<M> {
    value: String,
    label: String,
    placeholder: String,
    supporting: String,
    leading: String,
    trailing: String,
    outlined: bool,
    error: bool,
    enabled: bool,
    password: bool,
    read_only: bool,
    rows: u32,
    change: Option<ffi::Cb>,
    submit: Option<ffi::Cb>,
    trailing_press: Option<ffi::Cb>,
    _message: std::marker::PhantomData<fn() -> M>,
}
/// A single-line field. The value is controlled: store what [`TextField::on_input`] sends you.
pub fn text_field<M>(label: &str, value: &str) -> TextField<M> {
    TextField {
        value: value.into(),
        label: label.into(),
        placeholder: String::new(),
        supporting: String::new(),
        leading: String::new(),
        trailing: String::new(),
        outlined: true,
        error: false,
        enabled: true,
        password: false,
        read_only: false,
        rows: 0,
        change: None,
        submit: None,
        trailing_press: None,
        _message: std::marker::PhantomData,
    }
}
/// A multi-line field showing `rows` lines.
pub fn text_area<M>(label: &str, value: &str, rows: u32) -> TextField<M> {
    TextField { rows: rows.clamp(1, 1000), ..text_field(label, value) }
}
macro_rules! setters {
    ($($name:ident: $field:ident),*) => { $(pub fn $name(mut self, s: impl Into<String>) -> Self { self.$field = s.into(); self })* };
}
macro_rules! flags {
    ($($name:ident: $field:ident),*) => { $(pub fn $name(mut self, v: bool) -> Self { self.$field = v; self })* };
}
impl<M: Clone + 'static> TextField<M> {
    setters!(placeholder: placeholder, supporting: supporting, leading_icon: leading, trailing_icon: trailing);
    flags!(outlined: outlined, error: error, enabled: enabled, password: password, read_only: read_only);
    pub fn on_input(mut self, f: impl Fn(String) -> M + 'static) -> Self {
        drop_cb(self.change.replace(on_value(string_of, f)));
        self
    }
    /// Enter in a single-line field.
    pub fn on_submit(mut self, msg: M) -> Self {
        drop_cb(self.submit.replace(on(msg)));
        self
    }
    pub fn on_trailing_press(mut self, msg: M) -> Self {
        drop_cb(self.trailing_press.replace(on(msg)));
        self
    }
}
impl<M> From<TextField<M>> for Element<M> {
    fn from(f: TextField<M>) -> Self {
        let (v, l, p, s, a, b) =
            (cstr(&f.value), cstr(&f.label), cstr(&f.placeholder), cstr(&f.supporting), cstr(&f.leading), cstr(&f.trailing));
        let d = ffi::FieldDesc {
            value: v.as_ptr(),
            label: l.as_ptr(),
            placeholder: p.as_ptr(),
            supporting: s.as_ptr(),
            leading_icon: a.as_ptr(),
            trailing_icon: b.as_ptr(),
            outlined: f.outlined as i32,
            error: f.error as i32,
            enabled: f.enabled as i32,
            password: f.password as i32,
            read_only: f.read_only as i32,
            rows: f.rows as i32,
        };
        el(unsafe { ffi::m3_text_field(&d, cb_ptr(&f.change), cb_ptr(&f.submit), cb_ptr(&f.trailing_press)) })
    }
}

// ================================================================ progress
/// `None` is indeterminate; otherwise `0.0..=1.0`.
pub fn linear_progress<M>(value: Option<f32>, wavy: bool) -> Element<M> {
    el(unsafe { ffi::m3_progress(0, value.map_or(-1.0, |v| v.clamp(0.0, 1.0)), wavy as i32) })
}
pub fn circular_progress<M>(value: Option<f32>, wavy: bool) -> Element<M> {
    el(unsafe { ffi::m3_progress(1, value.map_or(-1.0, |v| v.clamp(0.0, 1.0)), wavy as i32) })
}
/// The morphing Expressive loading indicator.
pub fn loading_indicator<M>(contained: bool, size: f32) -> Element<M> {
    el(unsafe { ffi::m3_loading(contained as i32, size, -1.0) })
}
/// Determinate loading indicator: the circle turns into a soft burst as `progress` goes 0..1.
pub fn loading_progress<M>(contained: bool, size: f32, progress: f32) -> Element<M> {
    el(unsafe { ffi::m3_loading(contained as i32, size, progress.clamp(0.0, 1.0)) })
}

// ================================================================ table, tree, accordion, search, carousel, toolbars
/// A column of [`table`]: title, fixed width or `None` to share the rest, right-aligned for numbers.
#[derive(Clone, Debug)]
pub struct TableColumn {
    pub title: String,
    pub width: Option<f32>,
    pub numeric: bool,
}
pub fn table_column(title: impl Into<String>) -> TableColumn {
    TableColumn { title: title.into(), width: None, numeric: false }
}
impl TableColumn {
    pub fn width(mut self, w: f32) -> Self {
        self.width = Some(w);
        self
    }
    pub fn numeric(mut self) -> Self {
        self.numeric = true;
        self
    }
}

struct Cells {
    text: Box<dyn Fn(usize, usize) -> String>,
    last: std::cell::RefCell<CString>,
}
unsafe extern "C" fn table_cell(data: *mut c_void, row: std::os::raw::c_int, col: std::os::raw::c_int) -> *const c_char {
    // SAFETY: `data` is the Box<Cells> made in `table`, alive until `table_drop`.
    let cells = unsafe { &*(data as *const Cells) };
    let Ok(s) = catch_unwind(AssertUnwindSafe(|| (cells.text)(row as usize, col as usize))) else { std::process::abort() };
    let mut last = cells.last.borrow_mut();
    *last = cstr(&s);
    last.as_ptr()
}
unsafe extern "C" fn table_drop(data: *mut c_void) {
    // SAFETY: called exactly once by C++.
    drop(unsafe { Box::from_raw(data as *mut Cells) });
}
/// A virtualised data table. `cell(row, column)` is only called for visible rows; `sort` is `(column, ascending)`.
#[allow(clippy::too_many_arguments)]
pub fn table<M: 'static>(
    columns: &[TableColumn],
    rows: usize,
    cell: impl Fn(usize, usize) -> String + 'static,
    selected: Option<usize>,
    sort: Option<(usize, bool)>,
    on_select: impl Fn(usize) -> M + 'static,
    on_sort: impl Fn(usize) -> M + 'static,
) -> Element<M> {
    let it = items(columns.iter().map(|c| (c.title.clone(), String::new(), String::new(), c.numeric as i32)));
    let widths: Vec<f32> = columns.iter().map(|c| c.width.unwrap_or(-1.0)).collect();
    let data = Box::into_raw(Box::new(Cells { text: Box::new(cell), last: Default::default() }));
    let (a, b) = (on_value(index, on_select), on_value(index, on_sort));
    let (col, asc) = sort.map_or((-1, true), |(c, asc)| (c as i32, asc));
    el(unsafe {
        ffi::m3_table(it.raw.as_ptr(), widths.as_ptr(), widths.len(), rows.min(i32::MAX as usize) as i32, data as *mut c_void,
                      table_cell, table_drop, selected.map_or(-1, |s| s as i32), col, asc as i32, &a, &b)
    })
}

/// One line of a [`tree`], listed depth-first.
#[derive(Clone, Debug)]
pub struct TreeNode {
    pub id: i32,
    pub depth: usize,
    pub label: String,
    pub icon: String,
}
/// A tree view. Keep `expanded` in your state and flip the id when `on_toggle` fires.
pub fn tree<M: 'static>(
    nodes: &[TreeNode],
    expanded: &[i32],
    selected: Option<i32>,
    on_select: impl Fn(i32) -> M + 'static,
    on_toggle: impl Fn(i32) -> M + 'static,
) -> Element<M> {
    let it = items(nodes.iter().map(|n| (n.label.clone(), n.icon.clone(), String::new(), n.depth as i32)));
    let ids: Vec<i32> = nodes.iter().map(|n| n.id).collect();
    let (a, b) = (on_value(|v| v.i, on_select), on_value(|v| v.i, on_toggle));
    el(unsafe {
        ffi::m3_tree(it.raw.as_ptr(), ids.as_ptr(), ids.len(), expanded.as_ptr(), expanded.len(), selected.unwrap_or(-1), &a, &b)
    })
}
/// Wraps a scrolling list: drag it down from the top to emit `refresh`; keep `refreshing` true while you load.
pub fn pull_to_refresh<M: Clone + 'static>(refreshing: bool, refresh: M, content: impl Into<Element<M>>) -> Element<M> {
    let cb = on(refresh);
    el(unsafe { ffi::m3_pull_to_refresh(refreshing as i32, &cb, content.into().into_raw()) })
}
/// A titled section that expands and collapses.
pub fn accordion<M: Clone + 'static>(title: &str, open: bool, toggle: M, content: impl Into<Element<M>>) -> Element<M> {
    let t = cstr(title);
    let cb = on(toggle);
    el(unsafe { ffi::m3_accordion(t.as_ptr(), open as i32, &cb, content.into().into_raw()) })
}
pub fn search_bar<M: Clone + 'static>(query: &str, placeholder: &str, on_change: impl Fn(String) -> M + 'static, submit: M) -> Element<M> {
    let (q, p) = (cstr(query), cstr(placeholder));
    let (a, b) = (on_value(string_of, on_change), on(submit));
    el(unsafe { ffi::m3_search_bar(q.as_ptr(), p.as_ptr(), &a, &b) })
}
#[derive(Clone, Copy, Debug)]
pub enum CarouselKind {
    MultiBrowse,
    Uncontained,
    Hero,
}
/// Items are `(image path or "", title, subtitle, colour as 0xRRGGBBAA or 0)`.
pub fn carousel<M: 'static>(list: &[(&str, &str, &str, u32)], kind: CarouselKind, height: f32, f: impl Fn(usize) -> M + 'static) -> Element<M> {
    let it = items(list.iter().map(|(a, b, c, color)| (a.to_string(), b.to_string(), c.to_string(), *color as i32)));
    let cb = on_value(index, f);
    el(unsafe { ffi::m3_carousel(it.raw.as_ptr(), it.raw.len(), kind as i32, height, &cb) })
}
pub fn floating_toolbar<M>(kids: Vec<Element<M>>, vibrant: bool, vertical: bool) -> Element<M> {
    let k = raws(kids);
    el(unsafe { ffi::m3_toolbar(k.as_ptr(), k.len(), 0, vibrant as i32, vertical as i32) })
}
pub fn docked_toolbar<M>(kids: Vec<Element<M>>) -> Element<M> {
    let k = raws(kids);
    el(unsafe { ffi::m3_toolbar(k.as_ptr(), k.len(), 1, 0, 0) })
}
/// `actions` are icon names; `fab` may be `None`.
pub fn bottom_app_bar<M: 'static>(actions: &[&str], f: impl Fn(usize) -> M + 'static, fab: Option<Element<M>>) -> Element<M> {
    let it = items(actions.iter().map(|i| (i.to_string(), String::new(), String::new(), 0)));
    let cb = on_value(index, f);
    el(unsafe { ffi::m3_bottom_app_bar(it.raw.as_ptr(), it.raw.len(), &cb, opt_raw(fab)) })
}

// ================================================================ overlays (put them into a `stack!`)
pub fn dialog<M: Clone + 'static>(open: bool, dismiss: M, content: impl Into<Element<M>>) -> Element<M> {
    let cb = on(dismiss);
    el(unsafe { ffi::m3_dialog(open as i32, &cb, content.into().into_raw()) })
}
/// Title, message and two actions.
#[allow(clippy::too_many_arguments)]
pub fn alert_dialog<M: Clone + 'static>(
    open: bool,
    title: &str,
    message: &str,
    confirm_label: &str,
    confirm: M,
    dismiss_label: &str,
    dismiss: M,
) -> Element<M> {
    let (t, m, c, d, i) = (cstr(title), cstr(message), cstr(confirm_label), cstr(dismiss_label), cstr(""));
    let (a, b) = (on(confirm), on(dismiss));
    el(unsafe { ffi::m3_alert_dialog(open as i32, t.as_ptr(), m.as_ptr(), c.as_ptr(), d.as_ptr(), i.as_ptr(), &a, &b) })
}
pub fn bottom_sheet<M: Clone + 'static>(open: bool, dismiss: M, content: impl Into<Element<M>>) -> Element<M> {
    let cb = on(dismiss);
    el(unsafe { ffi::m3_bottom_sheet(open as i32, &cb, content.into().into_raw()) })
}
/// `action` is `(label, message)`. `dismiss` arrives after the timeout or a press on the action.
pub fn snackbar<M: Clone + 'static>(open: bool, message: &str, action: Option<(&str, M)>, dismiss: M) -> Element<M> {
    let (label, press) = match action {
        Some((l, m)) => (l, Some(on(m))),
        None => ("", None),
    };
    let (m, l) = (cstr(message), cstr(label));
    let d = on(dismiss);
    el(unsafe { ffi::m3_snackbar(open as i32, m.as_ptr(), l.as_ptr(), cb_ptr(&press), &d) })
}

/// One row of a [`menu`].
#[derive(Clone, Debug, Default)]
pub struct MenuItem {
    pub label: String,
    pub icon: String,
    /// Shortcut hint on the right.
    pub trailing: String,
    pub disabled: bool,
    pub divider: bool,
}
impl MenuItem {
    pub fn new(label: impl Into<String>, icon: impl Into<String>) -> Self {
        MenuItem { label: label.into(), icon: icon.into(), ..Default::default() }
    }
    pub fn divider() -> Self {
        MenuItem { divider: true, ..Default::default() }
    }
}
/// A popup menu below its parent: `stack![button, menu(..)]`.
pub fn menu<M: Clone + 'static>(open: bool, list: &[MenuItem], pick: impl Fn(usize) -> M + 'static, dismiss: M) -> Element<M> {
    let it = items(list.iter().map(|m| {
        (m.label.clone(), m.icon.clone(), m.trailing.clone(), m.disabled as i32 | (m.divider as i32) << 1)
    }));
    let (a, b) = (on_value(index, pick), on(dismiss));
    el(unsafe { ffi::m3_menu(open as i32, it.raw.as_ptr(), it.raw.len(), &a, &b) })
}
/// Hover tooltip for its parent: `stack![icon_button(..), tooltip("..")]`.
pub fn tooltip<M>(label: &str) -> Element<M> {
    let s = cstr(label);
    el(unsafe { ffi::m3_tooltip(s.as_ptr()) })
}
pub fn modal_drawer<M: Clone + 'static>(open: bool, dismiss: M, content: impl Into<Element<M>>) -> Element<M> {
    let cb = on(dismiss);
    el(unsafe { ffi::m3_modal_drawer(open as i32, &cb, content.into().into_raw()) })
}
pub fn side_sheet<M: Clone + 'static>(open: bool, dismiss: M, content: impl Into<Element<M>>) -> Element<M> {
    let cb = on(dismiss);
    el(unsafe { ffi::m3_side_sheet(open as i32, &cb, content.into().into_raw()) })
}

// ================================================================ bars and pickers
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum BarKind {
    Small,
    CenterAligned,
    Medium,
    Large,
}
/// A top app bar. `nav` is `(icon, message)`, actions are `(icon, message)`.
pub fn top_app_bar<M: Clone + 'static>(
    title: &str,
    subtitle: &str,
    kind: BarKind,
    nav: Option<(&str, M)>,
    actions: &[(&str, M)],
) -> Element<M> {
    let (icon, press) = match nav {
        Some((i, m)) => (i, Some(on(m))),
        None => ("", None),
    };
    let (t, s, n) = (cstr(title), cstr(subtitle), cstr(icon));
    let it = items(actions.iter().map(|(i, _)| (i.to_string(), String::new(), String::new(), 0)));
    let msgs: Vec<M> = actions.iter().map(|(_, m)| m.clone()).collect();
    let act = callback(move |v| {
        if let Some(m) = msgs.get(index(v)) {
            emit(m.clone())
        }
    });
    el(unsafe {
        ffi::m3_top_app_bar(t.as_ptr(), s.as_ptr(), kind as i32, n.as_ptr(), cb_ptr(&press), it.raw.as_ptr(), it.raw.len(), &act)
    })
}
/// Year, month (1-12), day.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Date {
    pub year: i32,
    pub month: u32,
    pub day: u32,
}
pub fn date_picker<M: 'static>(selected: Date, f: impl Fn(Date) -> M + 'static) -> Element<M> {
    let cb = on_value(|v| Date { year: v.i / 10000, month: (v.i / 100 % 100) as u32, day: (v.i % 100) as u32 }, f);
    el(unsafe { ffi::m3_date_picker(selected.year, selected.month.clamp(1, 12) as i32, selected.day.clamp(1, 31) as i32, &cb) })
}
pub fn time_picker<M: 'static>(hour: u32, minute: u32, is_24h: bool, f: impl Fn(u32, u32) -> M + 'static) -> Element<M> {
    let cb = callback(move |v| emit(f(v.i.max(0) as u32, v.j.max(0) as u32)));
    el(unsafe { ffi::m3_time_picker(hour.min(23) as i32, minute.min(59) as i32, is_24h as i32, &cb) })
}

// ================================================================ custom drawing
/// Drawing surface handed to a [`canvas`] closure. Coordinates are local to the element, in dp.
pub struct Painter {
    raw: *mut ffi::RawPainter,
}
impl Painter {
    pub fn rect(&mut self, x: f32, y: f32, w: f32, h: f32, radius: f32, color: Color) {
        // SAFETY (all methods): `raw` is valid for the duration of the paint callback.
        unsafe { ffi::m3_paint_rect(self.raw, x, y, w, h, radius, color.to_rgba()) }
    }
    pub fn circle(&mut self, cx: f32, cy: f32, r: f32, color: Color) {
        unsafe { ffi::m3_paint_circle(self.raw, cx, cy, r, color.to_rgba()) }
    }
    /// A stroked polyline through `points`.
    pub fn line(&mut self, points: &[(f32, f32)], width: f32, color: Color) {
        let xy: Vec<f32> = points.iter().flat_map(|p| [p.0, p.1]).collect();
        unsafe { ffi::m3_paint_line(self.raw, xy.as_ptr(), points.len(), width, color.to_rgba()) }
    }
    /// A filled polygon.
    pub fn polygon(&mut self, points: &[(f32, f32)], color: Color) {
        let xy: Vec<f32> = points.iter().flat_map(|p| [p.0, p.1]).collect();
        unsafe { ffi::m3_paint_polygon(self.raw, xy.as_ptr(), points.len(), color.to_rgba()) }
    }
    /// A stroked arc; angles in radians, clockwise from 3 o'clock.
    pub fn arc(&mut self, cx: f32, cy: f32, r: f32, start: f32, sweep: f32, width: f32, color: Color) {
        unsafe { ffi::m3_paint_arc(self.raw, cx, cy, r, start, sweep, width, color.to_rgba()) }
    }
    pub fn shape(&mut self, shape: Shape, x: f32, y: f32, w: f32, h: f32, color: Color) {
        unsafe { ffi::m3_paint_shape(self.raw, shape as i32, x, y, w, h, color.to_rgba()) }
    }
    /// Draws one line of text; `y` is the baseline.
    pub fn text(&mut self, s: &str, x: f32, y: f32, size: f32, weight: f32, color: Color) {
        let s = cstr(s);
        unsafe { ffi::m3_paint_text(self.raw, s.as_ptr(), x, y, size, weight, color.to_rgba()) }
    }
    pub fn text_width(&mut self, s: &str, size: f32, weight: f32) -> f32 {
        let s = cstr(s);
        unsafe { ffi::m3_paint_text_width(self.raw, s.as_ptr(), size, weight) }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Pointer {
    Down,
    Drag,
    Up,
}
type PaintFn = Box<dyn Fn(&mut Painter, f32, f32)>;
unsafe extern "C" fn paint_trampoline(data: *mut c_void, p: *mut ffi::RawPainter, w: f32, h: f32) {
    // SAFETY: `data` is the Box<PaintFn> owned by the canvas widget.
    let f = unsafe { &*(data as *const PaintFn) };
    if catch_unwind(AssertUnwindSafe(|| f(&mut Painter { raw: p }, w, h))).is_err() {
        std::process::abort();
    }
}
unsafe extern "C" fn drop_paint(data: *mut c_void) {
    // SAFETY: called once by C++ for the box created in `Canvas::build`.
    drop(unsafe { Box::from_raw(data as *mut PaintFn) });
}

/// A custom-drawn element, see [`canvas`].
#[must_use]
pub struct Canvas {
    width: f32,
    height: f32,
    paint: PaintFn,
}
/// Your own drawing, full width and `height` tall. `paint` gets the painter and the final size.
pub fn canvas(height: f32, paint: impl Fn(&mut Painter, f32, f32) + 'static) -> Canvas {
    Canvas { width: 0.0, height, paint: Box::new(paint) }
}
impl Canvas {
    /// Fixed width instead of filling the available space.
    pub fn fixed_width(mut self, w: f32) -> Self {
        self.width = w;
        self
    }
    fn build<M>(self, cb: Option<ffi::Cb>) -> Element<M> {
        let data: *mut PaintFn = Box::into_raw(Box::new(self.paint));
        el(unsafe {
            ffi::m3_canvas(self.width, self.height, data as *mut c_void, paint_trampoline, drop_paint, cb_ptr(&cb))
        })
    }
    /// Press, drag and release with coordinates inside the canvas.
    pub fn on_pointer<M: 'static>(self, f: impl Fn(Pointer, f32, f32) -> M + 'static) -> Element<M> {
        let cb = callback(move |v| {
            let kind = match v.i {
                0 => Pointer::Down,
                1 => Pointer::Drag,
                _ => Pointer::Up,
            };
            emit(f(kind, v.f, v.g))
        });
        self.build(Some(cb))
    }
}
impl<M> From<Canvas> for Element<M> {
    fn from(c: Canvas) -> Self {
        c.build(None)
    }
}
