mod engine;
mod panels;
mod theme;
mod workspace;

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
        let bounds = Bounds::centered(None, size(px(1600.0), px(960.0)), cx);
        let initial_project = startup_project.clone();
        cx.open_window(
            WindowOptions {
                window_bounds: Some(WindowBounds::Windowed(bounds)),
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
