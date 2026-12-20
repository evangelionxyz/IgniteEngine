//! Application entry point for the GPUI-based Ignite Editor.
//!
//! Startup arguments can select a project with `--project <path>`, while
//! native engine shutdown is deferred until the GPUI event loop has exited.

mod engine;
mod floating_window;
mod layout_persistence;
mod panels;
mod selection;
mod theme;
mod ui;
mod workspace;

use std::time::Duration;

use gpui::{App, Bounds, WindowBounds, WindowOptions, prelude::*, px, size};
use gpui_platform::application;
use workspace::EditorWorkspace;

fn parse_startup_project() -> Option<String> {
    let mut args = std::env::args().skip(1);
    while let Some(arg) = args.next() {
        if arg == "--project" {
            if let Some(p) = args.next() {
                return Some(p);
            }
        } else if let Some(p) = arg.strip_prefix("--project=") {
            return Some(p.to_string());
        } else if arg.ends_with(".ixproj") {
            return Some(arg);
        }
    }
    None
}

fn main() {
    env_logger::Builder::from_env(env_logger::Env::default().default_filter_or("info")).init();
    let startup_project = parse_startup_project();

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
