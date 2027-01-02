// Copyright (c) 2026 Evangelion Manuhutu

use crate::asset::AssetType;
use flate2::read::ZlibDecoder;
use flate2::write::ZlibEncoder;
use flate2::Compression;
use serde_json::{json, Value};
use std::fs::File;
use std::io::{self, Cursor, Read, Write};
use std::path::Path;

const MAX_DECOMPRESSED_BYTES: usize = 256 * 1024 * 1024;
const IGNITE_ENGINE_PACKED_VERSION: u32 = pack_engine_version(0, 1, 0);

pub const IGNITE_ASSET_FILE_MAGIC: [u8; 4] = *b"IGNA";
pub const IGNITE_ASSET_REGISTRY_TYPE_MAGIC: [u8; 4] = *b"IREG";
pub const IGNITE_ASSET_HEADER_SIZE: usize = 64;

pub const IGN_ASSET_FLAG_NONE: u32 = 0;
pub const IGN_ASSET_FLAG_ZLIB_COMPRESSED: u32 = 1 << 0;
pub const IGN_ASSET_FLAG_CBOR_PAYLOAD: u32 = 1 << 1;
pub const IGN_ASSET_FLAG_HAS_EDITOR_META: u32 = 1 << 2;
pub const IGN_ASSET_FLAG_STREAMING_MIPS: u32 = 1 << 3;

pub const fn pack_engine_version(major: u8, minor: u8, patch: u8) -> u32 {
    ((major as u32) << 16) | ((minor as u32) << 8) | (patch as u32)
}

#[repr(C, packed)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct IgniteAssetHeader {
    pub file_magic: [u8; 4],    // 0x00: Always "IGNA"
    pub type_magic: [u8; 4],    // 0x04: Canonical 4CC per asset type
    pub format_version: u16,    // 0x08: Per-asset-type schema version (starts at 1)
    pub header_size: u16,       // 0x0A: size_of::<IgniteAssetHeader>() == 64
    pub flags: u32,             // 0x0C: IGN_ASSET_FLAG_* bitmask
    pub asset_handle: u64,      // 0x10: Baked AssetHandle (UUID)
    pub asset_type: u32,        // 0x18: AssetType as u32
    pub engine_version: u32,    // 0x1C: Packed (major << 16) | (minor << 8) | patch
    pub payload_offset: u64,    // 0x20: Byte offset to main payload (>= 64)
    pub payload_size: u64,      // 0x28: Stored payload size in bytes
    pub uncompressed_size: u64, // 0x30: Uncompressed payload size (== payload_size if uncompressed)
    pub payload_checksum: u32,  // 0x38: CRC32 of stored payload (0 = unchecked)
    pub reserved: u32,          // 0x3C: Reserved (must be 0)
}

pub const fn type_magic(asset_type: AssetType) -> [u8; 4] {
    match asset_type {
        AssetType::Texture | AssetType::TextureCube => *b"ITEX",
        AssetType::StaticMesh => *b"MESH",
        AssetType::SkeletalMesh => *b"SKMS",
        AssetType::Skeleton => *b"SKEL",
        AssetType::SkeletalAnimation => *b"ANIM",
        AssetType::Terrain => *b"TERR",
        AssetType::Material => *b"IMAT",
        AssetType::Material2D => *b"MT2D",
        AssetType::Scene => *b"SCEN",
        AssetType::World => *b"WRLD",
        AssetType::Prefab => *b"PREF",
        AssetType::Environment => *b"IENV",
        AssetType::Widget => *b"WDGT",
        AssetType::SpriteSheet => *b"ISPR",
        AssetType::Animation2D | AssetType::Anim2D => *b"AN2D",
        AssetType::AnimatorController => *b"AC3D",
        AssetType::AnimatorController2D => *b"AC2D",
        AssetType::AnimationMontage => *b"MONT",
        AssetType::BlendSpace => *b"BLND",
        AssetType::LocomotionController => *b"LOCO",
        AssetType::SoundCue => *b"ICUE",
        AssetType::AudioMixer => *b"IMIX",
        AssetType::SurfaceAudioTable => *b"ISRF",
        AssetType::VfxEffect => *b"IVFX",
        AssetType::ScriptableObject => *b"IXSO",
        AssetType::InputMapping => *b"INPT",
        AssetType::InputAction => *b"IACT",
        AssetType::InputMappingContext => *b"ICTX",
        _ => *b"IGNA",
    }
}

