//! Application entry point for the GPUI-based Ignite Editor.
//!
//! Startup arguments can select a project with `--project <path>`, while
//! native engine shutdown is deferred until the GPUI event loop has exited.

use std::time::Duration;

use gpui::{App, Bounds, WindowBounds, WindowOptions, prelude::*, px, size};
use gpui_platform::application;
use ignite_editor::{engine, ui, workspace::EditorWorkspace};

struct StartupArgs {
    project: Option<String>,
    agent_port: u16,
    no_agent_server: bool,
    watch_cmd: Option<String>,
    watch_res: Option<String>,
    script: Option<String>,
}

fn parse_startup_args() -> StartupArgs {
    let mut out = StartupArgs {
        project: None,
        agent_port: 19470,
        no_agent_server: false,
        watch_cmd: None,
        watch_res: None,
        script: None,
    };
    let mut args = std::env::args().skip(1);
    while let Some(arg) = args.next() {
        if arg == "--project" {
            if let Some(p) = args.next() {
                out.project = Some(p);
            }
        } else if let Some(p) = arg.strip_prefix("--project=") {
            out.project = Some(p.to_string());
        } else if arg == "--agent-port" {
            if let Some(v) = args.next().and_then(|s| s.parse::<u16>().ok()) {
                out.agent_port = v;
            }
        } else if let Some(v) = arg.strip_prefix("--agent-port=").and_then(|s| s.parse::<u16>().ok()) {
            out.agent_port = v;
        } else if arg == "--no-agent-server" {
            out.no_agent_server = true;
        } else if arg == "--watch-command-file" {
            out.watch_cmd = args.next();
        } else if let Some(v) = arg.strip_prefix("--watch-command-file=") {
            out.watch_cmd = Some(v.to_string());
        } else if arg == "--response-file" {
            out.watch_res = args.next();
        } else if let Some(v) = arg.strip_prefix("--response-file=") {
            out.watch_res = Some(v.to_string());
        } else if arg == "--command-script" {
            out.script = args.next();
        } else if let Some(v) = arg.strip_prefix("--command-script=") {
            out.script = Some(v.to_string());
        } else if arg.ends_with(".ixproj") {
            out.project = Some(arg);
        }
    }
    out
}

fn main() {
    env_logger::Builder::from_env(env_logger::Env::default().default_filter_or("info")).init();
    let startup_args = parse_startup_args();
    {
        let watch_cmd_c = startup_args.watch_cmd.as_deref().and_then(|s| std::ffi::CString::new(s).ok());
        let watch_res_c = startup_args.watch_res.as_deref().and_then(|s| std::ffi::CString::new(s).ok());
        let script_c = startup_args.script.as_deref().and_then(|s| std::ffi::CString::new(s).ok());
        unsafe {
            ignite_engine_sys::Ignite_Agent_Configure(
                startup_args.agent_port,
                startup_args.no_agent_server,
                watch_cmd_c.as_ref().map_or(std::ptr::null(), |c| c.as_ptr()),
                watch_res_c.as_ref().map_or(std::ptr::null(), |c| c.as_ptr()),
                script_c.as_ref().map_or(std::ptr::null(), |c| c.as_ptr()),
            );
        }
    }
    let startup_project = startup_args.project;

    application().run(move |cx: &mut App| {
        ui::theme::load_editor_fonts(cx);
        let bounds = Bounds::centered(None, size(px(1600.0), px(960.0)), cx);
        let initial_project = startup_project.clone();
        cx.open_window(
            WindowOptions {
                window_bounds: Some(WindowBounds::Maximized(bounds)),
                titlebar: Some(gpui::TitlebarOptions {
                    title: Some("Ignite Editor".into()),
                    appears_transparent: true,
                    ..Default::default()
                }),
                // Keep real-time rendering unthrottled while active; only lower
                // the frame rate when the window is unfocused.
                inactive_frame_interval: Some(Duration::from_millis(50)),
                low_power_frame_interval: None,
                thermal_frame_interval: None,
                ..Default::default()
            },
            move |window, cx| cx.new(|cx| EditorWorkspace::new(window, initial_project, cx)),
        )
        .detach_and_log_err(cx);

        cx.activate(true);
    });

    // Shut down the native C++ engine & SDL3 after GPUI's event loop has exited
    // so SDL_DestroyWindow cannot re-enter GPUI while `App` is mutably borrowed.
    engine::shutdown_global_engine();
}
