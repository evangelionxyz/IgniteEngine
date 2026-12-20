// Copyright (c) 2026 Evangelion Manuhutu

use crate::types::IgniteEngineStatus;
use std::ffi::c_char;

unsafe extern "C" {
    /// Applies the previous editor undoable change.
    pub fn Ignite_Editor_Undo() -> bool;

    /// Reapplies the next editor change.
    pub fn Ignite_Editor_Redo() -> bool;

    /// Reports whether an editor undo is available.
    pub fn Ignite_Editor_CanUndo() -> bool;

    /// Reports whether an editor redo is available.
    pub fn Ignite_Editor_CanRedo() -> bool;

    /// Returns the name of the next editor undo operation.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Editor_GetUndoName() -> *const c_char;

    /// Returns the name of the next editor redo operation.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Editor_GetRedoName() -> *const c_char;

    /// Returns editor undo history as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Editor_GetUndoHistoryJson() -> *const c_char;

    /// Returns engine status as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Editor_GetEngineStatusJson() -> *const c_char;

    /// Reads flat engine/asset-worker status without JSON overhead.
    pub fn Ignite_Editor_GetEngineStatus(out_status: *mut IgniteEngineStatus) -> bool;
}