pub fn is_ignite_binary_bytes(bytes: &[u8]) -> bool {
    bytes.len() >= 4 && bytes[0..4] == IGNITE_ASSET_FILE_MAGIC
}

pub fn peek_asset_header(path: impl AsRef<Path>) -> io::Result<IgniteAssetHeader> {
    let mut file = File::open(path)?;
    let mut buf = [0u8; IGNITE_ASSET_HEADER_SIZE];
    file.read_exact(&mut buf)?;
    IgniteAssetHeader::from_bytes(&buf)
        .map_err(|msg| io::Error::new(io::ErrorKind::InvalidData, msg))
}

pub fn compute_crc32(data: &[u8]) -> u32 {
    if data.is_empty() {
        return 0;
    }
    let mut crc: u32 = 0xFFFF_FFFF;
    for &byte in data {
        crc ^= byte as u32;
        for _ in 0..8 {
            if (crc & 1) != 0 {
                crc = 0xEDB8_8320 ^ (crc >> 1);
            } else {
                crc >>= 1;
            }
        }
    }
    crc ^ 0xFFFF_FFFF
}

pub fn encode_igna_cbor_bytes(
    asset_type: AssetType,
    type_magic_4cc: [u8; 4],
    handle: u64,
    value: &Value,
    compress: bool,
) -> Result<Vec<u8>, String> {
    let mut cbor = Vec::new();
    ciborium::into_writer(value, &mut cbor)
        .map_err(|e| format!("Failed to encode CBOR payload: {e}"))?;

    let mut flags = IGN_ASSET_FLAG_CBOR_PAYLOAD;
    let compressed_storage: Vec<u8>;
    let payload: &[u8] = if compress && !cbor.is_empty() {
        let mut encoder = ZlibEncoder::new(Vec::new(), Compression::fast());
        encoder
            .write_all(&cbor)
            .map_err(|e| format!("Failed to Zlib-compress CBOR payload: {e}"))?;
        let candidate = encoder
            .finish()
            .map_err(|e| format!("Failed to finish Zlib stream: {e}"))?;
        if candidate.len() < cbor.len() {
            flags |= IGN_ASSET_FLAG_ZLIB_COMPRESSED;
            compressed_storage = candidate;
            &compressed_storage
        } else {
            &cbor
        }
    } else {
        &cbor
    };

    let checksum = if payload.is_empty() {
        0
    } else {
        compute_crc32(payload)
    };

    let header = IgniteAssetHeader {
        file_magic: IGNITE_ASSET_FILE_MAGIC,
        type_magic: type_magic_4cc,
        format_version: 1,
        header_size: IGNITE_ASSET_HEADER_SIZE as u16,
        flags,
        asset_handle: handle,
        asset_type: asset_type as u32,
        engine_version: IGNITE_ENGINE_PACKED_VERSION,
        payload_offset: IGNITE_ASSET_HEADER_SIZE as u64,
        payload_size: payload.len() as u64,
        uncompressed_size: cbor.len() as u64,
        payload_checksum: checksum,
        reserved: 0,
    };

    let mut out = Vec::with_capacity(IGNITE_ASSET_HEADER_SIZE + payload.len());
    out.extend_from_slice(&header.to_bytes());
    out.extend_from_slice(payload);
    Ok(out)
}

