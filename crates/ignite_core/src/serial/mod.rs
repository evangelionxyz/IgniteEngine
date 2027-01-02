// Copyright (c) 2026 Evangelion Manuhutu

pub mod project;
pub mod scene;

pub use project::*;

use crate::asset::{
    decode_igna_cbor_bytes, encode_igna_cbor_bytes, is_ignite_binary_bytes, AssetHandle, AssetType,
    IGNITE_ASSET_REGISTRY_TYPE_MAGIC,
};
use serde::{Deserialize, Serialize};
use std::fs;
use std::io;
use std::path::Path;

// JSON Serializer
pub fn serialize_json<T: Serialize>(value: &T) -> Result<String, serde_json::Error> {
    serde_json::to_string(value)
}

pub fn serialize_json_pretty<T: Serialize>(value: &T) -> Result<String, serde_json::Error> {
    serde_json::to_string_pretty(value)
}

pub fn deserialize_json<T: for<'de> Deserialize<'de>>(
    json_str: &str,
) -> Result<T, serde_json::Error> {
    serde_json::from_str(json_str)
}

// BINARY Serializer
pub fn serialize_binary<T: Serialize>(value: &T) -> Result<Vec<u8>, bincode::Error> {
    bincode::serialize(value)
}

pub fn deserialize_binary<T: for<'de> Deserialize<'de>>(bytes: &[u8]) -> Result<T, bincode::Error> {
    bincode::deserialize(bytes)
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct AssetRegistryItem {
    #[serde(rename = "Handle")]
    pub handle: AssetHandle,
    #[serde(rename = "Type")]
    pub asset_type: AssetType,
    #[serde(rename = "Filepath")]
    pub filepath: String,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq, Default)]
pub struct AssetRegistryWrapper {
    #[serde(rename = "Assets")]
    pub assets: Vec<AssetRegistryItem>,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq, Default)]
pub struct AssetRegistryFile {
    #[serde(rename = "AssetRegistry")]
    pub registry: AssetRegistryWrapper,
}

// Asset Registry File
impl AssetRegistryFile {
    pub fn new() -> Self {
        Self::default()
    }

    pub fn to_json(&self) -> Result<String, serde_json::Error> {
        serialize_json(self)
    }

    pub fn to_json_pretty(&self) -> Result<String, serde_json::Error> {
        serialize_json_pretty(self)
    }

    pub fn from_json(json_str: &str) -> Result<Self, serde_json::Error> {
        deserialize_json(json_str)
    }

    pub fn from_file<P: AsRef<Path>>(path: P) -> Result<Self, io::Error> {
        let bytes = fs::read(path)?;
        if is_ignite_binary_bytes(&bytes) {
            let (_hdr, value) = decode_igna_cbor_bytes(&bytes)
                .map_err(|e| io::Error::new(io::ErrorKind::InvalidData, e))?;
            serde_json::from_value(value)
                .map_err(|e| io::Error::new(io::ErrorKind::InvalidData, e))
        } else {
            serde_json::from_slice(&bytes)
                .map_err(|e| io::Error::new(io::ErrorKind::InvalidData, e))
        }
    }

