//! Library root for the GPUI-based Ignite Editor.
//!
//! Exposing editor modules as a library allows headless `#[gpui::test]`
//! integration tests under `tests/` to mount panels against a mock backend.

pub mod engine;
pub mod floating_window;
pub mod layout_persistence;
pub mod mock_engine;
pub mod panels;
pub mod recent_projects;
pub mod selection;
pub mod theme;
pub mod ui;
pub mod workspace;
