//! Recent Projects persistence and strict C#-safe project name validation.
//!
//! Matches C++ `ignite::validation::ValidateProjectName` (`^[A-Za-z][A-Za-z0-9_]{1,63}$`
//! excluding Windows reserved device names) so generated `.csproj`, `.slnx`, and
//! C# namespaces are always clean and valid.

use std::path::{Path, PathBuf};
use std::time::{SystemTime, UNIX_EPOCH};

use serde::{Deserialize, Serialize};

const MAX_RECENT_PROJECTS: usize = 20;

const RESERVED_WINDOWS_NAMES: &[&str] = &[
    "CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8",
    "COM9", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9",
];

/// Strictly validates a project name for clean C# namespaces (`^[A-Za-z][A-Za-z0-9_]{1,63}$`).
pub fn validate_project_name(name: &str) -> Result<(), String> {
    let len = name.len();
    if len < 2 || len > 64 {
        return Err("Project name must be between 2 and 64 characters.".to_string());
    }
    let bytes = name.as_bytes();
    if !bytes[0].is_ascii_alphabetic() {
        return Err("Project name must start with an English letter (A-Z, a-z).".to_string());
    }
    if !bytes.iter().all(|b| b.is_ascii_alphanumeric() || *b == b'_') {
        return Err(
            "Only letters, digits, and underscores are allowed (no spaces, hyphens, or symbols)."
                .to_string(),
        );
    }
    let upper = name.to_ascii_uppercase();
    if RESERVED_WINDOWS_NAMES.contains(&upper.as_str()) {
        return Err(format!("'{name}' is a reserved Windows device name."));
    }
    Ok(())
}

/// One persisted entry in `%APPDATA%/IgniteEngine/RecentProjects.json`.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct RecentProjectEntry {
    pub name: String,
    pub ixproj_path: String,
    pub last_opened_unix: u64,
    #[serde(default)]
    pub pinned: bool,
}

/// Collection of recently opened Ignite projects.
#[derive(Clone, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct RecentProjectsStore {
    pub entries: Vec<RecentProjectEntry>,
}

impl RecentProjectsStore {
    /// Returns the default user-scoped path for `RecentProjects.json`.
    pub fn default_store_path() -> Option<PathBuf> {
        std::env::var("APPDATA").ok().map(|appdata| {
            PathBuf::from(appdata)
                .join("IgniteEngine")
                .join("RecentProjects.json")
        })
    }

    /// Loads recent projects from disk, returning an empty store on missing/corrupt files.
    pub fn load() -> Self {
        let Some(path) = Self::default_store_path() else {
            return Self::default();
        };
        Self::load_from_path(&path)
    }

    /// Loads recent projects from an explicit file path.
    pub fn load_from_path(path: &Path) -> Self {
        let Ok(raw) = std::fs::read_to_string(path) else {
            return Self::default();
        };
        let mut store: Self = serde_json::from_str(&raw).unwrap_or_default();
        store.sort_entries();
        store
    }

    /// Saves recent projects to the default user-scoped JSON file.
    pub fn save(&self) {
        if let Some(path) = Self::default_store_path() {
            self.save_to_path(&path);
        }
    }

    /// Saves recent projects to an explicit file path.
    pub fn save_to_path(&self, path: &Path) {
        if let Some(parent) = path.parent() {
            let _ = std::fs::create_dir_all(parent);
        }
        if let Ok(json) = serde_json::to_string_pretty(self) {
            let _ = std::fs::write(path, json);
        }
    }

    /// Records a project as opened, deduplicating by normalized path and keeping pinned items first.
    pub fn record_opened(&mut self, name: impl Into<String>, ixproj_path: impl Into<String>) {
        let raw_path = ixproj_path.into().replace('\\', "/");
        let norm_key = raw_path.to_ascii_lowercase();
        let now = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map(|d| d.as_secs())
            .unwrap_or(0);
        let name_str = name.into();

        if let Some(existing) = self
            .entries
            .iter_mut()
            .find(|e| e.ixproj_path.replace('\\', "/").to_ascii_lowercase() == norm_key)
        {
            existing.name = name_str;
            existing.ixproj_path = raw_path;
            existing.last_opened_unix = now;
        } else {
            self.entries.push(RecentProjectEntry {
                name: name_str,
                ixproj_path: raw_path,
                last_opened_unix: now,
                pinned: false,
            });
        }
        self.sort_entries();
        if self.entries.len() > MAX_RECENT_PROJECTS {
            self.entries.truncate(MAX_RECENT_PROJECTS);
        }
    }

    /// Toggles pinned state for the matching project path.
    pub fn toggle_pin(&mut self, ixproj_path: &str) {
        let norm_key = ixproj_path.replace('\\', "/").to_ascii_lowercase();
        if let Some(entry) = self
            .entries
            .iter_mut()
            .find(|e| e.ixproj_path.replace('\\', "/").to_ascii_lowercase() == norm_key)
        {
            entry.pinned = !entry.pinned;
        }
        self.sort_entries();
    }

    /// Removes the matching project path from the recent list.
    pub fn remove(&mut self, ixproj_path: &str) {
        let norm_key = ixproj_path.replace('\\', "/").to_ascii_lowercase();
        self.entries
            .retain(|e| e.ixproj_path.replace('\\', "/").to_ascii_lowercase() != norm_key);
    }

    fn sort_entries(&mut self) {
        self.entries.sort_by(|a, b| {
            b.pinned
                .cmp(&a.pinned)
                .then_with(|| b.last_opened_unix.cmp(&a.last_opened_unix))
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn validate_project_name_enforces_clean_csharp_identifier() {
        assert!(validate_project_name("MyGame").is_ok());
        assert!(validate_project_name("Ignite_RPG_2").is_ok());
        assert!(validate_project_name("A1").is_ok());

        assert!(validate_project_name("").is_err());
        assert!(validate_project_name("A").is_err());
        assert!(validate_project_name("1Game").is_err());
        assert!(validate_project_name("_Game").is_err());
        assert!(validate_project_name("My Game").is_err());
        assert!(validate_project_name("My-Game").is_err());
        assert!(validate_project_name("Game!@#").is_err());
        assert!(validate_project_name("CON").is_err());
        assert!(validate_project_name("nul").is_err());
        assert!(validate_project_name("COM1").is_err());
        assert!(validate_project_name(&"a".repeat(65)).is_err());
    }

    #[test]
    fn recent_projects_dedups_pins_and_removes() {
        let mut store = RecentProjectsStore::default();
        store.record_opened("Alpha", "D:/Projects/Alpha/Alpha.ixproj");
        store.record_opened("Beta", "D:/Projects/Beta/Beta.ixproj");
        assert_eq!(store.entries.len(), 2);

        // Dedup case-insensitively on Windows paths.
        store.record_opened("Alpha", "d:\\projects\\alpha\\alpha.ixproj");
        assert_eq!(store.entries.len(), 2);

        // Pinning Beta moves it ahead of Alpha.
        store.toggle_pin("D:/Projects/Beta/Beta.ixproj");
        assert_eq!(store.entries[0].name, "Beta");
        assert!(store.entries[0].pinned);

        store.remove("D:/Projects/Alpha/Alpha.ixproj");
        assert_eq!(store.entries.len(), 1);
    }
}
