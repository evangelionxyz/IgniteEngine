// Copyright (c) 2026 Evangelion Manuhutu

use crate::{AssetType, UUID};
use serde::{Deserialize, Serialize};
use std::fmt;

pub type AssetHandle = UUID;

/// Asset lifecycle state machine.
/// Managed by Rust, observed by C++ via FFI.
///
/// State transitions:
///   Unloaded : Queued    (import requested)
///   Queued   : Loading   (C++ picks up from import queue)
///   Loading  : Ready     (C++ finishes importing)
///   Ready    : Dirty     (asset modified, needs re-save/re-import)
///   Dirty    : Ready     (re-saved)
///   Ready    : Unloading (unload requested)
///   Unloading: Unloaded  (C++ finishes cleanup)
///   Any      : Unloaded  (force unload / error)
#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub enum AssetState {
    Unloaded = 0,
    Queued = 1,
    Loading = 2,
    Ready = 3,
    Dirty = 4,
    Unloading = 5,
}

impl Default for AssetState {
    fn default() -> Self {
        AssetState::Unloaded
    }
}

impl fmt::Display for AssetState {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            AssetState::Unloaded => write!(f, "Unloaded"),
            AssetState::Queued => write!(f, "Queued"),
            AssetState::Loading => write!(f, "Loading"),
            AssetState::Ready => write!(f, "Ready"),
            AssetState::Dirty => write!(f, "Dirty"),
            AssetState::Unloading => write!(f, "Unloading"),
        }
    }
}

#[repr(C)]
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct Asset {
    pub handle: AssetHandle,
    pub asset_type: AssetType,
    pub state: AssetState,
    pub is_dirty: bool,
}

impl Asset {
    pub fn new(handle: AssetHandle, asset_type: AssetType) -> Self {
        Self {
            handle,
            asset_type,
            ..Default::default()
        }
    }
}

impl Default for Asset {
    fn default() -> Self {
        Self {
            handle: AssetHandle::NULL,
            asset_type: AssetType::Invalid,
            state: AssetState::Unloaded,
            is_dirty: false,
        }
    }
}

impl fmt::Display for Asset {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(
            f,
            "type: {} handle: {} state: {}",
            self.asset_type, self.handle, self.state
        )
    }
}

#[repr(C)]
#[derive(Debug, Clone, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub struct AssetMetaData {
    pub filepath: String,
    pub asset_type: AssetType,
}

impl AssetMetaData {
    pub fn new(filepath: impl Into<String>, asset_type: AssetType) -> Self {
        Self {
            filepath: filepath.into(),
            asset_type,
        }
    }
}
