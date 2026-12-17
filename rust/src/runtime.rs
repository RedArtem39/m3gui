//! The application loop and the message plumbing between C++ callbacks and Rust.
use crate::{cstr, ffi, Color, Element, Role};
use std::any::Any;
use std::cell::{Cell, RefCell};
use std::ffi::{CStr, CString};
use std::os::raw::{c_char, c_void};
use std::panic::{catch_unwind, resume_unwind, AssertUnwindSafe};
use std::ptr::null_mut;
use std::sync::{Arc, Mutex, MutexGuard, PoisonError};

thread_local! {
    static QUEUE: RefCell<Vec<Box<dyn Any>>> = const { RefCell::new(Vec::new()) };
    static CURRENT: Cell<*mut ffi::RawApp> = const { Cell::new(null_mut()) };
}

fn invalidate() {
    let app = CURRENT.get();
    if !app.is_null() {
        // SAFETY: CURRENT is only set while the app is alive on this thread.
        unsafe { ffi::m3_app_invalidate(app) }
    }
}

/// Queues a message emitted by a widget.
pub(crate) fn emit<M: 'static>(msg: M) {
    QUEUE.with_borrow_mut(|q| q.push(Box::new(msg)));
    invalidate();
}

type Callback = Box<dyn Fn(&ffi::Value)>;

unsafe extern "C" fn call_trampoline(data: *mut c_void, v: *const ffi::Value) {
    // SAFETY: `data` is the Box<Callback> created in `callback`, `v` is valid for the call.
    let (f, v) = unsafe { (&*(data as *const Callback), &*v) };
    if catch_unwind(AssertUnwindSafe(|| f(v))).is_err() {
        // a panic must not unwind into C++; the default hook has already printed it
        std::process::abort();
    }
}
unsafe extern "C" fn drop_trampoline(data: *mut c_void) {
    // SAFETY: called exactly once by the C++ side for the Box leaked in `callback`.
    drop(unsafe { Box::from_raw(data as *mut Callback) });
}

/// Turns a Rust closure into a C callback that owns it.
pub(crate) fn callback(f: impl Fn(&ffi::Value) + 'static) -> ffi::Cb {
    let boxed: Box<Callback> = Box::new(Box::new(f));
    ffi::Cb { data: Box::into_raw(boxed) as *mut c_void, call: Some(call_trampoline), drop: Some(drop_trampoline) }
}

struct AppPtr(*mut ffi::RawApp);
// SAFETY: only used for m3_app_wake, which is documented as thread-safe, and only under the inbox lock.
unsafe impl Send for AppPtr {}

struct Inbox<M> {
    queue: Vec<M>,
    app: Option<AppPtr>,
}

fn lock<T>(m: &Mutex<T>) -> MutexGuard<'_, T> {
    m.lock().unwrap_or_else(PoisonError::into_inner)
}

/// Sends messages into the UI from any thread.
pub struct Sender<M> {
    inbox: Arc<Mutex<Inbox<M>>>,
}
impl<M> Clone for Sender<M> {
    fn clone(&self) -> Self {
        Sender { inbox: self.inbox.clone() }
    }
}
impl<M: Send> Sender<M> {
    /// Queues `msg` and wakes the window. Messages sent after the window closed are dropped.
    /// Returns `false` once the app has finished.
    pub fn send(&self, msg: M) -> bool {
        let mut inbox = lock(&self.inbox);
        let Some(app) = inbox.app.as_ref().map(|a| a.0) else {
            return false;
        };
        inbox.queue.push(msg);
        // SAFETY: the app cannot be freed while we hold the lock.
        unsafe { ffi::m3_app_wake(app) }
        true
    }
}

/// Access to the window and theme from `update` and `view`.
pub struct Ctx<M> {
    app: *mut ffi::RawApp,
    inbox: Arc<Mutex<Inbox<M>>>,
}