pub fn decode_igna_cbor_bytes(bytes: &[u8]) -> Result<(IgniteAssetHeader, Value), String> {
    let header = IgniteAssetHeader::from_bytes(bytes)?;
    header.validate(AssetType::Auto)?;

    let flags = header.flags;
    if (flags & IGN_ASSET_FLAG_CBOR_PAYLOAD) == 0 {
        return Err("IGNA file does not contain a CBOR payload".to_string());
    }

    let payload_offset = usize::try_from(header.payload_offset)
        .map_err(|_| "payload_offset overflows usize".to_string())?;
    let payload_size = usize::try_from(header.payload_size)
        .map_err(|_| "payload_size overflows usize".to_string())?;
    let payload_end = payload_offset
        .checked_add(payload_size)
        .ok_or_else(|| "payload range overflow".to_string())?;
    if payload_end > bytes.len() {
        return Err(format!(
            "IGNA payload out of bounds (end {}, file size {})",
            payload_end,
            bytes.len()
        ));
    }

    let payload = &bytes[payload_offset..payload_end];
    let expected_crc = header.payload_checksum;
    if expected_crc != 0 {
        let actual_crc = compute_crc32(payload);
        if actual_crc != expected_crc {
            return Err(format!(
                "IGNA CRC32 mismatch (expected 0x{:08X}, got 0x{:08X})",
                expected_crc, actual_crc
            ));
        }
    }

    let value: Value = if (flags & IGN_ASSET_FLAG_ZLIB_COMPRESSED) != 0 {
        let uncompressed_size = usize::try_from(header.uncompressed_size)
            .map_err(|_| "uncompressed_size overflows usize".to_string())?;
        if uncompressed_size > MAX_DECOMPRESSED_BYTES {
            return Err("IGNA uncompressed payload exceeds safety limit".to_string());
        }

        let mut raw = Vec::with_capacity(uncompressed_size);
        let mut decoder = ZlibDecoder::new(payload);
        decoder
            .read_to_end(&mut raw)
            .map_err(|e| format!("Zlib decompression failed: {e}"))?;
        ciborium::from_reader(Cursor::new(&raw))
            .map_err(|e| format!("Failed to decode CBOR payload: {e}"))?
    } else {
        ciborium::from_reader(Cursor::new(payload))
            .map_err(|e| format!("Failed to decode CBOR payload: {e}"))?
    };

    Ok((header, value))
}

impl IgniteAssetHeader {
    pub fn to_bytes(&self) -> [u8; IGNITE_ASSET_HEADER_SIZE] {
        let file_magic = self.file_magic;
        let type_magic = self.type_magic;
        let format_version = self.format_version;
        let header_size = self.header_size;
        let flags = self.flags;
        let asset_handle = self.asset_handle;
        let asset_type = self.asset_type;
        let engine_version = self.engine_version;
        let payload_offset = self.payload_offset;
        let payload_size = self.payload_size;
        let uncompressed_size = self.uncompressed_size;
        let payload_checksum = self.payload_checksum;
        let reserved = self.reserved;

        let mut buf = [0u8; IGNITE_ASSET_HEADER_SIZE];
        buf[0x00..0x04].copy_from_slice(&file_magic);
        buf[0x04..0x08].copy_from_slice(&type_magic);
        buf[0x08..0x0A].copy_from_slice(&format_version.to_le_bytes());
        buf[0x0A..0x0C].copy_from_slice(&header_size.to_le_bytes());
        buf[0x0C..0x10].copy_from_slice(&flags.to_le_bytes());
        buf[0x10..0x18].copy_from_slice(&asset_handle.to_le_bytes());
        buf[0x18..0x1C].copy_from_slice(&asset_type.to_le_bytes());
        buf[0x1C..0x20].copy_from_slice(&engine_version.to_le_bytes());
        buf[0x20..0x28].copy_from_slice(&payload_offset.to_le_bytes());
        buf[0x28..0x30].copy_from_slice(&payload_size.to_le_bytes());
        buf[0x30..0x38].copy_from_slice(&uncompressed_size.to_le_bytes());
        buf[0x38..0x3C].copy_from_slice(&payload_checksum.to_le_bytes());
        buf[0x3C..0x40].copy_from_slice(&reserved.to_le_bytes());
        buf
    }

    pub fn from_bytes(bytes: &[u8]) -> Result<Self, String> {
        if bytes.len() < IGNITE_ASSET_HEADER_SIZE {
            return Err(format!(
                "Buffer too small for IgniteAssetHeader (expected >= {}, got {})",
                IGNITE_ASSET_HEADER_SIZE,
                bytes.len()
            ));
        }

        let file_magic = [bytes[0], bytes[1], bytes[2], bytes[3]];
        if file_magic != IGNITE_ASSET_FILE_MAGIC {
            return Err("Invalid file_magic (expected 'IGNA')".to_string());
        }

        let read_u16 = |off: usize| u16::from_le_bytes([bytes[off], bytes[off + 1]]);
        let read_u32 = |off: usize| {
            u32::from_le_bytes([bytes[off], bytes[off + 1], bytes[off + 2], bytes[off + 3]])
        };
        let read_u64 = |off: usize| {
            u64::from_le_bytes([
                bytes[off],
                bytes[off + 1],
                bytes[off + 2],
                bytes[off + 3],
                bytes[off + 4],
                bytes[off + 5],
                bytes[off + 6],
                bytes[off + 7],
            ])
        };

        Ok(Self {
            file_magic,
            type_magic: [bytes[4], bytes[5], bytes[6], bytes[7]],
            format_version: read_u16(0x08),
            header_size: read_u16(0x0A),
            flags: read_u32(0x0C),
            asset_handle: read_u64(0x10),
            asset_type: read_u32(0x18),
            engine_version: read_u32(0x1C),
            payload_offset: read_u64(0x20),
            payload_size: read_u64(0x28),
            uncompressed_size: read_u64(0x30),
            payload_checksum: read_u32(0x38),
            reserved: read_u32(0x3C),
        })
    }

