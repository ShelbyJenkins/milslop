use std::{
    env,
    ffi::OsString,
    fmt::Write as _,
    io, mem,
    os::windows::{
        ffi::OsStrExt,
        io::{AsRawHandle, FromRawHandle, OwnedHandle},
    },
    path::Path,
    process::Stdio,
    ptr, slice, thread,
    time::Duration,
};

use tokio::{
    io::{AsyncBufReadExt, AsyncWriteExt, BufReader},
    net::windows::named_pipe::{ClientOptions, NamedPipeClient, NamedPipeServer, ServerOptions},
    process::Command,
    sync::oneshot,
    time,
};
use windows_sys::Win32::{
    Foundation::{
        ERROR_ACCESS_DENIED, ERROR_ALREADY_EXISTS, ERROR_FILE_NOT_FOUND, ERROR_PIPE_BUSY,
        GENERIC_ALL, GetLastError, HANDLE, HWND, LPARAM, LocalFree,
    },
    Security::{
        Authorization::{ConvertStringSecurityDescriptorToSecurityDescriptorW, SDDL_REVISION_1},
        GetLengthSid, GetTokenInformation, SECURITY_ATTRIBUTES, SECURITY_MAX_SID_SIZE, TOKEN_QUERY,
        TOKEN_USER, TokenUser,
    },
    System::{
        StationsAndDesktops::{
            CloseDesktop, CloseWindowStation, CreateDesktopW, CreateWindowStationW,
            GetProcessWindowStation, GetThreadDesktop, GetUserObjectInformationW,
            SetProcessWindowStation, UOI_NAME,
        },
        Threading::{
            CREATE_NO_WINDOW, CreateMutexW, CreateProcessW, GetCurrentProcess, GetCurrentThreadId,
            INFINITE, MUTEX_MODIFY_STATE, OpenMutexW, OpenProcessToken, PROCESS_INFORMATION,
            ReleaseMutex, STARTUPINFOW, SYNCHRONIZATION_SYNCHRONIZE, WaitForSingleObject,
        },
    },
    UI::WindowsAndMessaging::{
        EnumWindows, GW_OWNER, GWL_STYLE, GetWindow, GetWindowLongW, GetWindowThreadProcessId,
        IsWindowVisible, IsZoomed, SW_MAXIMIZE, ShowWindowAsync, WS_MAXIMIZEBOX,
    },
};

pub struct EndpointName {
    name: String,
    custom: bool,
}

enum DesktopProcess {
    ServingHost,
    ShowWorker,
    GameStation,
    GameWorker,
}

struct WindowStation(HANDLE);

impl Drop for WindowStation {
    fn drop(&mut self) {
        // SAFETY: the bootstrap owns the handle returned by CreateWindowStationW.
        unsafe { CloseWindowStation(self.0) };
    }
}

struct WorkerDesktop(HANDLE);

impl Drop for WorkerDesktop {
    fn drop(&mut self) {
        // SAFETY: the bootstrap owns the handle returned by CreateDesktopW.
        unsafe { CloseDesktop(self.0) };
    }
}

impl EndpointName {
    pub const INTERACTIVE: &str = r"WinSta0\Default";
    pub const DESKTOP_META: &str = "duct-tale/proxyDesktop";

    pub fn current_desktop() -> io::Result<String> {
        // SAFETY: Windows owns both borrowed handles for the calling process and thread.
        let station = Self::object_name(unsafe { GetProcessWindowStation() })?;
        let desktop = Self::object_name(unsafe { GetThreadDesktop(GetCurrentThreadId()) })?;
        Ok(format!(r"{station}\{desktop}"))
    }

    pub fn for_user() -> io::Result<Self> {
        Ok(Self {
            name: format!("duct-tale-enfusion-{}", Self::user_sid()?),
            custom: false,
        })
    }

