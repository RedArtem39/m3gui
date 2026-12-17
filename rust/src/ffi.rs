//! Raw bindings to `src/capi/m3c.h`. Not part of the public API.
use std::os::raw::{c_char, c_float, c_int, c_void};

#[repr(C)]
pub struct RawElement {
    _p: [u8; 0],
}
#[repr(C)]
pub struct RawApp {
    _p: [u8; 0],
}
#[repr(C)]
pub struct RawPainter {
    _p: [u8; 0],
}

#[repr(C)]
pub struct Value {
    pub i: c_int,
    pub j: c_int,
    pub f: c_float,
    pub g: c_float,
    pub s: *const c_char,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Cb {
    pub data: *mut c_void,
    pub call: Option<unsafe extern "C" fn(*mut c_void, *const Value)>,
    pub drop: Option<unsafe extern "C" fn(*mut c_void)>,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Item {
    pub a: *const c_char,
    pub b: *const c_char,
    pub c: *const c_char,
    pub flags: c_int,
}

#[repr(C)]
pub struct ButtonDesc {
    pub label: *const c_char,
    pub icon: *const c_char,
    pub trailing_icon: *const c_char,
    pub sublabel: *const c_char,
    pub variant: c_int,
    pub size: c_int,
    pub enabled: c_int,
    pub toggle: c_int,
    pub checked: c_int,
    pub height: c_float,
}

#[repr(C)]
pub struct FieldDesc {
    pub value: *const c_char,
    pub label: *const c_char,
    pub placeholder: *const c_char,
    pub supporting: *const c_char,
    pub leading_icon: *const c_char,
    pub trailing_icon: *const c_char,
    pub outlined: c_int,
    pub error: c_int,
    pub enabled: c_int,
    pub password: c_int,
    pub read_only: c_int,
    pub rows: c_int,
}

type E = *mut RawElement;
type CB = *const Cb;
type S = *const c_char;

extern "C" {
    pub fn m3_app_new(title: S, app_id: S, width: c_int, height: c_int) -> *mut RawApp;
    pub fn m3_app_run(app: *mut RawApp, data: *mut c_void, view: unsafe extern "C" fn(*mut c_void) -> E);
    pub fn m3_app_free(app: *mut RawApp);
    pub fn m3_app_wake(app: *mut RawApp);
    pub fn m3_app_invalidate(app: *mut RawApp);
    pub fn m3_app_quit(app: *mut RawApp);
    pub fn m3_app_size(app: *mut RawApp, w: *mut c_float, h: *mut c_float);
    pub fn m3_app_set_clipboard(app: *mut RawApp, s: S);
    pub fn m3_app_clipboard(app: *mut RawApp) -> *mut c_char;
    pub fn m3_app_set_script_hook(app: *mut RawApp, data: *mut c_void, hook: unsafe extern "C" fn(*mut c_void, S, S));
    pub fn m3_string_free(s: *mut c_char);
    pub fn m3_open_url(url: S);

    pub fn m3_theme_set_dark(dark: c_int);
    pub fn m3_theme_is_dark() -> c_int;
    pub fn m3_theme_color(role: c_int) -> u32;
    pub fn m3_theme_set_color(role: c_int, rgba: u32);

    pub fn m3_element_free(e: E);
    pub fn m3_padding(e: E, l: c_float, t: c_float, r: c_float, b: c_float);
    pub fn m3_width(e: E, w: c_float);
    pub fn m3_height(e: E, h: c_float);
    pub fn m3_fill_width(e: E);
    pub fn m3_fill_height(e: E);
    pub fn m3_flex(e: E, w: c_float);
    pub fn m3_align(e: E, a: c_int);
    pub fn m3_key(e: E, k: S);

    pub fn m3_flex_box(vertical: c_int, kids: *const E, n: usize, spacing: c_float, cross: c_int, arrange: c_int) -> E;
    pub fn m3_box(kids: *const E, n: usize, h: c_int, v: c_int) -> E;
    pub fn m3_scroll(child: E, horizontal: c_int) -> E;
    pub fn m3_spacer(w: c_float, h: c_float) -> E;
    pub fn m3_wrap(kids: *const E, n: usize, spacing: c_float, run: c_float) -> E;
    pub fn m3_grid(columns: c_int, kids: *const E, n: usize, spacing: c_float) -> E;
    pub fn m3_lazy_list(
        count: c_int,
        item_height: c_float,
        data: *mut c_void,
        builder: unsafe extern "C" fn(*mut c_void, c_int) -> E,
        drop: unsafe extern "C" fn(*mut c_void),
    ) -> E;
    pub fn m3_expandable(open: c_int, content: E) -> E;

    pub fn m3_text(s: S, role: c_int, emph: c_int, color: u32, centered: c_int) -> E;
    pub fn m3_icon(name: S, size: c_float, color: u32, fill: c_float) -> E;
    pub fn m3_image(path: S, fit: c_int, corner: c_float) -> E;
    pub fn m3_shape(shape: c_int, size: c_float, color: u32, child: E) -> E;
    pub fn m3_divider(vertical: c_int) -> E;
    pub fn m3_badged(child: E, count: c_int) -> E;
    pub fn m3_avatar(text: S, size: c_float) -> E;
    pub fn m3_list_subheader(text: S) -> E;
    pub fn m3_list_item(headline: S, supporting: S, selected: c_int, on_click: CB, leading: E, trailing: E) -> E;

    pub fn m3_surface(color: u32, tl: c_float, tr: c_float, br: c_float, bl: c_float, on_click: CB, child: E) -> E;
    pub fn m3_card(kind: c_int, on_click: CB, child: E) -> E;

    pub fn m3_button(d: *const ButtonDesc, on_click: CB) -> E;
    pub fn m3_icon_button(icon: S, variant: c_int, size: c_int, toggle: c_int, checked: c_int, on_click: CB) -> E;
    pub fn m3_button_group(connected: c_int, buttons: *const E, n: usize) -> E;
    pub fn m3_split_button(label: S, icon: S, menu_open: c_int, on_click: CB, on_menu: CB) -> E;
    pub fn m3_fab(icon: S, label: S, size: c_int, color: c_int, expanded: c_int, on_click: CB) -> E;

    pub fn m3_switch(checked: c_int, cb: CB) -> E;
    pub fn m3_checkbox(checked: c_int, indeterminate: c_int, cb: CB) -> E;
    pub fn m3_radio(selected: c_int, cb: CB) -> E;
    pub fn m3_slider(value: c_float, min: c_float, max: c_float, steps: c_int, cb: CB) -> E;
    pub fn m3_range_slider(lo: c_float, hi: c_float, min: c_float, max: c_float, steps: c_int, cb: CB) -> E;
    pub fn m3_chip(kind: c_int, label: S, icon: S, selected: c_int, cb: CB) -> E;
    pub fn m3_tabs(tabs: *const Item, n: usize, selected: c_int, secondary: c_int, scrollable: c_int, cb: CB) -> E;
    pub fn m3_navigation(items: *const Item, n: usize, selected: c_int, rail: c_int, cb: CB) -> E;
    pub fn m3_dropdown(label: S, value: S, items: *const S, n: usize, open: c_int, on_open: CB, on_select: CB) -> E;

    pub fn m3_text_field(d: *const FieldDesc, on_change: CB, on_submit: CB, on_trailing: CB) -> E;

    pub fn m3_progress(circular: c_int, value: c_float, wavy: c_int) -> E;
    pub fn m3_loading(contained: c_int, size: c_float, progress: c_float) -> E;
    pub fn m3_table(columns: *const Item, widths: *const c_float, ncols: usize, rows: c_int, data: *mut c_void,
                    cell: unsafe extern "C" fn(*mut c_void, c_int, c_int) -> *const c_char, drop: unsafe extern "C" fn(*mut c_void),
                    selected: c_int, sort_col: c_int, sort_asc: c_int, on_select: CB, on_sort: CB) -> E;
    pub fn m3_tree(nodes: *const Item, ids: *const c_int, n: usize, expanded: *const c_int, nexpanded: usize, selected: c_int,
                   on_select: CB, on_toggle: CB) -> E;
    pub fn m3_pull_to_refresh(refreshing: c_int, on_refresh: CB, content: E) -> E;
    pub fn m3_accordion(title: *const c_char, open: c_int, on_toggle: CB, content: E) -> E;
    pub fn m3_search_bar(query: *const c_char, placeholder: *const c_char, on_change: CB, on_submit: CB) -> E;
    pub fn m3_carousel(items: *const Item, n: usize, kind: c_int, height: c_float, on_click: CB) -> E;
    pub fn m3_toolbar(kids: *const E, n: usize, docked: c_int, vibrant: c_int, vertical: c_int) -> E;
    pub fn m3_bottom_app_bar(actions: *const Item, n: usize, on_action: CB, fab: E) -> E;

    pub fn m3_dialog(open: c_int, on_dismiss: CB, content: E) -> E;
    pub fn m3_alert_dialog(open: c_int, title: S, text: S, confirm: S, dismiss: S, icon: S, on_confirm: CB, on_dismiss: CB) -> E;
    pub fn m3_bottom_sheet(open: c_int, on_dismiss: CB, content: E) -> E;
    pub fn m3_snackbar(open: c_int, text: S, action: S, on_action: CB, on_dismiss: CB) -> E;
    pub fn m3_menu(open: c_int, items: *const Item, n: usize, on_select: CB, on_dismiss: CB) -> E;
    pub fn m3_tooltip(text: S) -> E;
    pub fn m3_modal_drawer(open: c_int, on_dismiss: CB, content: E) -> E;
    pub fn m3_side_sheet(open: c_int, on_dismiss: CB, content: E) -> E;

    pub fn m3_top_app_bar(title: S, subtitle: S, kind: c_int, nav_icon: S, on_nav: CB, actions: *const Item, n: usize, on_action: CB) -> E;
    pub fn m3_date_picker(y: c_int, m: c_int, d: c_int, on_select: CB) -> E;
    pub fn m3_time_picker(h: c_int, m: c_int, is24h: c_int, on_change: CB) -> E;

    pub fn m3_canvas(
        width: c_float,
        height: c_float,
        data: *mut c_void,
        paint: unsafe extern "C" fn(*mut c_void, *mut RawPainter, c_float, c_float),
        drop: unsafe extern "C" fn(*mut c_void),
        on_pointer: CB,
    ) -> E;
    pub fn m3_paint_rect(p: *mut RawPainter, x: c_float, y: c_float, w: c_float, h: c_float, radius: c_float, color: u32);
    pub fn m3_paint_circle(p: *mut RawPainter, cx: c_float, cy: c_float, r: c_float, color: u32);
    pub fn m3_paint_line(p: *mut RawPainter, xy: *const c_float, n: usize, width: c_float, color: u32);
    pub fn m3_paint_polygon(p: *mut RawPainter, xy: *const c_float, n: usize, color: u32);
    pub fn m3_paint_arc(p: *mut RawPainter, cx: c_float, cy: c_float, r: c_float, start: c_float, sweep: c_float, width: c_float, color: u32);
    pub fn m3_paint_shape(p: *mut RawPainter, shape: c_int, x: c_float, y: c_float, w: c_float, h: c_float, color: u32);
    pub fn m3_paint_text(p: *mut RawPainter, s: S, x: c_float, baseline: c_float, size: c_float, weight: c_float, color: u32);
    pub fn m3_paint_text_width(p: *mut RawPainter, s: S, size: c_float, weight: c_float) -> c_float;
}