    pub fn validate(&self, expected_type: AssetType) -> Result<(), String> {
        let file_magic = self.file_magic;
        let hdr_type_magic = self.type_magic;
        let format_version = self.format_version;
        let header_size = self.header_size;
        let flags = self.flags;
        let asset_type = self.asset_type;
        let payload_offset = self.payload_offset;
        let payload_size = self.payload_size;
        let uncompressed_size = self.uncompressed_size;
        let reserved = self.reserved;

        if file_magic != IGNITE_ASSET_FILE_MAGIC {
            return Err("Invalid file_magic (expected 'IGNA')".to_string());
        }
        if header_size as usize != IGNITE_ASSET_HEADER_SIZE {
            return Err(format!(
                "Invalid header_size (expected {}, got {})",
                IGNITE_ASSET_HEADER_SIZE, header_size
            ));
        }
        if format_version == 0 {
            return Err("Invalid format_version (must be >= 1)".to_string());
        }
        if (payload_offset as usize) < IGNITE_ASSET_HEADER_SIZE {
            return Err(format!(
                "Invalid payload_offset (must be >= {}, got {})",
                IGNITE_ASSET_HEADER_SIZE, payload_offset
            ));
        }
        if reserved != 0 {
            return Err(format!("Invalid reserved field (must be 0, got {})", reserved));
        }
        if (flags & IGN_ASSET_FLAG_ZLIB_COMPRESSED) == 0
            && uncompressed_size != 0
            && uncompressed_size != payload_size
        {
            return Err("Uncompressed payload size mismatch".to_string());
        }

        if expected_type != AssetType::Auto && expected_type != AssetType::Invalid {
            let expected_magic = type_magic(expected_type);
            if hdr_type_magic != expected_magic {
                return Err(format!(
                    "Unexpected type_magic (expected '{}', got '{}')",
                    String::from_utf8_lossy(&expected_magic),
                    String::from_utf8_lossy(&hdr_type_magic)
                ));
            }

            let is_texture_family = matches!(
                expected_type,
                AssetType::Texture | AssetType::TextureCube
            ) && (asset_type == AssetType::Texture as u32
                || asset_type == AssetType::TextureCube as u32);

            if !is_texture_family && asset_type != expected_type as u32 {
                return Err(format!(
                    "Unexpected asset_type (expected {}, got {})",
                    expected_type as u32, asset_type
                ));
            }
        }

        Ok(())
    }