    pub fn custom(name: OsString) -> io::Result<Self> {
        let name = name.into_string().unwrap_or_default();
        // The name is also the stem of the host's log file.
        if name.is_empty()
            || name.len() > 200
            || !name
                .chars()
                .all(|c| c.is_ascii_alphanumeric() || matches!(c, '-' | '_' | '.'))
        {
            return Err(io::Error::new(
                io::ErrorKind::InvalidInput,
                "invalid local pipe name",
            ));
        }
        Ok(Self { name, custom: true })
    }

    pub fn custom_name(&self) -> Option<&str> {
        self.custom.then_some(&self.name)
    }

    fn user_sid() -> io::Result<String> {
        let mut raw = ptr::null_mut();
        // SAFETY: the process pseudo-handle is valid and raw receives the new token handle.
        if unsafe { OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &mut raw) } == 0 {
            return Err(io::Error::last_os_error());
        }
        // SAFETY: OpenProcessToken transferred this handle to us.
        let token = unsafe { OwnedHandle::from_raw_handle(raw) };
        #[repr(C)]
        struct User {
            header: TOKEN_USER,
            sid: [u8; SECURITY_MAX_SID_SIZE as usize],
        }
        let mut user = mem::MaybeUninit::<User>::uninit();
        let mut size = 0;
        // SAFETY: the aligned buffer holds TOKEN_USER and the largest SID Windows can return.
        if unsafe {
            GetTokenInformation(
                token.as_raw_handle(),
                TokenUser,
                user.as_mut_ptr().cast(),
                size_of::<User>() as u32,
                &mut size,
            )
        } == 0
        {
            return Err(io::Error::last_os_error());
        }
        // SAFETY: Windows initialized the header and its SID inside the still-live buffer.
        let sid = unsafe { (*user.as_ptr()).header.User.Sid };
        let bytes = unsafe { slice::from_raw_parts(sid.cast::<u8>(), GetLengthSid(sid) as usize) };
        let mut name = String::new();
        for byte in bytes {
            write!(name, "{byte:02x}").expect("writing to a String is infallible");
        }
        Ok(name)
    }

    pub fn path(&self) -> String {
        format!(r"\\.\pipe\{}", self.name)
    }

    pub fn on_serving_desktop(&self) -> io::Result<bool> {
        // SAFETY: both borrowed handles belong to this process and thread.
        let station = Self::object_name(unsafe { GetProcessWindowStation() })?;
        if !station.eq_ignore_ascii_case("WinSta0") {
            return Err(io::Error::other(
                "the host requires the interactive window station",
            ));
        }
        let desktop = format!("Duct-{}", self.name);
        let current = Self::object_name(unsafe { GetThreadDesktop(GetCurrentThreadId()) })?;
        if current.eq_ignore_ascii_case(&desktop) {
            return Ok(true);
        }
        match ClientOptions::new().open(self.path()) {
            Ok(_) => return Ok(false),
            Err(e) if e.raw_os_error() == Some(ERROR_PIPE_BUSY as i32) => return Ok(false),
            Err(e) if e.kind() == io::ErrorKind::NotFound => {}
            Err(e) => return Err(e),
        }

        let name: Vec<_> = format!("{desktop}\0").encode_utf16().collect();
        let attrs = SECURITY_ATTRIBUTES {
            nLength: size_of::<SECURITY_ATTRIBUTES>() as u32,
            lpSecurityDescriptor: ptr::null_mut(),
            bInheritHandle: 1,
        };
        // The inherited desktop handle keeps it alive across the bootstrap's exit.
        // SAFETY: the name is terminated, the reserved parameters are null and attrs is live.
        let handle = unsafe {
            CreateDesktopW(
                name.as_ptr(),
                ptr::null(),
                ptr::null(),
                0,
                GENERIC_ALL,
                &attrs,
            )
        };
        if handle.is_null() {
            return Err(io::Error::last_os_error());
        }
        let result = self.start_on_desktop(
            &env::current_exe()?,
            &format!(r"WinSta0\{desktop}"),
            DesktopProcess::ServingHost,
        );
        // SAFETY: the bootstrap owns the handle returned by CreateDesktopW.
        unsafe { CloseDesktop(handle) };
        result.map(|_| false)
    }

    fn object_name(handle: HANDLE) -> io::Result<String> {
        let mut name = [0u16; 256];
        let mut bytes = 0;
        // SAFETY: the buffer and its byte length agree. Windows includes the terminator in bytes.
        if unsafe {
            GetUserObjectInformationW(
                handle,
                UOI_NAME,
                name.as_mut_ptr().cast(),
                size_of_val(&name) as u32,
                &mut bytes,
            )
        } == 0
        {
            return Err(io::Error::last_os_error());
        }
        Ok(String::from_utf16_lossy(
            &name[..(bytes as usize / 2).saturating_sub(1)],
        ))
    }

    fn start_on_desktop(
        &self,
        executable: &Path,
        desktop: &str,
        process: DesktopProcess,
    ) -> io::Result<OwnedHandle> {
        // An inherited desktop handle can take precedence over lpDesktop for a worker.
        let worker = |flag| {
            (
                format!("\"{}\" {flag} {}", executable.display(), self.name),
                0,
            )
        };
        let (command, inherit_handles) = match process {
            DesktopProcess::ServingHost => (self.host_command(executable)?, 1),
            DesktopProcess::ShowWorker => worker("--show-worker"),
            DesktopProcess::GameStation => worker("--game-station"),
            DesktopProcess::GameWorker => worker("--game-worker"),
        };
        let path: Vec<_> = executable.as_os_str().encode_wide().chain([0]).collect();
        let mut command: Vec<_> = command.encode_utf16().chain([0]).collect();
        let mut desktop: Vec<_> = desktop.encode_utf16().chain([0]).collect();
        let startup = STARTUPINFOW {
            cb: size_of::<STARTUPINFOW>() as u32,
            lpDesktop: desktop.as_mut_ptr(),
            ..Default::default()
        };
        let mut child = PROCESS_INFORMATION::default();
        // SAFETY: all strings, the mutable command line and output live across CreateProcessW.
        if unsafe {
            CreateProcessW(
                path.as_ptr(),
                command.as_mut_ptr(),
                ptr::null(),
                ptr::null(),
                inherit_handles,
                CREATE_NO_WINDOW,
                ptr::null(),
                ptr::null(),
                &startup,
                &mut child,
            )
        } == 0
        {
            return Err(io::Error::last_os_error());
        }
        // SAFETY: a successful CreateProcessW transferred both handles to the bootstrap.
        unsafe {
            drop(OwnedHandle::from_raw_handle(child.hThread));
            Ok(OwnedHandle::from_raw_handle(child.hProcess))
        }
    }

    pub async fn show_worker(desktop: &str) -> io::Result<NamedPipeServer> {
        let name = Self::custom(
            format!(
                "duct-show-{}",
                enfusion_logistics::launch::LaunchId::generate().token()
            )
            .into(),
        )?;
        let mut listener =
            Listener::bind(&name)?.ok_or_else(|| io::Error::from(io::ErrorKind::AddrInUse))?;
        name.start_on_desktop(&env::current_exe()?, desktop, DesktopProcess::ShowWorker)?;
        time::timeout(Duration::from_secs(8), listener.accept()).await?
    }

    pub async fn game_worker(
        executable: &Path,
        kind: enfusion_logistics::GameProcessKind,
        target: Option<&str>,
    ) -> io::Result<(NamedPipeServer, String)> {
        use enfusion_logistics::GameProcessKind;
        let name = Self::custom(
            format!(
                "duct-game-{}",
                enfusion_logistics::launch::LaunchId::generate().token()
            )
            .into(),
        )?;
        let mut listener = Listener::bind(&name)?.ok_or(io::ErrorKind::AddrInUse)?;
        let desktop = target.map_or_else(Self::current_desktop, |name| Ok(name.to_owned()))?;
        let process = match (kind, target) {
            (GameProcessKind::Client, None) => DesktopProcess::GameStation,
            _ => DesktopProcess::GameWorker,
        };
        name.start_on_desktop(executable, &desktop, process)?;
        time::timeout(Duration::from_secs(8), async {
            let mut pipe = listener.accept().await?;
            let mut line = String::new();
            BufReader::new(&mut pipe).read_line(&mut line).await?;
            let placement =
                serde_json::from_str::<Result<String, String>>(&line)?.map_err(io::Error::other)?;
            let valid = match (kind, target) {
                (GameProcessKind::Client, None) => placement.starts_with("Service-"),
                _ => placement.eq_ignore_ascii_case(&desktop),
            };
            if !valid {
                return Err(io::Error::other(format!(
                    "game worker reported {placement}"
                )));
            }
            Ok((pipe, placement))
        })
        .await?
    }

    pub fn game_station(&self) -> io::Result<()> {
        use std::io::Write as _;
        let result = self.start_service_worker();
        if let Err(cause) = &result {
            let message: Result<String, _> = Err(cause.to_string());
            writeln!(self.worker_pipe()?, "{}", serde_json::to_string(&message)?)?;
        }
        result
    }

    fn start_service_worker(&self) -> io::Result<()> {
        // This bootstrap owns the station switch. The serving host stays on its private desktop.
        // SAFETY: a null name opens the logon's service station; null attributes prevent inheritance.
        let handle = unsafe { CreateWindowStationW(ptr::null(), 0, GENERIC_ALL, ptr::null()) };
        if handle.is_null() {
            return Err(io::Error::last_os_error());
        }
        let station = WindowStation(handle);
        let name = Self::object_name(station.0)?;
        if !name.starts_with("Service-") {
            return Err(io::Error::other(format!(
                "expected a service station, found {name}"
            )));
        }
        let wide: Vec<_> = self.name.encode_utf16().chain([0]).collect();
        // SAFETY: the original station is borrowed from this single-purpose process.
        let original = unsafe { GetProcessWindowStation() };
        if original.is_null() || unsafe { SetProcessWindowStation(station.0) } == 0 {
            return Err(io::Error::last_os_error());
        }
        // SAFETY: the name is terminated. Default security attributes make the handle private.
        let handle = unsafe {
            CreateDesktopW(
                wide.as_ptr(),
                ptr::null(),
                ptr::null(),
                0,
                GENERIC_ALL,
                ptr::null(),
            )
        };
        let desktop = if handle.is_null() {
            Err(io::Error::last_os_error())
        } else {
            Ok(WorkerDesktop(handle))
        };
        // SAFETY: the bootstrap still owns its original association and both stations are live.
        if unsafe { SetProcessWindowStation(original) } == 0 {
            return Err(io::Error::last_os_error());
        }
        let _desktop = desktop?;
        let worker = self.start_on_desktop(
            &env::current_exe()?,
            &format!(r"{name}\{}", self.name),
            DesktopProcess::GameWorker,
        )?;
        // SAFETY: the worker handle and its named desktop and station stay open through the wait.
        if unsafe { WaitForSingleObject(worker.as_raw_handle(), INFINITE) } != 0 {
            return Err(io::Error::last_os_error());
        }
        Ok(())
    }

    pub fn worker_pipe(&self) -> io::Result<std::fs::File> {
        std::fs::OpenOptions::new()
            .read(true)
            .write(true)
            .open(self.path())
    }

    pub fn maximize(pid: std::num::NonZeroU32) -> io::Result<()> {
        unsafe extern "system" fn main_window(window: HWND, data: LPARAM) -> i32 {
            // SAFETY: EnumWindows calls synchronously with a live window and our search result.
            let (pid, found) = unsafe { &mut *(data as *mut (u32, HWND)) };
            let mut owner = 0;
            unsafe {
                GetWindowThreadProcessId(window, &mut owner);
                if owner == *pid
                    && IsWindowVisible(window) != 0
                    && GetWindow(window, GW_OWNER).is_null()
                    && GetWindowLongW(window, GWL_STYLE) as u32 & WS_MAXIMIZEBOX != 0
                {
                    *found = window;
                    return 0;
                }
            }
            1
        }
        let deadline = std::time::Instant::now() + Duration::from_secs(5);
        let mut requested = ptr::null_mut();
        loop {
            let mut result: (u32, HWND) = (pid.get(), ptr::null_mut());
            // SAFETY: the caller retains the child. The callback selects its visible unowned window.
            unsafe {
                EnumWindows(Some(main_window), (&raw mut result) as LPARAM);
                if !result.1.is_null() {
                    if requested != result.1 && ShowWindowAsync(result.1, SW_MAXIMIZE) != 0 {
                        requested = result.1;
                    }
                    if requested == result.1 && IsZoomed(result.1) != 0 {
                        return Ok(());
                    }
                }
            }
            if std::time::Instant::now() >= deadline {
                return Err(io::Error::new(
                    io::ErrorKind::TimedOut,
                    "Workbench main window did not maximize",
                ));
            }
            thread::sleep(Duration::from_millis(50));
        }
    }

    fn startup_name(&self) -> Vec<u16> {
        format!("Global\\duct-mcp-start-{}\0", self.name.to_lowercase())
            .encode_utf16()
            .collect()
    }

    pub async fn connect(&self) -> io::Result<(ClientStream, Option<Startup>)> {
        let mut startup = None;
        loop {
            match ClientOptions::new().open(self.path()) {
                Ok(pipe) => return Ok((pipe, startup)),
                Err(e) if e.kind() == io::ErrorKind::NotFound => {
                    if startup.is_none()
                        && let Some(claim) = Startup::claim(self)?
                    {
                        startup = Some(claim);
                        self.start_host().await?;
                    }
                }
                Err(e) if e.raw_os_error() == Some(ERROR_PIPE_BUSY as i32) => {}
                Err(e) => {
                    return Err(io::Error::new(
                        e.kind(),
                        format!("Cannot connect to {}: {e}", self.path()),
                    ));
                }
            }
            time::sleep(Duration::from_millis(15)).await;
        }
    }

    async fn start_host(&self) -> io::Result<()> {
        let host = env::current_exe()?.with_file_name("duct-tale-enfusion-host.exe");
        host.metadata().map_err(|e| {
            io::Error::new(e.kind(), format!("Cannot start {}: {e}", host.display()))
        })?;
        let command_line = self.host_command(&host)?;
        // Only the native command line is data on stdin. The WMI invocation is constant.
        let mut broker = Command::new("powershell.exe")
            .args(["-NoLogo", "-NoProfile", "-NonInteractive", "-Command",
                "$ErrorActionPreference='Stop'; [Console]::InputEncoding=[Text.UTF8Encoding]::new($false); $r=([wmiclass]'Win32_Process').Create([Console]::In.ReadToEnd()); if ($r.ReturnValue -ne 0) { throw ('Win32_Process.Create returned ' + $r.ReturnValue) }"])
            .creation_flags(CREATE_NO_WINDOW)
            .stdin(Stdio::piped()).stdout(Stdio::null()).stderr(Stdio::piped()).kill_on_drop(true)
            .spawn().map_err(|e| io::Error::new(e.kind(), format!("Cannot start the Windows PowerShell WMI broker: {e}")))?;
        broker
            .stdin
            .take()
            .expect("broker stdin is piped")
            .write_all(command_line.as_bytes())
            .await?;
        let result = broker.wait_with_output().await?;
        if !result.status.success() {
            return Err(io::Error::other(format!(
                "Cannot start {} through WMI ({}): {}",
                host.display(),
                result.status,
                String::from_utf8_lossy(&result.stderr).trim()
            )));
        }
        Ok(())
    }

    fn host_command(&self, executable: &Path) -> io::Result<String> {
        let path = executable.to_str().ok_or_else(|| {
            io::Error::new(io::ErrorKind::InvalidData, "The host path is not Unicode")
        })?;
        Ok(match self.custom_name() {
            Some(name) => format!("\"{path}\" --pipe \"{name}\""),
            None => format!("\"{path}\""),
        })
    }
}

