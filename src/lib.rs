// SPDX-License-Identifier: GPL-3.0-or-later
mod audio;
mod backend;
mod input;
mod metadata;
mod receiver;
mod station_label;
mod title;
mod wheel;
use backend::*;
use pengvin_mod::{
    Host, Install,
    session::{AudioV25, HostExt, InputExt, Listeners, NativesExt, Session, Streams},
};
use std::{
    ffi::{CStr, CString, OsStr, c_char},
    mem::{offset_of, size_of},
    os::unix::ffi::{OsStrExt, OsStringExt},
    path::{Path, PathBuf},
    ptr,
    sync::{Arc, Condvar, Mutex, OnceLock, RwLock, atomic::Ordering},
    thread::JoinHandle,
};
// The launcher reads this ELF section without loading the mod.
const MOD_INFO: &[u8] = concat!(
    r#"{"name":"Non-Stop-Pop","author":"Atrello","version":""#,
    env!("CARGO_PKG_VERSION"),
    r#"","description":"Non-Stop-Pop FM on the radio wheel. Once installed and switched on, it just appears with the other radio stations in game. With the station selected and the radio wheel open: L or B (Circle) skips to the next clip."}"#
)
.as_bytes();
#[used]
#[unsafe(link_section = ".pengvin.mod")]
static MOD_METADATA: [u8; MOD_INFO.len()] = {
    let mut bytes = [0; MOD_INFO.len()];
    let mut i = 0;
    while i < bytes.len() {
        bytes[i] = MOD_INFO[i];
        i += 1;
    }
    bytes
};
// Only process-valid services are copied. Session/Install/Listeners and borrowed paths
// are never retained; no Rust ABI tables are duplicated in the C++ backend.
pub struct Services {
    host: Host,
    memory: HostExt,
    natives: NativesExt,
    input: InputExt,
    resolve: unsafe extern "C" fn(*const u8, usize) -> u64,
    invoke: unsafe extern "C" fn(u64, *const u64, usize, *mut u64) -> bool,
    streams: Streams,
    audio: AudioV25,
    library: CString,
    // PNG painted on the radio wheel tile, read once at load.
    logo: Vec<u8>,
}
// Holds station.tsv and the audio, in the mod's data folder (where the extractor writes it)
// or in the package folder (where a PengVIn source build copies a library kept in the repo).
const LIBRARY_FOLDER: &str = "library";
fn station_library(data: &Path, package: Option<&Path>) -> PathBuf {
    let extracted = data.join(LIBRARY_FOLDER);
    let bundled = package.map(|package| package.join(LIBRARY_FOLDER));
    match bundled {
        Some(bundled)
            if !extracted.join("station.tsv").is_file()
                && bundled.join("station.tsv").is_file() =>
        {
            bundled
        }
        _ => extracted,
    }
}
static SERVICES: OnceLock<Services> = OnceLock::new();
static CONTROLLER: Mutex<Option<Controller>> = Mutex::new(None);
static INPUT: Mutex<Option<input::Input>> = Mutex::new(None);
static INITIALIZING: Mutex<()> = Mutex::new(());
pub static LIFETIME: RwLock<()> = RwLock::new(());
struct Controller {
    title: title::Title,
    runtime: usize,
    stopped: bool,
    audio: Option<Box<audio::Audio>>,
    monitor: Option<Monitor>,
}
impl Controller {
    fn disable(&mut self, s: &Services, message: &str) {
        s.host.log(message);
        self.stopped = true;
        title::HOOK_GATE.store(0, Ordering::Release);
        self.monitor.take();
        if self.runtime != 0 {
            unsafe { non_stop_pop_destroy(self.runtime as *mut _) };
            self.runtime = 0;
        }
        self.audio.take();
        self.title.restore(s);
    }
}
struct Monitor {
    stop: Arc<(Mutex<bool>, Condvar)>,
    thread: Option<JoinHandle<()>>,
}
impl Monitor {
    fn start(s: &'static Services, runtime: usize) -> std::io::Result<Self> {
        let stop = Arc::new((Mutex::new(false), Condvar::new()));
        let worker = stop.clone();
        let thread = std::thread::Builder::new()
            .name("radio-pause".into())
            .spawn(move || {
                let (lock, wake) = &*worker;
                loop {
                    let guard = lock.lock().unwrap_or_else(|e| e.into_inner());
                    if *guard {
                        break;
                    }
                    drop(guard);
                    // No title calls on this thread: only guarded reads. Unavailable state mutes.
                    unsafe {
                        non_stop_pop_set_pause(
                            runtime as *mut _,
                            i32::from(s.paused() != Some(false)),
                        )
                    };
                    let guard = lock.lock().unwrap_or_else(|e| e.into_inner());
                    if *guard {
                        break;
                    }
                    let _ = wake.wait_timeout(guard, std::time::Duration::from_millis(20));
                }
            })?;
        Ok(Self {
            stop,
            thread: Some(thread),
        })
    }
}
impl Drop for Monitor {
    fn drop(&mut self) {
        let (lock, wake) = &*self.stop;
        *lock.lock().unwrap_or_else(|e| e.into_inner()) = true;
        wake.notify_all();
        if let Some(thread) = self.thread.take() {
            let _ = thread.join();
        }
    }
}
// Validate prefix sizes using raw pointers before forming references to extensions.
const SESSION_NEEDED: usize = offset_of!(Session, audio_v25) + size_of::<AudioV25>();
const LISTENERS_NEEDED: usize =
    offset_of!(Listeners, overlay) + size_of::<Option<extern "C" fn(&pengvin_mod::hud::Overlay)>>();