    pub fn to_pretty_json(&self) -> Value {
        let file_magic = self.file_magic;
        let hdr_type_magic = self.type_magic;
        let format_version = self.format_version;
        let header_size = self.header_size;
        let flags = self.flags;
        let asset_handle = self.asset_handle;
        let asset_type = self.asset_type;
        let engine_version = self.engine_version;
        let payload_offset = self.payload_offset;
        let payload_size = self.payload_size;
        let uncompressed_size = self.uncompressed_size;
        let payload_checksum = self.payload_checksum;
        let reserved = self.reserved;

        json!({
            "fileMagic": String::from_utf8_lossy(&file_magic),
            "typeMagic": String::from_utf8_lossy(&hdr_type_magic),
            "formatVersion": format_version,
            "headerSize": header_size,
            "flags": {
                "raw": flags,
                "zlibCompressed": (flags & IGN_ASSET_FLAG_ZLIB_COMPRESSED) != 0,
                "cborPayload": (flags & IGN_ASSET_FLAG_CBOR_PAYLOAD) != 0,
                "hasEditorMeta": (flags & IGN_ASSET_FLAG_HAS_EDITOR_META) != 0,
                "streamingMips": (flags & IGN_ASSET_FLAG_STREAMING_MIPS) != 0,
            },
            "assetHandle": asset_handle,
            "assetType": asset_type,
            "engineVersion": {
                "raw": engine_version,
                "major": (engine_version >> 16) & 0xFF,
                "minor": (engine_version >> 8) & 0xFF,
                "patch": engine_version & 0xFF,
            },
            "payloadOffset": payload_offset,
            "payloadSize": payload_size,
            "uncompressedSize": uncompressed_size,
            "payloadChecksum": format!("0x{:08X}", payload_checksum),
            "reserved": reserved,
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Write;
    use std::mem::{offset_of, size_of};

    fn make_header_bytes(
        asset_type: AssetType,
        handle: u64,
        format_version: u16,
        flags: u32,
        payload_size: u64,
    ) -> [u8; IGNITE_ASSET_HEADER_SIZE] {
        let mut buf = [0u8; IGNITE_ASSET_HEADER_SIZE];
        buf[0x00..0x04].copy_from_slice(&IGNITE_ASSET_FILE_MAGIC);
        buf[0x04..0x08].copy_from_slice(&type_magic(asset_type));
        buf[0x08..0x0A].copy_from_slice(&format_version.to_le_bytes());
        buf[0x0A..0x0C].copy_from_slice(&(IGNITE_ASSET_HEADER_SIZE as u16).to_le_bytes());
        buf[0x0C..0x10].copy_from_slice(&flags.to_le_bytes());
        buf[0x10..0x18].copy_from_slice(&handle.to_le_bytes());
        buf[0x18..0x1C].copy_from_slice(&(asset_type as u32).to_le_bytes());
        buf[0x1C..0x20].copy_from_slice(&pack_engine_version(0, 1, 0).to_le_bytes());
        buf[0x20..0x28].copy_from_slice(&(IGNITE_ASSET_HEADER_SIZE as u64).to_le_bytes());
        buf[0x28..0x30].copy_from_slice(&payload_size.to_le_bytes());
        buf[0x30..0x38].copy_from_slice(&payload_size.to_le_bytes());
        buf[0x38..0x3C].copy_from_slice(&0u32.to_le_bytes());
        buf[0x3C..0x40].copy_from_slice(&0u32.to_le_bytes());
        buf
    }

    #[test]
    fn test_header_size_and_offsets() {
        assert_eq!(size_of::<IgniteAssetHeader>(), 64);
        assert_eq!(offset_of!(IgniteAssetHeader, file_magic), 0x00);
        assert_eq!(offset_of!(IgniteAssetHeader, type_magic), 0x04);
        assert_eq!(offset_of!(IgniteAssetHeader, format_version), 0x08);
        assert_eq!(offset_of!(IgniteAssetHeader, header_size), 0x0A);
        assert_eq!(offset_of!(IgniteAssetHeader, flags), 0x0C);
        assert_eq!(offset_of!(IgniteAssetHeader, asset_handle), 0x10);
        assert_eq!(offset_of!(IgniteAssetHeader, asset_type), 0x18);
        assert_eq!(offset_of!(IgniteAssetHeader, engine_version), 0x1C);
        assert_eq!(offset_of!(IgniteAssetHeader, payload_offset), 0x20);
        assert_eq!(offset_of!(IgniteAssetHeader, payload_size), 0x28);
        assert_eq!(offset_of!(IgniteAssetHeader, uncompressed_size), 0x30);
        assert_eq!(offset_of!(IgniteAssetHeader, payload_checksum), 0x38);
        assert_eq!(offset_of!(IgniteAssetHeader, reserved), 0x3C);
    }

    #[test]
    fn test_asset_type_abi_parity_and_extensions() {
        assert_eq!(AssetType::VfxEffect as u32, 41);
        assert_eq!(AssetType::SurfaceAudioTable as u32, 42);
        assert_eq!(AssetType::Texture.extension(), ".ixtex");
        assert_eq!(AssetType::TextureCube.extension(), ".ixtex");
        assert_eq!(type_magic(AssetType::VfxEffect), *b"IVFX");
        assert_eq!(type_magic(AssetType::SurfaceAudioTable), *b"ISRF");
        assert_eq!(type_magic(AssetType::Texture), *b"ITEX");
    }

    #[test]
    fn test_validate_and_pretty_json() {
        let bytes = make_header_bytes(
            AssetType::Texture,
            0x1234_5678_9ABC_DEF0,
            1,
            IGN_ASSET_FLAG_STREAMING_MIPS | IGN_ASSET_FLAG_HAS_EDITOR_META,
            4096,
        );
        assert!(is_ignite_binary_bytes(&bytes));
        assert!(!is_ignite_binary_bytes(b"{\"hello\":1}"));

        let hdr = IgniteAssetHeader::from_bytes(&bytes).unwrap();
        assert!(hdr.validate(AssetType::Texture).is_ok());
        assert!(hdr.validate(AssetType::TextureCube).is_ok());
        assert!(hdr.validate(AssetType::Auto).is_ok());
        assert!(hdr.validate(AssetType::Material).is_err());

        let json_val = hdr.to_pretty_json();
        assert_eq!(json_val["fileMagic"], "IGNA");
        assert_eq!(json_val["typeMagic"], "ITEX");
        assert_eq!(json_val["headerSize"], 64);
        assert_eq!(json_val["flags"]["streamingMips"], true);
        assert_eq!(json_val["flags"]["hasEditorMeta"], true);
    }

    #[test]
    fn test_peek_asset_header_file() {
        let path = std::env::temp_dir().join("ignite_test_asset_header.ixtex");
        let bytes = make_header_bytes(AssetType::Texture, 42, 1, IGN_ASSET_FLAG_NONE, 128);
        {
            let mut file = File::create(&path).unwrap();
            file.write_all(&bytes).unwrap();
        }
        let hdr = peek_asset_header(&path).unwrap();
        let _ = std::fs::remove_file(&path);
        assert!(hdr.validate(AssetType::Texture).is_ok());
        let handle = hdr.asset_handle;
        assert_eq!(handle, 42);
    }

    #[test]
    fn test_crc32_standard_vector() {
        assert_eq!(compute_crc32(b"123456789"), 0xCBF4_3926);
        assert_eq!(compute_crc32(b""), 0);
    }

    #[test]
    fn test_igna_cbor_roundtrip_compressed_and_uncompressed() {
        let payload = json!({
            "Scene": {
                "Version": 4096,
                "Entities": [
                    { "ID": 16854569830308731307u64, "Name": "Box A" },
                    { "ID": 42u64, "Name": "Main Camera" },
                    { "ID": 99u64, "Name": "Padding", "Note": "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA" }
                ]
            }
        });

        // Compressed
        let compressed_bytes = encode_igna_cbor_bytes(
            AssetType::Scene,
            type_magic(AssetType::Scene),
            0xDEAD_BEEF_CAFE_BABEu64,
            &payload,
            true,
        )
        .unwrap();
        assert!(is_ignite_binary_bytes(&compressed_bytes));

        let (hdr, decoded) = decode_igna_cbor_bytes(&compressed_bytes).unwrap();
        assert!(hdr.validate(AssetType::Scene).is_ok());
        let hdr_handle = hdr.asset_handle;
        let hdr_flags = hdr.flags;
        assert_eq!(hdr_handle, 0xDEAD_BEEF_CAFE_BABEu64);
        assert_ne!(hdr_flags & IGN_ASSET_FLAG_CBOR_PAYLOAD, 0);
        assert_ne!(hdr_flags & IGN_ASSET_FLAG_ZLIB_COMPRESSED, 0);
        assert_eq!(decoded, payload);

        // Corrupt a payload byte -> CRC32 mismatch must fail
        let mut corrupted = compressed_bytes.clone();
        let last = corrupted.len() - 1;
        corrupted[last] ^= 0xFF;
        assert!(decode_igna_cbor_bytes(&corrupted).unwrap_err().contains("CRC32"));

        // Uncompressed + IREG envelope check
        let reg_payload = json!({ "AssetRegistry": { "Assets": [] } });
        let raw_bytes = encode_igna_cbor_bytes(
            AssetType::Metadata,
            IGNITE_ASSET_REGISTRY_TYPE_MAGIC,
            0,
            &reg_payload,
            false,
        )
        .unwrap();
        let (reg_hdr, reg_decoded) = decode_igna_cbor_bytes(&raw_bytes).unwrap();
        let reg_magic = reg_hdr.type_magic;
        assert_eq!(reg_magic, IGNITE_ASSET_REGISTRY_TYPE_MAGIC);
        assert!(reg_hdr.validate(AssetType::Auto).is_ok());
        assert_eq!(reg_decoded, reg_payload);
    }
}