pub struct Listener {
    path: String,
    next: NamedPipeServer,
}

impl Listener {
    pub fn bind(name: &EndpointName) -> io::Result<Option<Self>> {
        let path = name.path();
        let mut descriptor = ptr::null_mut();
        // SAFETY: the descriptor string is terminated and Windows allocates the output on success.
        if unsafe {
            ConvertStringSecurityDescriptorToSecurityDescriptorW(
                windows_sys::w!("D:P(A;;GA;;;OW)"),
                SDDL_REVISION_1,
                &mut descriptor,
                ptr::null_mut(),
            )
        } == 0
        {
            return Err(io::Error::last_os_error());
        }
        let mut attrs = SECURITY_ATTRIBUTES {
            nLength: size_of::<SECURITY_ATTRIBUTES>() as u32,
            lpSecurityDescriptor: descriptor,
            bInheritHandle: 0,
        };
        // SAFETY: attrs and its owner-only descriptor live through CreateNamedPipeW.
        let pipe = unsafe {
            ServerOptions::new()
                .first_pipe_instance(true)
                .create_with_security_attributes_raw(&path, (&raw mut attrs).cast())
        };
        // SAFETY: the conversion allocated descriptor with LocalAlloc.
        unsafe { LocalFree(descriptor) };
        match pipe {
            Ok(next) => Ok(Some(Self { path, next })),
            Err(e) if e.raw_os_error() == Some(ERROR_ACCESS_DENIED as i32) => Ok(None),
            Err(e) => Err(e),
        }
    }

