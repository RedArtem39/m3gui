/* C ABI of m3gui, used by the Rust crate. Strings are UTF-8 and copied. Colors are 0xRRGGBBAA; 0 = "default".
 * Elements are single-owner: passing one to a container (or to m3_app view) consumes it. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct m3_element m3_element;
typedef struct m3_app m3_app;
typedef struct m3_painter m3_painter;

typedef struct { int i, j; float f, g; const char* s; } m3_value;
typedef struct {
  void* data;
  void (*call)(void* data, const m3_value* v);   /* may be NULL */
  void (*drop)(void* data);
} m3_cb;
typedef struct { const char* a; const char* b; const char* c; int flags; } m3_item;   /* meaning depends on the widget */

/* ---- app */
m3_app* m3_app_new(const char* title, const char* app_id, int width, int height);
void m3_app_run(m3_app*, void* data, m3_element* (*view)(void* data));
void m3_app_free(m3_app*);
void m3_app_wake(m3_app*);          /* thread-safe */
void m3_app_invalidate(m3_app*);
void m3_app_quit(m3_app*);
void m3_app_size(m3_app*, float* w, float* h);
void m3_app_set_clipboard(m3_app*, const char* s);
char* m3_app_clipboard(m3_app*);    /* free with m3_string_free */
void m3_app_set_script_hook(m3_app*, void* data, void (*hook)(void* data, const char* cmd, const char* args));
void m3_string_free(char*);
void m3_open_url(const char* url);

/* ---- theme (UI thread only) */
void m3_theme_set_dark(int dark);
int m3_theme_is_dark(void);
uint32_t m3_theme_color(int role);
void m3_theme_set_color(int role, uint32_t rgba);

/* ---- element modifiers */
void m3_element_free(m3_element*);
void m3_padding(m3_element*, float l, float t, float r, float b);
void m3_width(m3_element*, float w);
void m3_height(m3_element*, float h);
void m3_fill_width(m3_element*);
void m3_fill_height(m3_element*);
void m3_flex(m3_element*, float weight);
void m3_align(m3_element*, int align);             /* 0 start 1 center 2 end 3 stretch */
void m3_key(m3_element*, const char* key);

/* ---- layout */
m3_element* m3_flex_box(int vertical, m3_element** kids, size_t n, float spacing, int cross, int arrange);
m3_element* m3_box(m3_element** kids, size_t n, int h, int v);
m3_element* m3_scroll(m3_element* child, int horizontal);
m3_element* m3_spacer(float w, float h);
m3_element* m3_wrap(m3_element** kids, size_t n, float spacing, float run_spacing);
m3_element* m3_grid(int columns, m3_element** kids, size_t n, float spacing);
/* builder(data, index) is called while the list scrolls; `drop` frees data */
m3_element* m3_lazy_list(int count, float item_height, void* data, m3_element* (*builder)(void*, int), void (*drop)(void*));
m3_element* m3_expandable(int open, m3_element* content);

/* ---- content */
m3_element* m3_text(const char* s, int role, int emphasized, uint32_t color, int centered);
m3_element* m3_icon(const char* name, float size, uint32_t color, float fill);
m3_element* m3_image(const char* path, int fit, float corner);
m3_element* m3_shape(int shape, float size, uint32_t color, m3_element* child /* may be NULL */);
m3_element* m3_divider(int vertical);
m3_element* m3_badged(m3_element* child, int count);
m3_element* m3_avatar(const char* text, float size);
m3_element* m3_list_subheader(const char* text);
m3_element* m3_list_item(const char* headline, const char* supporting, int selected, const m3_cb* on_click, m3_element* leading, m3_element* trailing);

/* ---- surfaces */
m3_element* m3_surface(uint32_t color, float tl, float tr, float br, float bl, const m3_cb* on_click, m3_element* child);
m3_element* m3_card(int kind, const m3_cb* on_click, m3_element* child);

/* ---- actions */
typedef struct {
  const char* label; const char* icon; const char* trailing_icon; const char* sublabel;
  int variant, size, enabled, toggle, checked; float height;
} m3_button_desc;
m3_element* m3_button(const m3_button_desc*, const m3_cb* on_click);
m3_element* m3_icon_button(const char* icon, int variant, int size, int toggle, int checked, const m3_cb* on_click);
m3_element* m3_button_group(int connected, m3_element** buttons, size_t n);
m3_element* m3_split_button(const char* label, const char* icon, int menu_open, const m3_cb* on_click, const m3_cb* on_menu);
m3_element* m3_fab(const char* icon, const char* label /* NULL = plain FAB */, int size, int color, int expanded, const m3_cb* on_click);

/* ---- selection */
m3_element* m3_switch(int checked, const m3_cb* on_change);
m3_element* m3_checkbox(int checked, int indeterminate, const m3_cb* on_change);
m3_element* m3_radio(int selected, const m3_cb* on_select);
m3_element* m3_slider(float value, float min, float max, int steps, const m3_cb* on_change);
m3_element* m3_range_slider(float lo, float hi, float min, float max, int steps, const m3_cb* on_change);
m3_element* m3_chip(int kind, const char* label, const char* icon, int selected, const m3_cb* cb);
m3_element* m3_tabs(const m3_item* tabs /* label, icon */, size_t n, int selected, int secondary, int scrollable, const m3_cb* on_select);
m3_element* m3_navigation(const m3_item* items /* icon, label */, size_t n, int selected, int rail, const m3_cb* on_select);
m3_element* m3_dropdown(const char* label, const char* value, const char* const* items, size_t n, int open, const m3_cb* on_open, const m3_cb* on_select);