unsafe fn tables(session: *const Session, listeners: *mut Listeners) -> bool {
    if session.is_null() || listeners.is_null() {
        return false;
    }
    unsafe {
        ptr::addr_of!((*session).size).read() as usize >= SESSION_NEEDED
            && ptr::addr_of!((*session).major).read() == 2
            && ptr::addr_of!((*session).minor).read() >= 5
            && ptr::addr_of!((*listeners).size).read() as usize >= LISTENERS_NEEDED
    }
}
unsafe fn initialize(
    session: *const Session,
    ini: *const c_char,
    install: *mut Install,
    listeners: *mut Listeners,
) -> bool {
    if !unsafe { tables(session, listeners) } || install.is_null() {
        return false;
    }
    let Ok(_init) = INITIALIZING.try_lock() else {
        return false;
    };
    if SERVICES.get().is_some() {
        return false;
    }
    // Each copied field ends before SESSION_NEEDED. Do not read the entire Session.
    let mut s = unsafe {
        Services {
            host: ptr::addr_of!((*session).host).read(),
            memory: ptr::addr_of!((*session).host_ext).read(),
            natives: ptr::addr_of!((*session).natives_ext).read(),
            input: ptr::addr_of!((*session).input_ext).read(),
            resolve: ptr::addr_of!((*session).resolve).read(),
            invoke: ptr::addr_of!((*session).invoke).read(),
            library: {
                let data = ptr::addr_of!((*session).data_dir).read();
                if data.is_null() {
                    return false;
                }
                let data = Path::new(OsStr::from_bytes(CStr::from_ptr(data).to_bytes()));
                // The loader names the ini after the library, inside the package folder.
                let package = (!ini.is_null())
                    .then(|| Path::new(OsStr::from_bytes(CStr::from_ptr(ini).to_bytes())))
                    .and_then(Path::parent);
                let library = station_library(data, package);
                let Ok(library) = CString::new(library.into_os_string().into_vec()) else {
                    return false;
                };
                library
            },
            streams: ptr::addr_of!((*session).streams).read(),
            audio: ptr::addr_of!((*session).audio_v25).read(),
            logo: Vec::new(),
        }
    };
    let library = Path::new(OsStr::from_bytes(s.library.to_bytes()));
    // Without audio the station would sit silent on the wheel, so stay out.
    let manifest = library.join("station.tsv");
    if !manifest.is_file() {
        s.host.log(&format!(
            "Non-Stop-Pop: no station library at {}; extract it from GTA V first",
            manifest.display()
        ));
        return false;
    }
    s.logo = wheel::station_logo(library);
    let Some(title) = title::Title::validate(&s) else {
        s.host.log(
            "Non-Stop-Pop: unsupported title layout or missing native; initialization refused",
        );
        return false;
    };
    if !title.stage(&s, unsafe { &mut *install }) {
        s.host.log("Non-Stop-Pop: layout hook staging failed");
        return false;
    }
    // After this point all operations are infallible publication. No audio is started in init.
    if SERVICES.set(s).is_err() {
        return false;
    }
    *CONTROLLER.lock().unwrap_or_else(|e| e.into_inner()) = Some(Controller {
        title,
        runtime: 0,
        stopped: false,
        audio: None,
        monitor: None,
    });
    *INPUT.lock().unwrap_or_else(|e| e.into_inner()) = Some(input::Input::default());
    unsafe {
        (*listeners).input.keys = Some(keys);
        (*listeners).input.pad = Some(pad);
        (*listeners).tick = Some(tick);
        (*listeners).shutdown = Some(shutdown);
        (*listeners).overlay = Some(wheel::draw);
    }
    true
}
/// PengVIn ABI 2.5 entry. Initialization stages changes and publishes callbacks only.
/// # Safety
/// Arguments must point to the loader's live tables and NUL-terminated paths.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn pengvin_mod_v2(
    session: *const Session,
    ini: *const c_char,
    install: *mut Install,
    listeners: *mut Listeners,
) -> bool {
    std::panic::catch_unwind(|| unsafe { initialize(session, ini, install, listeners) })
        .unwrap_or(false)
}
unsafe extern "C" fn keys(held: *const u8, len: usize) {
    let _ = std::panic::catch_unwind(|| {
        if len > 256 || (held.is_null() && len != 0) {
            return;
        }
        let Some(s) = SERVICES.get() else {
            return;
        };
        let held = if len == 0 {
            &[][..]
        } else {
            unsafe { std::slice::from_raw_parts(held, len) }
        };
        if let Some(input) = INPUT.lock().unwrap_or_else(|e| e.into_inner()).as_mut() {
            if !s.input.in_view() {
                input.drain(now(), false);
                input.keys(&[], now());
            } else {
                input.keys(held, now());
            }
        }
    });
}
extern "C" fn pad(buttons: u32, _left: f32, _right: f32) -> u32 {
    let _ = std::panic::catch_unwind(|| {
        let Some(s) = SERVICES.get() else {
            return;
        };
        if let Some(input) = INPUT.lock().unwrap_or_else(|e| e.into_inner()).as_mut() {
            if !s.input.in_view() {
                input.drain(now(), false);
                input.pad(0, now());
            } else {
                input.pad(buttons, now());
            }
        }
    });
    0
}
extern "C" fn tick(_frame: u32, _dt: f64, player: bool) {
    if std::panic::catch_unwind(|| run_tick(player)).is_err() {
        shutdown();
    }
}
fn run_tick(player: bool) {
    let Some(s) = SERVICES.get() else { return };
    let mut guard = CONTROLLER.lock().unwrap_or_else(|e| e.into_inner());
    let Some(c) = guard.as_mut() else { return };
    if c.stopped {
        return;
    }
    if !player || s.natives.script_thread() == 0 {
        metadata::set_on_foot(false);
        metadata::publish(None, 0);
        wheel::publish(0);
        if c.runtime != 0 {
            unsafe {
                non_stop_pop_publish(c.runtime as *mut _, &State::new());
            }
        }
        if let Some(i) = INPUT.lock().unwrap_or_else(|e| e.into_inner()).as_mut() {
            i.drain(now(), false);
        }
        return;
    }
    match c.title.register(s) {
        Ok(false) => return,
        Err(error) => {
            c.disable(s, &format!("Non-Stop-Pop: {error}"));
            return;
        }
        Ok(true) => {}
    }
    let (commands, power) = {
        let mut input = INPUT.lock().unwrap_or_else(|e| e.into_inner());
        input
            .as_mut()
            .map(|i| {
                (
                    i.drain(now(), s.input.in_view() && s.paused() == Some(false)),
                    i.power,
                )
            })
            .unwrap_or_default()
    };
    let shortcut = commands
        .iter()
        .rev()
        .find(|v| **v == 6 || **v == 7)
        .map_or(0, |v| v - 5);
    let state = c
        .title
        .sample(s, shortcut, power)
        .unwrap_or_else(State::new);
    if c.runtime == 0 && state.flags & VALID != 0 {
        let Some(audio) = audio::Audio::open(s) else {
            c.disable(s, "Non-Stop-Pop: PengVIn audio stream unavailable");
            return;
        };
        let output = audio.output();
        c.audio = Some(audio);
        let mut error = [0i8; 256];
        c.runtime =
            unsafe { non_stop_pop_create(s.library.as_ptr(), &output, error.as_mut_ptr(), 256) }
                as usize;
        if c.runtime == 0 {
            c.disable(
                s,
                &format!(
                    "Non-Stop-Pop: {}",
                    unsafe { CStr::from_ptr(error.as_ptr()) }.to_string_lossy()
                ),
            );
            return;
        }
        match Monitor::start(s, c.runtime) {
            Ok(m) => c.monitor = Some(m),
            Err(e) => {
                c.disable(s, &format!("Non-Stop-Pop: pause monitor failed: {e}"));
                return;
            }
        }
    }
    if c.runtime == 0 {
        return;
    }
    unsafe {
        non_stop_pop_publish(c.runtime as *mut _, &state);
        if state.flags & (SELECTED | POWERED | FOCUSED | PAUSED) == SELECTED | POWERED | FOCUSED {
            for command in commands {
                if command <= 3 && (command > 2 || state.flags & WHEEL != 0) {
                    non_stop_pop_command(c.runtime as *mut _, command);
                }
            }
        }
        let mut info = Info::default();
        let info = (non_stop_pop_info(c.runtime as *mut _, &mut info) == 0).then_some(info);
        wheel::publish(state.flags);
        metadata::publish(info, state.flags);
    }
}
extern "C" fn shutdown() {
    let _ = std::panic::catch_unwind(|| {
        title::HOOK_GATE.store(0, Ordering::Release);
        let _hooks = LIFETIME.write().unwrap_or_else(|e| e.into_inner());
        let controller = CONTROLLER.lock().unwrap_or_else(|e| e.into_inner()).take();
        // A tick already holding CONTROLLER may have enabled the gate while
        // shutdown waited. With the controller removed no tick can re-enable it.
        title::HOOK_GATE.store(0, Ordering::Release);
        *INPUT.lock().unwrap_or_else(|e| e.into_inner()) = None;
        if let Some(mut c) = controller {
            c.monitor.take();
            if c.runtime != 0 {
                unsafe { non_stop_pop_destroy(c.runtime as *mut _) };
                c.runtime = 0;
            }
            if let Some(s) = SERVICES.get() {
                c.title.restore(s);
            }
        }
    });
}
#[cfg(test)]
mod tests;