impl<M> Ctx<M> {
    /// A handle for background threads.
    pub fn sender(&self) -> Sender<M> {
        Sender { inbox: self.inbox.clone() }
    }
    /// Closes the window after the current frame.
    pub fn quit(&self) {
        // SAFETY (all methods): `app` outlives the Ctx, which only lives inside `run`.
        unsafe { ffi::m3_app_quit(self.app) }
    }
    /// Window size in dp.
    pub fn window_size(&self) -> (f32, f32) {
        let (mut w, mut h) = (0.0, 0.0);
        unsafe { ffi::m3_app_size(self.app, &mut w, &mut h) }
        (w, h)
    }
    /// Switches between the light and dark baseline schemes (resets custom colors).
    pub fn set_dark(&self, dark: bool) {
        unsafe { ffi::m3_theme_set_dark(dark as i32) }
        invalidate();
    }
    pub fn is_dark(&self) -> bool {
        unsafe { ffi::m3_theme_is_dark() != 0 }
    }
    /// A color of the current scheme.
    pub fn color(&self, role: Role) -> Color {
        Color::rgba(unsafe { ffi::m3_theme_color(role as i32) })
    }
    /// Overrides one color of the current scheme.
    pub fn set_color(&self, role: Role, color: Color) {
        unsafe { ffi::m3_theme_set_color(role as i32, color.to_rgba()) }
        invalidate();
    }
    pub fn set_clipboard(&self, text: &str) {
        let t = cstr(text);
        unsafe { ffi::m3_app_set_clipboard(self.app, t.as_ptr()) }
    }
    pub fn clipboard(&self) -> String {
        unsafe {
            let p = ffi::m3_app_clipboard(self.app);
            if p.is_null() {
                return String::new();
            }
            let s = CStr::from_ptr(p).to_string_lossy().into_owned();
            ffi::m3_string_free(p);
            s
        }
    }
}

type ScriptHook<M> = Box<dyn Fn(&str, &str) -> Option<M>>;

/// A window with your state. Build it, then call [`App::run`].
pub struct App<S, M> {
    state: S,
    title: CString,
    app_id: CString,
    width: i32,
    height: i32,
    inbox: Arc<Mutex<Inbox<M>>>,
    script: Option<ScriptHook<M>>,
}

struct Runtime<S, M, U, V> {
    state: S,
    update: U,
    view: V,
    ctx: Ctx<M>,
    panic: Option<Box<dyn Any + Send>>,
}

unsafe extern "C" fn view_trampoline<S, M, U, V>(data: *mut c_void) -> *mut ffi::RawElement
where
    M: 'static,
    U: FnMut(&mut S, M, &Ctx<M>),
    V: FnMut(&S, &Ctx<M>) -> Element<M>,
{
    // SAFETY: `data` points at the Runtime living on the stack of `run`; calls are not reentrant.
    let rt = unsafe { &mut *(data as *mut Runtime<S, M, U, V>) };
    let result = catch_unwind(AssertUnwindSafe(|| {
        let local = QUEUE.with_borrow_mut(std::mem::take);
        for msg in local {
            if let Ok(msg) = msg.downcast::<M>() {
                (rt.update)(&mut rt.state, *msg, &rt.ctx);
            }
        }
        let remote = std::mem::take(&mut lock(&rt.ctx.inbox).queue);
        for msg in remote {
            (rt.update)(&mut rt.state, msg, &rt.ctx);
        }
        (rt.view)(&rt.state, &rt.ctx).into_raw()
    }));
    result.unwrap_or_else(|payload| {
        rt.panic = Some(payload);
        // SAFETY: the app is alive; an empty element keeps C++ happy until the loop exits.
        unsafe {
            ffi::m3_app_quit(rt.ctx.app);
            ffi::m3_spacer(0.0, 0.0)
        }
    })
}

unsafe extern "C" fn script_trampoline<M: 'static>(data: *mut c_void, cmd: *const c_char, args: *const c_char) {
    // SAFETY: `data` is the ScriptHook owned by `run`; the strings are valid for the call.
    let (hook, cmd, args) = unsafe { (&*(data as *const ScriptHook<M>), CStr::from_ptr(cmd), CStr::from_ptr(args)) };
    if catch_unwind(AssertUnwindSafe(|| {
        if let Some(m) = hook(&cmd.to_string_lossy(), args.to_string_lossy().trim()) {
            emit(m);
        }
    }))
    .is_err()
    {
        std::process::abort();
    }
}