/* ---- text input */
typedef struct {
  const char* value; const char* label; const char* placeholder; const char* supporting;
  const char* leading_icon; const char* trailing_icon;
  int outlined, error, enabled, password, read_only, rows /* >0: multiline */;
} m3_field_desc;
m3_element* m3_text_field(const m3_field_desc*, const m3_cb* on_change, const m3_cb* on_submit, const m3_cb* on_trailing);

/* ---- progress */
m3_element* m3_progress(int circular, float value /* <0 indeterminate */, int wavy);
m3_element* m3_loading(int contained, float size, float progress /* <0: indeterminate */);
/* cell(data, row, column) is called while the table scrolls; the string is copied at once */
m3_element* m3_table(const m3_item* columns /* a: title, flags: numeric */, const float* widths /* <0: flexible */, size_t ncols, int rows,
                     void* data, const char* (*cell)(void* data, int row, int col), void (*drop)(void* data),
                     int selected, int sort_col, int sort_asc, const m3_cb* on_select, const m3_cb* on_sort);
/* nodes in depth-first order: items a: label, b: icon, flags: depth */
m3_element* m3_tree(const m3_item* nodes, const int* ids, size_t n, const int* expanded, size_t nexpanded, int selected,
                    const m3_cb* on_select, const m3_cb* on_toggle);
m3_element* m3_pull_to_refresh(int refreshing, const m3_cb* on_refresh, m3_element* content);
m3_element* m3_accordion(const char* title, int open, const m3_cb* on_toggle, m3_element* content);
m3_element* m3_search_bar(const char* query, const char* placeholder, const m3_cb* on_change, const m3_cb* on_submit);
m3_element* m3_carousel(const m3_item* items /* image path, title, subtitle; flags: 0xRRGGBBAA */, size_t n, int kind, float height, const m3_cb* on_click);
m3_element* m3_toolbar(m3_element** kids, size_t n, int docked, int vibrant, int vertical);
m3_element* m3_bottom_app_bar(const m3_item* actions /* icon */, size_t n, const m3_cb* on_action, m3_element* fab);

/* ---- overlays */
m3_element* m3_dialog(int open, const m3_cb* on_dismiss, m3_element* content);
m3_element* m3_alert_dialog(int open, const char* title, const char* text, const char* confirm, const char* dismiss, const char* icon,
                            const m3_cb* on_confirm, const m3_cb* on_dismiss);
m3_element* m3_bottom_sheet(int open, const m3_cb* on_dismiss, m3_element* content);
m3_element* m3_snackbar(int open, const char* text, const char* action, const m3_cb* on_action, const m3_cb* on_dismiss);
m3_element* m3_menu(int open, const m3_item* items /* label, icon, trailing; flags 1=disabled 2=divider */, size_t n,
                    const m3_cb* on_select, const m3_cb* on_dismiss);
m3_element* m3_tooltip(const char* text);
m3_element* m3_modal_drawer(int open, const m3_cb* on_dismiss, m3_element* content);
m3_element* m3_side_sheet(int open, const m3_cb* on_dismiss, m3_element* content);

/* ---- bars, pickers */
m3_element* m3_top_app_bar(const char* title, const char* subtitle, int kind, const char* nav_icon, const m3_cb* on_nav,
                           const m3_item* actions /* icon */, size_t n, const m3_cb* on_action);
m3_element* m3_date_picker(int year, int month, int day, const m3_cb* on_select /* i=year*10000+month*100+day */);
m3_element* m3_time_picker(int hour, int minute, int is24h, const m3_cb* on_change /* i=hour j=minute */);

/* ---- custom drawing (coordinates are local to the element, dp) */
m3_element* m3_canvas(float width /* <=0 fill */, float height, void* data, void (*paint)(void*, m3_painter*, float w, float h),
                      void (*drop)(void*), const m3_cb* on_pointer /* i: 0 down 1 drag 2 up; f,g = x,y */);
void m3_paint_rect(m3_painter*, float x, float y, float w, float h, float radius, uint32_t color);
void m3_paint_circle(m3_painter*, float cx, float cy, float r, uint32_t color);
void m3_paint_line(m3_painter*, const float* xy, size_t npoints, float width, uint32_t color);
void m3_paint_polygon(m3_painter*, const float* xy, size_t npoints, uint32_t color);
void m3_paint_arc(m3_painter*, float cx, float cy, float r, float start, float sweep, float width, uint32_t color);
void m3_paint_shape(m3_painter*, int shape, float x, float y, float w, float h, uint32_t color);
void m3_paint_text(m3_painter*, const char* s, float x, float baseline, float size, float weight, uint32_t color);
float m3_paint_text_width(m3_painter*, const char* s, float size, float weight);

#ifdef __cplusplus
}
#endif
