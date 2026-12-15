//! Modifier-based multi-selection shared by editor panels.

use std::collections::HashSet;
use std::hash::Hash;

/// Ordered selection state with an active item and a stable range anchor.
///
/// `order` passed to [`SelectionState::select_click`] defines range semantics;
/// panels should pass their current visible row or tile order.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct SelectionState<T> {
    selected: Vec<T>,
    primary: Option<T>,
    anchor: Option<T>,
}

impl<T> Default for SelectionState<T> {
    fn default() -> Self {
        Self {
            selected: Vec::new(),
            primary: None,
            anchor: None,
        }
    }
}

impl<T: Clone + Eq + Hash> SelectionState<T> {
    /// Returns selected values in stable display order or Ctrl-click order.
    pub fn selected(&self) -> &[T] {
        &self.selected
    }

    /// Returns the active selected value, if any.
    pub fn primary(&self) -> Option<&T> {
        self.primary.as_ref()
    }

    /// Returns the stable endpoint used by the next Shift-click range.
    pub fn anchor(&self) -> Option<&T> {
        self.anchor.as_ref()
    }

    /// Reports whether `value` is currently selected.
    pub fn contains(&self, value: &T) -> bool {
        self.selected.iter().any(|selected| selected == value)
    }

    /// Replaces the selection, removing duplicates while preserving input order.
    pub fn replace(&mut self, values: impl IntoIterator<Item = T>) {
        let mut seen = HashSet::new();
        self.selected = values
            .into_iter()
            .filter(|value| seen.insert(value.clone()))
            .collect();
        self.primary = self.selected.last().cloned();
        self.anchor = self.primary.clone();
    }

    /// Makes an already-selected value primary and uses it as the range anchor.
    ///
    /// Returns `false` without changing state when `value` is not selected.
    pub fn set_primary(&mut self, value: &T) -> bool {
        if !self.contains(value) {
            return false;
        }
        self.primary = Some(value.clone());
        self.anchor = Some(value.clone());
        true
    }

    /// Selects one value and uses it as the next range anchor.
    pub fn set_single(&mut self, value: Option<T>) {
        self.selected.clear();
        if let Some(value) = value {
            self.selected.push(value.clone());
            self.primary = Some(value.clone());
            self.anchor = Some(value);
        } else {
            self.primary = None;
            self.anchor = None;
        }
    }

    /// Clears all selected values and range state.
    pub fn clear(&mut self) {
        self.set_single(None);
    }

    /// Removes values that no longer exist, preserving the remaining order.
    pub fn retain(&mut self, mut keep: impl FnMut(&T) -> bool) {
        self.selected.retain(|value| keep(value));
        if !self.primary.as_ref().is_some_and(&mut keep) {
            self.primary = self.selected.last().cloned();
        }
        if !self.anchor.as_ref().is_some_and(&mut keep) {
            self.anchor = self.primary.clone();
        }
    }

    /// Applies a click: Shift selects an inclusive range, Ctrl toggles one item,
    /// and a plain click replaces the selection. Clicking empty space clears only
    /// when no modifier is held.
    pub fn select_click(&mut self, target: Option<T>, control: bool, shift: bool, order: &[T]) {
        let Some(target) = target else {
            if !control && !shift {
                self.clear();
            }
            return;
        };

        if shift {
            let Some(anchor) = self.anchor.clone() else {
                self.set_single(Some(target));
                return;
            };
            let Some(a) = order.iter().position(|value| value == &anchor) else {
                self.set_single(Some(target));
                return;
            };
            let Some(b) = order.iter().position(|value| value == &target) else {
                self.set_single(Some(target));
                return;
            };
            let (lo, hi) = if a <= b { (a, b) } else { (b, a) };
            self.replace(order[lo..=hi].iter().cloned());
            self.primary = Some(target);
            // `replace` moves the anchor; restore the original Shift endpoint.
            self.anchor = Some(anchor);
        } else if control {
            if let Some(index) = self.selected.iter().position(|value| value == &target) {
                self.selected.remove(index);
                if self.primary.as_ref() == Some(&target) {
                    self.primary = self.selected.last().cloned();
                }
            } else {
                self.selected.push(target.clone());
                self.primary = Some(target.clone());
            }
            self.anchor = Some(target);
        } else {
            self.set_single(Some(target));
        }
    }
}

#[cfg(test)]
mod tests {
    use super::SelectionState;

    #[test]
    fn shift_selects_inclusive_ranges_in_both_directions() {
        let order = [10, 20, 30, 40, 50];
        let mut selection = SelectionState::default();
        selection.select_click(Some(20), false, false, &order);
        selection.select_click(Some(40), false, true, &order);
        assert_eq!(selection.selected(), &[20, 30, 40]);
        assert_eq!(selection.primary(), Some(&40));
        assert_eq!(selection.anchor(), Some(&20));

        selection.select_click(Some(10), false, true, &order);
        assert_eq!(selection.selected(), &[10, 20]);
        assert_eq!(selection.primary(), Some(&10));
        assert_eq!(selection.anchor(), Some(&20));
    }

    #[test]
    fn control_toggles_individual_items_and_keeps_a_valid_primary() {
        let order = [1, 2, 3];
        let mut selection = SelectionState::default();
        selection.select_click(Some(1), false, false, &order);
        selection.select_click(Some(3), true, false, &order);
        assert_eq!(selection.selected(), &[1, 3]);
        assert_eq!(selection.primary(), Some(&3));

        selection.select_click(Some(3), true, false, &order);
        assert_eq!(selection.selected(), &[1]);
        assert_eq!(selection.primary(), Some(&1));
    }

    #[test]
    fn changing_primary_preserves_the_batch_and_moves_the_range_anchor() {
        let mut selection = SelectionState::default();
        selection.replace([1, 2, 3]);

        assert!(selection.set_primary(&2));
        assert_eq!(selection.selected(), &[1, 2, 3]);
        assert_eq!(selection.primary(), Some(&2));
        assert_eq!(selection.anchor(), Some(&2));
        assert!(!selection.set_primary(&4));
        assert_eq!(selection.primary(), Some(&2));
    }

    #[test]
    fn empty_click_and_replacement_reset_selection_safely() {
        let mut selection = SelectionState::default();
        selection.replace([4, 4, 5]);
        assert_eq!(selection.selected(), &[4, 5]);
        selection.select_click(None, true, false, &[]);
        assert_eq!(selection.selected(), &[4, 5]);
        selection.select_click(None, false, false, &[]);
        assert!(selection.selected().is_empty());
        assert_eq!(selection.anchor(), None);
    }
}