impl<S, M: 'static> App<S, M> {
    pub fn new(state: S) -> Self {
        App {
            state,
            title: cstr("m3gui"),
            app_id: cstr("m3gui"),
            width: 900,
            height: 700,
            inbox: Arc::new(Mutex::new(Inbox { queue: Vec::new(), app: None })),
            script: None,
        }
    }
    pub fn title(mut self, t: &str) -> Self {
        self.title = cstr(t);
        self
    }
    /// Wayland `app_id` / window class, used by compositor rules and launchers.
    pub fn app_id(mut self, id: &str) -> Self {
        self.app_id = cstr(id);
        self
    }
    /// Initial window size in dp (tiling compositors may ignore it).
    pub fn window(mut self, width: u32, height: u32) -> Self {
        self.width = width.min(16384) as i32;
        self.height = height.min(16384) as i32;
        self
    }
    /// Handler for custom `M3_SCRIPT` commands (automated tests and screenshots).
    pub fn on_script(mut self, f: impl Fn(&str, &str) -> Option<M> + 'static) -> Self {
        self.script = Some(Box::new(f));
        self
    }
    /// A handle for background threads. It starts delivering once [`App::run`] has opened the window:
    /// threads should be started from `update`/`view` with [`Ctx::sender`], or from [`App::on_start`].
    pub fn sender(&self) -> Sender<M> {
        Sender { inbox: self.inbox.clone() }
    }
    /// Opens the window and runs until it is closed. Panics from `update`/`view` are propagated.
    ///
    /// The process exits if no window system is available.
    pub fn run<U, V>(self, update: U, view: V)
    where
        U: FnMut(&mut S, M, &Ctx<M>),
        V: FnMut(&S, &Ctx<M>) -> Element<M>,
    {
        self.on_start(|_| {}, update, view)
    }
    /// Like [`App::run`], calling `start` once the window exists (the place to spawn workers).
    pub fn on_start<U, V>(self, start: impl FnOnce(&Ctx<M>), update: U, view: V)
    where
        U: FnMut(&mut S, M, &Ctx<M>),
        V: FnMut(&S, &Ctx<M>) -> Element<M>,
    {
        assert!(CURRENT.get().is_null(), "only one m3gui App may run on a thread at a time");
        // SAFETY: valid strings, copied by the callee.
        let app = unsafe { ffi::m3_app_new(self.title.as_ptr(), self.app_id.as_ptr(), self.width, self.height) };
        CURRENT.set(app);
        QUEUE.with_borrow_mut(Vec::clear);
        lock(&self.inbox).app = Some(AppPtr(app));
        let inbox = self.inbox.clone();
        let mut rt = Runtime { state: self.state, update, view, ctx: Ctx { app, inbox: self.inbox }, panic: None };
        let script = self.script.map(Box::new);
        if let Some(hook) = &script {
            // SAFETY: the hook outlives the app, which is freed below before `script` is dropped.
            unsafe {
                ffi::m3_app_set_script_hook(app, &**hook as *const ScriptHook<M> as *mut c_void, script_trampoline::<M>)
            }
        }
        start(&rt.ctx);
        // SAFETY: `rt` lives until m3_app_run returns.
        unsafe {
            ffi::m3_app_run(app, &mut rt as *mut Runtime<S, M, U, V> as *mut c_void, view_trampoline::<S, M, U, V>);
        }
        lock(&inbox).app = None; // no wake() can be in flight after this
        CURRENT.set(null_mut());
        // SAFETY: the loop has ended and nobody else holds the pointer.
        unsafe { ffi::m3_app_free(app) }
        QUEUE.with_borrow_mut(Vec::clear);
        if let Some(p) = rt.panic.take() {
            resume_unwind(p);
        }
    }
}
