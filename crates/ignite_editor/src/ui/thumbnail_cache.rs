//! Shared GPU thumbnail cache used across Content Browser, Inspector slots, and Asset Registry.
//!
//! Stores decoded GPUI `RenderImage` handles keyed by Ignite `AssetHandle` (`u64`) and
//! enforces a per-frame polling budget so large directories never stall the UI thread.

use std::collections::HashMap;
use std::sync::Arc;

use gpui::RenderImage;

use crate::ui::rgba_to_gpui_render_image;

/// Cache entry lifecycle for an asset thumbnail.
#[derive(Clone)]
pub enum ThumbnailState {
    Ready(Arc<RenderImage>),
    Pending,
    Unavailable,
}

/// Bounded-budget shared cache mapping `AssetHandle` to decoded GPU `RenderImage`.
pub struct AssetThumbnailCache {
    entries: HashMap<u64, ThumbnailState>,
    has_pending: bool,
    frame_budget: usize,
}

impl Default for AssetThumbnailCache {
    fn default() -> Self {
        Self {
            entries: HashMap::new(),
            has_pending: false,
            frame_budget: 8,
        }
    }
}

impl AssetThumbnailCache {
    /// Creates an empty cache with a default per-frame poll budget.
    pub fn new() -> Self {
        Self::default()
    }

    /// Resets the per-frame polling budget and pending flag for a new tick.
    pub fn begin_frame(&mut self, budget: usize) {
        self.frame_budget = budget;
        self.has_pending = false;
    }

    /// Returns a ready `RenderImage` without triggering backend polling.
    pub fn get_cached(&self, handle: u64) -> Option<Arc<RenderImage>> {
        match self.entries.get(&handle) {
            Some(ThumbnailState::Ready(img)) => Some(img.clone()),
            _ => None,
        }
    }

    /// Returns a cached thumbnail, or polls `poll_fn` if within the current frame budget.
    pub fn poll_with<F>(&mut self, handle: u64, poll_fn: F) -> Option<Arc<RenderImage>>
    where
        F: FnOnce(u64) -> Result<Option<(u32, u32, Vec<u8>)>, ()>,
    {
        if handle == 0 {
            return None;
        }
        match self.entries.get(&handle) {
            Some(ThumbnailState::Ready(img)) => return Some(img.clone()),
            Some(ThumbnailState::Unavailable) => return None,
            Some(ThumbnailState::Pending) | None => {}
        }
        if self.frame_budget == 0 {
            self.has_pending = true;
            return None;
        }
        self.frame_budget -= 1;
        match poll_fn(handle) {
            Ok(Some((w, h, rgba))) => {
                if let Some(ri) = rgba_to_gpui_render_image(w, h, rgba) {
                    self.entries.insert(handle, ThumbnailState::Ready(ri.clone()));
                    Some(ri)
                } else {
                    self.entries.insert(handle, ThumbnailState::Unavailable);
                    None
                }
            }
            Ok(None) => {
                self.entries.insert(handle, ThumbnailState::Pending);
                self.has_pending = true;
                None
            }
            Err(()) => {
                self.entries.insert(handle, ThumbnailState::Unavailable);
                None
            }
        }
    }

    /// Drops the cached entry for `handle` so it re-polls on next render (e.g., after reimport).
    pub fn invalidate(&mut self, handle: u64) {
        self.entries.remove(&handle);
    }

    /// Drops all cached entries matching `predicate`.
    pub fn invalidate_where<F: Fn(u64) -> bool>(&mut self, predicate: F) {
        self.entries.retain(|&h, _| !predicate(h));
    }

    /// Removes all cached thumbnails (e.g., when switching or closing projects).
    pub fn clear(&mut self) {
        self.entries.clear();
        self.has_pending = false;
    }

    /// Reports whether at least one requested thumbnail is still waiting to load.
    pub fn has_pending(&self) -> bool {
        self.has_pending
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn thumbnail_cache_respects_budget_transitions_and_invalidation() {
        let mut cache = AssetThumbnailCache::new();
        cache.begin_frame(1);

        // First call returns Pending -> consumes budget.
        assert!(cache.poll_with(10, |_| Ok(None)).is_none());
        assert!(cache.has_pending());

        // Second call exceeds budget -> skips polling callback.
        let mut called = false;
        assert!(
            cache
                .poll_with(20, |_| {
                    called = true;
                    Ok(Some((1, 1, vec![255, 0, 0, 255])))
                })
                .is_none()
        );
        assert!(!called);

        // Next frame resolves 10 as Ready and 20 as Unavailable.
        cache.begin_frame(2);
        let ready = cache.poll_with(10, |_| Ok(Some((1, 1, vec![10, 20, 30, 255]))));
        assert!(ready.is_some());
        assert!(cache.get_cached(10).is_some());
        assert!(cache.poll_with(20, |_| Err(())).is_none());

        // Unavailable entries do not re-poll until invalidated.
        let mut repolled = false;
        assert!(
            cache
                .poll_with(20, |_| {
                    repolled = true;
                    Ok(None)
                })
                .is_none()
        );
        assert!(!repolled);

        // Invalidate re-opens entry for polling.
        cache.invalidate(10);
        assert!(cache.get_cached(10).is_none());

        cache.clear();
        assert!(!cache.has_pending());
    }
}