    pub fn to_file<P: AsRef<Path>>(&self, path: P) -> Result<(), io::Error> {
        let value = serde_json::to_value(self)
            .map_err(|e| io::Error::new(io::ErrorKind::InvalidData, e))?;
        let bytes = encode_igna_cbor_bytes(
            AssetType::Metadata,
            IGNITE_ASSET_REGISTRY_TYPE_MAGIC,
            0,
            &value,
            true,
        )
        .map_err(|e| io::Error::new(io::ErrorKind::InvalidData, e))?;
        if let Some(parent) = path.as_ref().parent() {
            if !parent.as_os_str().is_empty() {
                fs::create_dir_all(parent)?;
            }
        }
        fs::write(path, bytes)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::asset::AssetMetaData;

    #[test]
    fn test_json_serialization() {
        let meta = AssetMetaData::new("Assets/Textures/character.ixtex", AssetType::Texture);
        let json_str = serialize_json_pretty(&meta).unwrap();
        assert!(json_str.contains("filepath"));
        assert!(json_str.contains("Texture"));

        let loaded: AssetMetaData = deserialize_json(&json_str).unwrap();
        assert_eq!(loaded, meta);
    }

    #[test]
    fn test_binary_serialization() {
        let meta = AssetMetaData::new("Assets/Meshes/hero.mesh", AssetType::Mesh);
        let bytes = serialize_binary(&meta).unwrap();
        assert!(!bytes.is_empty());

        let loaded: AssetMetaData = deserialize_binary(&bytes).unwrap();
        assert_eq!(loaded, meta);
    }

    #[test]
    fn test_asset_registry_file_json() {
        let mut file = AssetRegistryFile::new();
        file.registry.assets.push(AssetRegistryItem {
            handle: AssetHandle::from_u64(1001),
            filepath: "Assets/Textures/ground.ixtex".to_string(),
            asset_type: AssetType::Texture,
        });
        file.registry.assets.push(AssetRegistryItem {
            handle: AssetHandle::from_u64(1002),
            filepath: "Assets/Scenes/Main.ixscene".to_string(),
            asset_type: AssetType::Scene,
        });

        let json_str = file.to_json_pretty().unwrap();
        let loaded = AssetRegistryFile::from_json(&json_str).unwrap();
        assert_eq!(loaded, file);
    }

    #[test]
    fn test_fps_game_asset_registry_sample() {
        let sample_json = r#"{
  "AssetRegistry": {
    "Assets": [
      {
        "Handle": 42972961298889726,
        "Type": "Material",
        "Filepath": "Assets/StaticMeshes/Sponza/Material_18.ixmat"
      },
      {
        "Handle": 1801218881103323832,
        "Type": "StaticMesh",
        "Filepath": "Assets/StaticMeshes/Sponza/Sponza.mesh"
      }
    ]
  }
}"#;
        let loaded = AssetRegistryFile::from_json(sample_json).unwrap();
        assert_eq!(loaded.registry.assets.len(), 2);
        assert_eq!(
            loaded.registry.assets[0].handle,
            AssetHandle::from_u64(42972961298889726)
        );
        assert_eq!(loaded.registry.assets[0].asset_type, AssetType::Material);
        assert_eq!(
            loaded.registry.assets[0].filepath,
            "Assets/StaticMeshes/Sponza/Material_18.ixmat"
        );

        assert_eq!(
            loaded.registry.assets[1].handle,
            AssetHandle::from_u64(1801218881103323832)
        );
        assert_eq!(loaded.registry.assets[1].asset_type, AssetType::StaticMesh);
        assert_eq!(
            loaded.registry.assets[1].filepath,
            "Assets/StaticMeshes/Sponza/Sponza.mesh"
        );
    }

    #[test]
    fn test_asset_registry_file_igna_roundtrip() {
        let mut file = AssetRegistryFile::new();
        file.registry.assets.push(AssetRegistryItem {
            handle: AssetHandle::from_u64(1001),
            filepath: "Assets/Textures/ground.ixtex".to_string(),
            asset_type: AssetType::Texture,
        });
        file.registry.assets.push(AssetRegistryItem {
            handle: AssetHandle::from_u64(1002),
            filepath: "Assets/Scenes/Main.ixscene".to_string(),
            asset_type: AssetType::Scene,
        });

        let path = std::env::temp_dir().join("ignite_test_asset_registry.ixreg");
        file.to_file(&path).unwrap();
        let raw = fs::read(&path).unwrap();
        assert!(is_ignite_binary_bytes(&raw));
        assert_eq!(&raw[4..8], &IGNITE_ASSET_REGISTRY_TYPE_MAGIC);

        let loaded = AssetRegistryFile::from_file(&path).unwrap();
        let _ = fs::remove_file(&path);
        assert_eq!(loaded, file);
    }
}