    pub async fn accept(&mut self) -> io::Result<NamedPipeServer> {
        loop {
            let connected = self.next.connect().await;
            let next = ServerOptions::new().create(&self.path)?;
            let incoming = mem::replace(&mut self.next, next);
            match connected {
                Ok(()) => return Ok(incoming),
                Err(e)
                    if matches!(
                        e.kind(),
                        io::ErrorKind::BrokenPipe | io::ErrorKind::NotConnected
                    ) => {}
                Err(e) => return Err(e),
            }
        }
    }
}

pub type ClientStream = NamedPipeClient;

pub struct Startup(OwnedHandle);

impl Startup {
    fn claim(name: &EndpointName) -> io::Result<Option<Self>> {
        // SAFETY: the name is terminated. A newly created mutex belongs to this thread.
        let raw = unsafe { CreateMutexW(ptr::null(), 1, name.startup_name().as_ptr()) };
        let code = unsafe { GetLastError() };
        if raw.is_null() {
            return Err(io::Error::from_raw_os_error(code as i32));
        }
        // SAFETY: CreateMutexW returned a new handle even if the mutex already existed.
        let handle = unsafe { OwnedHandle::from_raw_handle(raw) };
        Ok((code != ERROR_ALREADY_EXISTS).then(|| Self(handle)))
    }

