//! Reusable spring motion presets and entrance animations for the Ignite Editor.
//!
//! Centralizes the physics parameters originally introduced in `viewport.rs`
//! and `controls.rs` so popups, collapsible cards, sidebars, and stage rails
//! share a cohesive, responsive feel.

use std::sync::atomic::{AtomicBool, Ordering};
use std::time::Duration;

use gpui::{Animation, SpringAnimation, SpringConfig, SpringPlayback, SpringTarget, sampled_easing};

/// Crisp spring for micro-interactions: switches, checkboxes, stage pills, active strips.
pub const SPRING_SNAPPY: SpringConfig = SpringConfig::new(900.0, 56.0, 1.0);

/// Smooth, critically-feeling spring for sidebars, auto-hide flyouts, and collapsible cards.
pub const SPRING_PANEL: SpringConfig = SpringConfig::new(720.0, 50.0, 1.0);

/// Slightly lively spring for modals, popovers, context menus, and tooltip entrances.
pub const SPRING_POPUP: SpringConfig = SpringConfig::new(820.0, 48.0, 1.0);

static REDUCE_MOTION: AtomicBool = AtomicBool::new(cfg!(test));

/// Returns whether reduced-motion mode is active (defaults to `true` in unit/headless tests).
pub fn reduce_motion_enabled() -> bool {
    REDUCE_MOTION.load(Ordering::Relaxed)
}

/// Enables or disables reduced-motion mode globally.
pub fn set_reduce_motion(enabled: bool) {
    REDUCE_MOTION.store(enabled, Ordering::Relaxed);
}

/// Creates a stateful spring targeting `target`, snapping immediately when reduced motion is enabled.
pub fn spring_to<T: SpringTarget>(config: SpringConfig, target: T) -> SpringAnimation<T> {
    let anim = SpringAnimation::new(config).to(target);
    if reduce_motion_enabled() {
        anim.playback(SpringPlayback::Completed)
    } else {
        anim
    }
}

/// Creates a spring snapped immediately to `target` without animating (e.g., during resize).
pub fn spring_snapped<T: SpringTarget>(config: SpringConfig, target: T) -> SpringAnimation<T> {
    SpringAnimation::new(config)
        .to(target)
        .playback(SpringPlayback::Completed)
}

/// Creates a stateful spring initialized at `from` and targeting `to`.
pub fn spring_from_to<T: SpringTarget>(
    config: SpringConfig,
    from: T,
    to: T,
) -> SpringAnimation<T> {
    let anim = SpringAnimation::new(config).to(to).from(from);
    if reduce_motion_enabled() {
        anim.playback(SpringPlayback::Completed)
    } else {
        anim
    }
}

/// Builds a duration-based spring-sampled entrance animation for popups, menus, and modals.
pub fn popup_entrance_animation() -> Animation {
    if reduce_motion_enabled() {
        return Animation::new(Duration::from_millis(1)).with_easing(|_| 1.0);
    }
    let (dur, easing) = sampled_easing(SPRING_POPUP, 0.02);
    Animation::new(dur.min(Duration::from_millis(145))).with_easing(easing)
}

/// Builds a duration-based spring-sampled entrance animation for collapsible panels and cards.
pub fn panel_entrance_animation() -> Animation {
    if reduce_motion_enabled() {
        return Animation::new(Duration::from_millis(1)).with_easing(|_| 1.0);
    }
    let (dur, easing) = sampled_easing(SPRING_PANEL, 0.02);
    Animation::new(dur.min(Duration::from_millis(160))).with_easing(easing)
}

/// Builds a fast cubic-out fade animation for subtle backdrop dimming.
pub fn backdrop_fade_animation() -> Animation {
    if reduce_motion_enabled() {
        return Animation::new(Duration::from_millis(1)).with_easing(|_| 1.0);
    }
    Animation::new(Duration::from_millis(90)).with_easing(|p| 1.0 - (1.0 - p).powi(3))
}