    pub fn ended(name: &EndpointName) -> io::Result<oneshot::Receiver<()>> {
        let (done, ended) = oneshot::channel();
        // SAFETY: the name is terminated, and this handle will only wait for the startup owner.
        let raw = unsafe {
            OpenMutexW(
                SYNCHRONIZATION_SYNCHRONIZE | MUTEX_MODIFY_STATE,
                0,
                name.startup_name().as_ptr(),
            )
        };
        if raw.is_null() {
            let err = io::Error::last_os_error();
            if err.raw_os_error() == Some(ERROR_FILE_NOT_FOUND as i32) {
                return Ok(ended);
            }
            return Err(err);
        }
        // SAFETY: OpenMutexW transferred ownership of this handle.
        let handle = unsafe { OwnedHandle::from_raw_handle(raw) };
        thread::spawn(move || {
            // SAFETY: the handle stays open across the wait and the release on the acquiring thread.
            unsafe {
                WaitForSingleObject(handle.as_raw_handle(), INFINITE);
                ReleaseMutex(handle.as_raw_handle());
            }
            drop(handle);
            let _ = done.send(());
        });
        Ok(ended)
    }
}

impl Drop for Startup {
    fn drop(&mut self) {
        // SAFETY: the proxy owns this mutex on its single relay thread until the first reply.
        unsafe { ReleaseMutex(self.0.as_raw_handle()) };
    }
}
