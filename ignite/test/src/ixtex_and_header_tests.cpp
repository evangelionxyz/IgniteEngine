// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "shared_test_project.hpp"
#include "test_paths.hpp"

#include "ignite/api/engine_api.h"
#include "ignite/animation/animation_2d.hpp"
#include "ignite/animation/animation_montage.hpp"
#include "ignite/animation/animator/animator_controller.hpp"
#include "ignite/animation/animator/animator_controller_2d.hpp"
#include "ignite/animation/blend_space.hpp"
#include "ignite/animation/locomotion.hpp"
#include "ignite/animation/skeletal_animation.hpp"
#include "ignite/animation/skeleton.hpp"
#include "ignite/asset/asset_importer.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/audio/audio_mixer.hpp"
#include "ignite/audio/sound_cue.hpp"
#include "ignite/audio/surface_audio_table.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/asset_header.hpp"
#include "ignite/core/asset_types.hpp"
#include "ignite/core/input/enhanced_input.hpp"
#include "ignite/graphics/dds_loader.hpp"
#include "ignite/graphics/ixtex_format.hpp"
#include "ignite/graphics/objects/material.hpp"
#include "ignite/graphics/objects/material_2d.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/graphics/objects/mesh_builder.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/texture_compressor.hpp"
#include "ignite/graphics/ui/widget_canvas.hpp"
#include "ignite/graphics/vfx/vfx_effect.hpp"
#include "ignite/project/input_mapping.hpp"
#include "ignite/project/project.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scene/prefab.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/scene/sprite_sheet.hpp"
#include "ignite/scripting/scriptable_object.hpp"
#include "ignite/serializer/asset_json_exporter.hpp"
#include "ignite/serializer/binary_serializer.hpp"
#include "ignite/serializer/scene_serializer.hpp"
#include "ignite/serializer/serializer.hpp"
#include "ignite/terrain/terrain.hpp"
#include "ignite/world/world_asset.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace ignite;

namespace
{
    constexpr uint32_t MakeFourCC(char a, char b, char c, char d)
    {
        return static_cast<uint32_t>(static_cast<uint8_t>(a))
            | (static_cast<uint32_t>(static_cast<uint8_t>(b)) << 8)
            | (static_cast<uint32_t>(static_cast<uint8_t>(c)) << 16)
            | (static_cast<uint32_t>(static_cast<uint8_t>(d)) << 24);
    }

    std::vector<uint8_t> MakeSolidRGBA8Pattern(uint32_t w, uint32_t h, uint8_t alphaValue = 255)
    {
        std::vector<uint8_t> pixels(static_cast<size_t>(w) * h * 4u);
        for (uint32_t y = 0; y < h; ++y)
        {
            for (uint32_t x = 0; x < w; ++x)
            {
                const size_t idx = (static_cast<size_t>(y) * w + x) * 4u;
                pixels[idx + 0] = static_cast<uint8_t>((x * 255u) / (w > 1 ? w - 1 : 1));
                pixels[idx + 1] = static_cast<uint8_t>((y * 255u) / (h > 1 ? h - 1 : 1));
                pixels[idx + 2] = static_cast<uint8_t>(((x ^ y) & 1u) ? 200u : 64u);
                pixels[idx + 3] = alphaValue;
            }
        }
        return pixels;
    }

    std::vector<uint8_t> BuildSyntheticBC7DDS(uint32_t width, uint32_t height, uint32_t mipLevels)
    {
        std::vector<uint8_t> buf;
        const auto appendU32 = [&](uint32_t v)
        {
            const size_t off = buf.size();
            buf.resize(off + 4);
            std::memcpy(buf.data() + off, &v, 4);
        };

        appendU32(MakeFourCC('D', 'D', 'S', ' '));
        appendU32(124u); // dwSize
        appendU32(0x1u | 0x2u | 0x4u | 0x1000u | 0x20000u); // flags + mipmap count
        appendU32(height);
        appendU32(width);
        appendU32(0u); // pitchOrLinearSize
        appendU32(1u); // depth
        appendU32(mipLevels);
        for (int i = 0; i < 11; ++i)
            appendU32(0u);

        // DDS_PIXELFORMAT (32 bytes)
        appendU32(32u);
        appendU32(0x4u); // DDPF_FOURCC
        appendU32(MakeFourCC('D', 'X', '1', '0'));
        appendU32(0u);
        appendU32(0u);
        appendU32(0u);
        appendU32(0u);
        appendU32(0u);

        // caps
        appendU32(0x1000u | 0x8u | 0x400000u);
        appendU32(0u);
        appendU32(0u);
        appendU32(0u);
        appendU32(0u);

        // DX10 header (20 bytes)
        appendU32(99u); // DXGI_FORMAT_BC7_UNORM_SRGB
        appendU32(3u);  // TEXTURE2D
        appendU32(0u);
        appendU32(1u);  // arraySize
        appendU32(0u);

        uint32_t mw = width;
        uint32_t mh = height;
        for (uint32_t m = 0; m < mipLevels; ++m)
        {
            const uint32_t bw = (mw + 3u) / 4u;
            const uint32_t bh = (mh + 3u) / 4u;
            const size_t mipBytes = static_cast<size_t>(bw) * bh * 16u;
            const size_t off = buf.size();
            buf.resize(off + mipBytes);
            // Distinct non-trivial payload per mip so zero-reencode passthrough is provable byte-for-byte
            for (size_t i = 0; i < mipBytes; ++i)
            {
                buf[off + i] = static_cast<uint8_t>((m * 37u + i * 13u + 17u) & 0xFFu);
            }
            mw = mw > 1u ? mw >> 1u : 1u;
            mh = mh > 1u ? mh >> 1u : 1u;
        }
        return buf;
    }

    std::vector<uint8_t> ReadAllBytes(const std::filesystem::path &p)
    {
        std::ifstream in(p, std::ios::binary | std::ios::ate);
        if (!in.is_open())
            return {};
        const auto sz = in.tellg();
        if (sz <= 0)
            return {};
        std::vector<uint8_t> data(static_cast<size_t>(sz));
        in.seekg(0, std::ios::beg);
        in.read(reinterpret_cast<char *>(data.data()), sz);
        return data;
    }

    void WriteAllBytes(const std::filesystem::path &p, const std::vector<uint8_t> &bytes)
    {
        std::filesystem::create_directories(p.parent_path());
        std::ofstream out(p, std::ios::binary | std::ios::trunc);
        ASSERT_TRUE(out.is_open());
        out.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
}

TEST(IxTexAndHeaderTests, IgniteAssetHeader_SizeAndValidation)
{
    static_assert(sizeof(IgniteAssetHeader) == 64);
    EXPECT_EQ(sizeof(IgniteAssetHeader), 64u);
    EXPECT_EQ(offsetof(IgniteAssetHeader, fileMagic), 0x00u);
    EXPECT_EQ(offsetof(IgniteAssetHeader, typeMagic), 0x04u);
    EXPECT_EQ(offsetof(IgniteAssetHeader, formatVersion), 0x08u);
    EXPECT_EQ(offsetof(IgniteAssetHeader, headerSize), 0x0Au);
    EXPECT_EQ(offsetof(IgniteAssetHeader, flags), 0x0Cu);
    EXPECT_EQ(offsetof(IgniteAssetHeader, assetHandle), 0x10u);
    EXPECT_EQ(offsetof(IgniteAssetHeader, assetType), 0x18u);
    EXPECT_EQ(offsetof(IgniteAssetHeader, engineVersion), 0x1Cu);
    EXPECT_EQ(offsetof(IgniteAssetHeader, payloadOffset), 0x20u);
    EXPECT_EQ(offsetof(IgniteAssetHeader, payloadSize), 0x28u);
    EXPECT_EQ(offsetof(IgniteAssetHeader, uncompressedSize), 0x30u);
    EXPECT_EQ(offsetof(IgniteAssetHeader, payloadChecksum), 0x38u);
    EXPECT_EQ(offsetof(IgniteAssetHeader, reserved), 0x3Cu);

    const ignite::AssetHandle handle(0x0123456789ABCDEFULL);
    IgniteAssetHeader hdr = MakeAssetHeader(AssetType::Material, handle, 2, IGN_ASSET_FLAG_CBOR_PAYLOAD | IGN_ASSET_FLAG_ZLIB_COMPRESSED);
    EXPECT_EQ(std::memcmp(hdr.fileMagic, "IGNA", 4), 0);
    EXPECT_EQ(std::memcmp(hdr.typeMagic, "IMAT", 4), 0);
    EXPECT_EQ(hdr.formatVersion, 2u);
    EXPECT_EQ(hdr.headerSize, 64u);
    EXPECT_EQ(hdr.assetHandle, static_cast<uint64_t>(handle));
    EXPECT_EQ(hdr.assetType, static_cast<uint32_t>(AssetType::Material));
    EXPECT_EQ(hdr.engineVersion, kIgniteEnginePackedVersion);
    EXPECT_EQ(hdr.payloadOffset, 64u);
    EXPECT_EQ(hdr.reserved, 0u);

    std::string err;
    EXPECT_TRUE(ValidateAssetHeader(hdr, AssetType::Material, &err)) << err;
    EXPECT_TRUE(ValidateAssetHeader(hdr, AssetType::Auto, &err)) << err;
    EXPECT_FALSE(ValidateAssetHeader(hdr, AssetType::Scene, &err));

    // Texture family allows TextureCube when validating ITEX
    IgniteAssetHeader texHdr = MakeAssetHeader(AssetType::TextureCube, handle, 1);
    EXPECT_EQ(std::memcmp(texHdr.typeMagic, "ITEX", 4), 0);
    EXPECT_TRUE(ValidateAssetHeader(texHdr, AssetType::Texture, &err)) << err;

    // Corrupted reserved/headerSize/version must fail
    IgniteAssetHeader badHdr = hdr;
    badHdr.reserved = 1u;
    EXPECT_FALSE(ValidateAssetHeader(badHdr, AssetType::Material, &err));

    badHdr = hdr;
    badHdr.formatVersion = 0u;
    EXPECT_FALSE(ValidateAssetHeader(badHdr, AssetType::Material, &err));

    // JSON text must not be mistaken for IGNA binary
    const char *jsonText = R"({"hello":"world"})";
    EXPECT_FALSE(IsIgniteBinaryBuffer(jsonText, std::strlen(jsonText)));
    EXPECT_TRUE(IsIgniteBinaryBuffer(&hdr, sizeof(hdr)));

    // CRC32 standard IEEE 802.3 test vector ("123456789" -> 0xCBF43926)
    const char *vec = "123456789";
    EXPECT_EQ(ComputeCRC32(vec, 9), 0xCBF43926u);

    // PeekAssetHeader & IsIgniteBinaryFile
    const std::filesystem::path tempDir = ignite::test::MakeTempDir("IgniteAssetHeaderTest");
    const std::filesystem::path binPath = tempDir / "sample.ixmat";
    const std::filesystem::path jsonPath = tempDir / "sample.json";
    {
        std::ofstream out(binPath, std::ios::binary | std::ios::trunc);
        ASSERT_TRUE(out.is_open());
        out.write(reinterpret_cast<const char *>(&hdr), sizeof(hdr));
    }
    {
        std::ofstream out(jsonPath, std::ios::binary | std::ios::trunc);
        ASSERT_TRUE(out.is_open());
        out << jsonText;
    }

    EXPECT_TRUE(IsIgniteBinaryFile(binPath));
    EXPECT_FALSE(IsIgniteBinaryFile(jsonPath));

    IgniteAssetHeader peeked{};
    EXPECT_TRUE(PeekAssetHeader(binPath, peeked));
    EXPECT_EQ(peeked.assetHandle, static_cast<uint64_t>(handle));
    EXPECT_EQ(std::memcmp(peeked.typeMagic, "IMAT", 4), 0);
    EXPECT_FALSE(PeekAssetHeader(jsonPath, peeked));

    // Extension mapping must advertise .ixtex for Texture & TextureCube
    EXPECT_EQ(GetAssetExtensionFromType(AssetType::Texture), ".ixtex");
    EXPECT_EQ(GetAssetExtensionFromType(AssetType::TextureCube), ".ixtex");
    EXPECT_EQ(GetAssetTypeFromExtension(".ixtex"), AssetType::Texture);
}

TEST(IxTexAndHeaderTests, IxTex_RoundTrip_BC1_BC5_BC7)
{
    const std::filesystem::path tempDir = ignite::test::MakeTempDir("IxTexRoundTrip");

    struct Case
    {
        const char *name;
        TextureUsage usage;
        TextureCompressionQuality quality;
        uint8_t alpha;
        nri::Format expectedFormat;
        uint16_t expectedBlockSize;
    };

    const Case cases[] = {
        { "DefaultColor_BC1", TextureUsage::DefaultColor, TextureCompressionQuality::Normal, 255, nri::Format::BC1_RGBA_SRGB, 8 },
        { "DefaultColor_BC7", TextureUsage::DefaultColor, TextureCompressionQuality::High,   255, nri::Format::BC7_RGBA_SRGB, 16 },
        { "ColorAlpha_BC7",   TextureUsage::ColorAlpha,   TextureCompressionQuality::Normal, 128, nri::Format::BC7_RGBA_SRGB, 16 },
        { "NormalMap_BC5",    TextureUsage::NormalMap,    TextureCompressionQuality::Normal, 255, nri::Format::BC5_RG_UNORM,  16 },
        { "MaskLinear_BC4",   TextureUsage::MaskLinear,   TextureCompressionQuality::Normal, 255, nri::Format::BC4_R_UNORM,   8 },
        { "ORMPacked_BC7",    TextureUsage::ORMPacked,    TextureCompressionQuality::Normal, 255, nri::Format::BC7_RGBA_UNORM, 16 },
        { "UI2D_RGBA8",       TextureUsage::UI2D,         TextureCompressionQuality::Normal, 200, nri::Format::RGBA8_SRGB,    0 },
    };

    constexpr uint32_t kDim = 256u;
    for (size_t i = 0; i < std::size(cases); ++i)
    {
        const auto &tc = cases[i];
        const auto rgba = MakeSolidRGBA8Pattern(kDim, kDim, tc.alpha);
        TextureCompressionOptions opts{};
        opts.quality = tc.quality;
        opts.sRGB = (tc.usage == TextureUsage::DefaultColor || tc.usage == TextureUsage::ColorAlpha || tc.usage == TextureUsage::UI2D);
        opts.generateMips = true;
        opts.sourcePath = std::string("virtual/") + tc.name + ".png";

        const std::filesystem::path outPath = tempDir / (std::string(tc.name) + ".ixtex");
        const uint64_t expectedHandle = 0xAA000000ULL + i;
        std::string err;
        ASSERT_TRUE(TextureCompressor::CookFromMemory(
            rgba.data(), rgba.size(), kDim, kDim, false, outPath, expectedHandle, tc.usage, opts, nullptr, &err))
            << tc.name << ": " << err;

        IgniteAssetHeader hdr{};
        IxTexMetadataHeader meta{};
        std::vector<IxTexMipEntry> mipTable;
        std::vector<MipLevelData> tailMips;
        ASSERT_TRUE(IxTexIO::ReadHeaderAndTail(outPath, hdr, meta, mipTable, tailMips, &err))
            << tc.name << ": " << err;

        EXPECT_TRUE(ValidateAssetHeader(hdr, AssetType::Texture, &err)) << err;
        EXPECT_EQ(hdr.assetHandle, expectedHandle);
        EXPECT_EQ(meta.width, kDim);
        EXPECT_EQ(meta.height, kDim);
        EXPECT_EQ(static_cast<nri::Format>(meta.nriFormat), tc.expectedFormat) << tc.name;
        EXPECT_EQ(meta.blockSizeBytes, tc.expectedBlockSize) << tc.name;
        EXPECT_EQ(meta.mipCount, 9u); // 256..1
        EXPECT_GT(meta.tailMipOffset, 0u); // 64x64 is mip 2
        EXPECT_EQ(meta.tailMipOffset, 2u);
        EXPECT_TRUE((hdr.flags & IGN_ASSET_FLAG_STREAMING_MIPS) != 0);
        EXPECT_EQ(tailMips.size(), static_cast<size_t>(meta.mipCount - meta.tailMipOffset));

        // Tail-first layout invariant: tail mip offsets MUST precede mip 0 (high-res) offset
        ASSERT_EQ(mipTable.size(), meta.mipCount);
        EXPECT_EQ(mipTable[meta.tailMipOffset].fileOffset, meta.tailBlobOffset);
        EXPECT_GT(mipTable[0].fileOffset, mipTable[meta.tailMipOffset].fileOffset);
        EXPECT_GE(mipTable[0].fileOffset, meta.tailBlobOffset + meta.tailBlobSize);

        // O(1) ReadMipRange for mip 0
        std::vector<MipLevelData> mip0;
        ASSERT_TRUE(IxTexIO::ReadMipRange(outPath, mipTable, 0, 1, mip0, &err)) << err;
        ASSERT_EQ(mip0.size(), 1u);
        EXPECT_EQ(mip0[0].width, kDim);
        EXPECT_EQ(mip0[0].height, kDim);
        EXPECT_EQ(mip0[0].data.size(), mipTable[0].rawSize);
    }
}

TEST(IxTexAndHeaderTests, IxTex_DDSPassthrough_ZeroReencode)
{
    const std::filesystem::path tempDir = ignite::test::MakeTempDir("IxTexDDSPassthrough");

    // 1. Always-run synthetic BC7 DDS byte-for-byte passthrough test
    {
        constexpr uint32_t kDim = 256u;
        constexpr uint32_t kMips = 9u;
        const std::filesystem::path ddsPath = tempDir / "synth_bc7.dds";
        const std::filesystem::path ixtexPath = tempDir / "synth_bc7.ixtex";
        WriteAllBytes(ddsPath, BuildSyntheticBC7DDS(kDim, kDim, kMips));

        DDSHeaderInfo ddsInfo{};
        ASSERT_TRUE(DDSLoader::ReadHeader(ddsPath, ddsInfo));
        std::vector<MipLevelData> ddsMips;
        ASSERT_TRUE(DDSLoader::ReadMipRange(ddsPath, ddsInfo, 0, kMips, ddsMips));

        TextureCompressionOptions opts{};
        opts.sourcePath = ddsPath.generic_string();
        std::string err;
        ASSERT_TRUE(TextureCompressor::CookFromFile(ddsPath, ixtexPath, 0xD00D1234ULL, TextureUsage::DefaultColor, opts, &err)) << err;

        IgniteAssetHeader hdr{};
        IxTexMetadataHeader meta{};
        std::vector<IxTexMipEntry> mipTable;
        std::vector<MipLevelData> tailMips;
        ASSERT_TRUE(IxTexIO::ReadHeaderAndTail(ixtexPath, hdr, meta, mipTable, tailMips, &err)) << err;

        ASSERT_EQ(static_cast<nri::Format>(meta.nriFormat), nri::Format::BC7_RGBA_SRGB);
        EXPECT_EQ(meta.mipCount, kMips);
        EXPECT_GT(meta.tailMipOffset, 0u);
        EXPECT_TRUE((hdr.flags & IGN_ASSET_FLAG_STREAMING_MIPS) != 0);
        ASSERT_EQ(mipTable.size(), meta.mipCount);
        EXPECT_EQ(mipTable[meta.tailMipOffset].fileOffset, meta.tailBlobOffset);
        EXPECT_GT(mipTable[0].fileOffset, mipTable[meta.tailMipOffset].fileOffset);
        EXPECT_GE(mipTable[0].fileOffset, meta.tailBlobOffset + meta.tailBlobSize);

        std::vector<MipLevelData> roundTrippedMips;
        ASSERT_TRUE(IxTexIO::ReadMipRange(ixtexPath, mipTable, 0, kMips, roundTrippedMips, &err)) << err;
        ASSERT_EQ(roundTrippedMips.size(), ddsMips.size());
        for (size_t m = 0; m < ddsMips.size(); ++m)
        {
            EXPECT_EQ(roundTrippedMips[m].data, ddsMips[m].data) << "DDS mip " << m << " was modified during passthrough!";
        }
    }

    // 2. Optional real Bistro DDS check if present (never skips the synthetic test above)
    const std::filesystem::path bistroColor = ignite::test::ExternalAssetsDir() / "Bistro_v5_2/Textures/Antenna_Metal_BaseColor.dds";
    if (std::filesystem::exists(bistroColor))
    {
        DDSHeaderInfo bistroInfo{};
        ASSERT_TRUE(DDSLoader::ReadHeader(bistroColor, bistroInfo));
        const std::filesystem::path bistroIxTex = tempDir / "Antenna_Metal_BaseColor.ixtex";
        std::string err;
        ASSERT_TRUE(TextureCompressor::CookFromFile(bistroColor, bistroIxTex, 0xB1570ULL, TextureUsage::DefaultColor, {}, &err)) << err;

        IgniteAssetHeader hdr{};
        IxTexMetadataHeader meta{};
        std::vector<IxTexMipEntry> mipTable;
        std::vector<MipLevelData> tailMips;
        ASSERT_TRUE(IxTexIO::ReadHeaderAndTail(bistroIxTex, hdr, meta, mipTable, tailMips, &err)) << err;
        EXPECT_EQ(static_cast<nri::Format>(meta.nriFormat), bistroInfo.format);
        EXPECT_EQ(meta.mipCount, bistroInfo.mipLevels);
    }
}

TEST(IxTexAndHeaderTests, IxTex_ReimportFromEditorFooter_AndPackagerStrip)
{
    const std::filesystem::path tempDir = ignite::test::MakeTempDir("IxTexFooterAndStrip");
    const std::filesystem::path ddsPath = tempDir / "source_reimport.dds";
    const std::filesystem::path ixtexPath = tempDir / "cooked_reimport.ixtex";
    WriteAllBytes(ddsPath, BuildSyntheticBC7DDS(256u, 256u, 9u));

    const uint64_t assetHandle = 0x5150FACE1234ULL;
    TextureCompressionOptions opts{};
    opts.quality = TextureCompressionQuality::Normal;
    std::string err;
    ASSERT_TRUE(TextureCompressor::CookFromFile(ddsPath, ixtexPath, assetHandle, TextureUsage::DefaultColor, opts, &err)) << err;

    // 1. Verify editor footer exists and records sourcePath & sourceHash
    IxTexEditorFooter footer{};
    ASSERT_TRUE(IxTexIO::ReadEditorFooter(ixtexPath, footer, &err)) << err;
    EXPECT_EQ(std::filesystem::path(footer.sourcePath).lexically_normal(), ddsPath.lexically_normal());
    EXPECT_NE(footer.sourceHash, 0ULL);

    // 2. Strip editor footer in memory (simulating AssetPackager)
    std::vector<uint8_t> rawBytes = ReadAllBytes(ixtexPath);
    const size_t sizeWithFooter = rawBytes.size();
    ASSERT_TRUE(IxTexIO::StripEditorFooterInMemory(rawBytes, &err)) << err;
    EXPECT_LT(rawBytes.size(), sizeWithFooter);

    IgniteAssetHeader strippedHdr{};
    IxTexMetadataHeader strippedMeta{};
    std::vector<IxTexMipEntry> strippedTable;
    std::vector<MipLevelData> strippedTail;
    ASSERT_TRUE(IxTexIO::ReadHeaderAndTailFromMemory(
        rawBytes.data(), rawBytes.size(), strippedHdr, strippedMeta, strippedTable, strippedTail, &err)) << err;
    EXPECT_EQ(strippedMeta.editorFooterOffset, 0u);
    EXPECT_EQ(strippedMeta.editorFooterSize, 0u);
    EXPECT_EQ(strippedHdr.flags & IGN_ASSET_FLAG_HAS_EDITOR_META, 0u);
    EXPECT_FALSE(strippedTail.empty());

    IxTexEditorFooter missingFooter{};
    EXPECT_FALSE(IxTexIO::ReadEditorFooterFromMemory(rawBytes.data(), rawBytes.size(), missingFooter, &err));

    // 3. Modify source DDS and reimport via EditorFooter, preserving assetHandle
    auto updatedDds = BuildSyntheticBC7DDS(256u, 256u, 9u);
    updatedDds.back() ^= 0xFFu;
    WriteAllBytes(ddsPath, updatedDds);

    ASSERT_TRUE(IxTexIO::ReimportFromEditorFooter(ixtexPath, nullptr, &err)) << err;
    IgniteAssetHeader reHdr{};
    ASSERT_TRUE(PeekAssetHeader(ixtexPath, reHdr));
    EXPECT_EQ(reHdr.assetHandle, assetHandle);

    IxTexEditorFooter updatedFooter{};
    ASSERT_TRUE(IxTexIO::ReadEditorFooter(ixtexPath, updatedFooter, &err)) << err;
    EXPECT_NE(updatedFooter.sourceHash, footer.sourceHash);
}

TEST(IxTexAndHeaderTests, SerializerBinary_And_AssetJsonExporter_DeterministicDiff)
{
    const std::filesystem::path tempDir = ignite::test::MakeTempDir("AssetJsonExporterDiff");

    // 1. CBOR + Zlib binary Serializer round-trip (intentionally insert keys out of alphabetical order)
    const std::filesystem::path cborPath = tempDir / "sample.ixmat";
    const ignite::AssetHandle matHandle(0xCAFEBABE11223344ULL);
    {
        Serializer sr(cborPath);
        sr.GetRoot()["zeta"] = 42;
        sr.GetRoot()["alpha"] = "hello";
        sr.GetRoot()["nested"]["b"] = true;
        sr.GetRoot()["nested"]["a"] = std::vector<int>{ 1, 2, 3 };
        sr.GetRoot()["padding"] = std::string(1024, 'x'); // Ensure Zlib kicks in
        ASSERT_TRUE(sr.SerializeBinary(AssetType::Material, matHandle, 1, true));
    }
    EXPECT_TRUE(IsIgniteBinaryFile(cborPath));

    IgniteAssetHeader matHdr{};
    ASSERT_TRUE(PeekAssetHeader(cborPath, matHdr));
    EXPECT_EQ(matHdr.assetHandle, static_cast<uint64_t>(matHandle));
    EXPECT_TRUE((matHdr.flags & IGN_ASSET_FLAG_CBOR_PAYLOAD) != 0);
    EXPECT_TRUE((matHdr.flags & IGN_ASSET_FLAG_ZLIB_COMPRESSED) != 0);

    JsonNode decoded = Serializer::Deserialize(cborPath);
    EXPECT_EQ(decoded["alpha"].as<std::string>(), "hello");
    EXPECT_EQ(decoded["zeta"].as<int>(), 42);
    EXPECT_TRUE(decoded["nested"]["b"].as<bool>());

    // Canonical JSON export is deterministic and sorted alphabetically
    std::string cborJsonA;
    std::string cborJsonB;
    std::string err;
    ASSERT_TRUE(AssetJsonExporter::ExportToJson(cborPath, cborJsonA, &err)) << err;
    ASSERT_TRUE(AssetJsonExporter::ExportToJson(cborPath, cborJsonB, &err)) << err;
    EXPECT_EQ(cborJsonA, cborJsonB);

    const auto parsedCborExport = nlohmann::json::parse(cborJsonA);
    EXPECT_EQ(parsedCborExport["$schema"], "ignite.asset.export.v1");
    EXPECT_EQ(parsedCborExport["sourceFormat"], "igna-cbor");
    EXPECT_EQ(parsedCborExport["payload"]["alpha"], "hello");
    EXPECT_LT(cborJsonA.find("\"alpha\""), cborJsonA.find("\"zeta\""));
    EXPECT_LT(cborJsonA.find("\"a\""), cborJsonA.find("\"b\""));

    // 2. .ixtex canonical JSON export (includes metadata + mips CRCs + editorFooter)
    const std::filesystem::path ixtexPath = tempDir / "diff_tex.ixtex";
    const auto rgba = MakeSolidRGBA8Pattern(64u, 64u, 255);
    TextureCompressionOptions texOpts{};
    texOpts.sourcePath = "virtual/diff_tex.png";
    ASSERT_TRUE(TextureCompressor::CookFromMemory(
        rgba.data(), rgba.size(), 64u, 64u, false, ixtexPath, 0x998877ULL, TextureUsage::DefaultColor, texOpts, nullptr, &err)) << err;

    std::string ixtexJson;
    ASSERT_TRUE(AssetJsonExporter::ExportToJson(ixtexPath, ixtexJson, &err)) << err;
    const auto parsedTexExport = nlohmann::json::parse(ixtexJson);
    EXPECT_EQ(parsedTexExport["sourceFormat"], "igna-ixtex");
    EXPECT_TRUE(parsedTexExport.contains("texture"));
    EXPECT_TRUE(parsedTexExport.contains("mips"));
    EXPECT_TRUE(parsedTexExport.contains("editorFooter"));

    // 3. .ter (IGNA / TERR) canonical JSON export
    const std::filesystem::path terPath = tempDir / "diff_terrain.ter";
    TerrainData terrain;
    terrain.InitFlat(17, 64.0f, 20.0f);
    terrain.handle = ignite::AssetHandle(0x7E22A11ULL);
    ASSERT_FALSE(BinarySerializer::SerializeTerrain(&terrain, terPath).empty());

    IgniteAssetHeader terHdr{};
    ASSERT_TRUE(PeekAssetHeader(terPath, terHdr));
    EXPECT_EQ(std::memcmp(terHdr.typeMagic, "TERR", 4), 0);
    EXPECT_EQ(terHdr.assetHandle, 0x7E22A11ULL);

    std::string terJson;
    ASSERT_TRUE(AssetJsonExporter::ExportToJson(terPath, terJson, &err)) << err;
    const auto parsedTerExport = nlohmann::json::parse(terJson);
    EXPECT_EQ(parsedTerExport["sourceFormat"], "igna-terrain");
    EXPECT_TRUE(parsedTerExport.contains("terrain"));

    // 4. Plain JSON text export & C FFI bridge
    const std::filesystem::path jsonPath = tempDir / "plain.json";
    {
        std::ofstream out(jsonPath, std::ios::binary | std::ios::trunc);
        out << R"({"z": 1, "a": 2})";
    }
    const std::filesystem::path exportedFile = tempDir / "plain.export.json";
    EXPECT_TRUE(Ignite_Asset_ExportToJsonFile(jsonPath.string().c_str(), exportedFile.string().c_str()));
    ASSERT_TRUE(std::filesystem::exists(exportedFile));

    const char *ffiStr = Ignite_Asset_ExportToJsonString(jsonPath.string().c_str());
    ASSERT_NE(ffiStr, nullptr);
    const std::string ffiJson(ffiStr);
    EXPECT_LT(ffiJson.find("\"a\""), ffiJson.find("\"z\""));
    const auto parsedPlainExport = nlohmann::json::parse(ffiJson);
    EXPECT_EQ(parsedPlainExport["sourceFormat"], "json-text");
}

namespace
{
    void VerifyIGNAAssetAndJsonExport(
        const std::filesystem::path &path,
        const char expectedMagic[4],
        const std::string &expectedSourceFormat)
    {
        ASSERT_TRUE(std::filesystem::exists(path)) << "Missing asset file: " << path.string();
        ASSERT_TRUE(IsIgniteBinaryFile(path)) << "Asset is not binary IGNA: " << path.string();

        IgniteAssetHeader hdr{};
        ASSERT_TRUE(PeekAssetHeader(path, hdr)) << "Failed to peek IGNA header: " << path.string();
        EXPECT_EQ(std::memcmp(hdr.fileMagic, "IGNA", 4), 0) << path.string();
        EXPECT_EQ(std::memcmp(hdr.typeMagic, expectedMagic, 4), 0) << path.string();
        EXPECT_EQ(hdr.headerSize, 64u) << path.string();

        std::string err;
        EXPECT_TRUE(ValidateAssetHeaderWithMagic(hdr, expectedMagic, &err)) << path.string() << ": " << err;

        std::string jsonA;
        std::string jsonB;
        ASSERT_TRUE(AssetJsonExporter::ExportToJson(path, jsonA, &err)) << path.string() << ": " << err;
        ASSERT_TRUE(AssetJsonExporter::ExportToJson(path, jsonB, &err)) << path.string() << ": " << err;
        EXPECT_EQ(jsonA, jsonB) << "Non-deterministic JSON export for " << path.string();

        const auto parsed = nlohmann::json::parse(jsonA);
        EXPECT_EQ(parsed["$schema"], "ignite.asset.export.v1") << path.string();
        EXPECT_EQ(parsed["sourceFormat"], expectedSourceFormat) << path.string();
        EXPECT_TRUE(parsed.contains("header")) << path.string();
    }

    void WriteMinimalEmbeddedGltfForE2E(const std::filesystem::path &gltfPath)
    {
        std::filesystem::create_directories(gltfPath.parent_path());
        std::ofstream out(gltfPath, std::ios::binary | std::ios::trunc);
        ASSERT_TRUE(out.is_open());
        out << R"JSON({
  "asset": { "version": "2.0" },
  "scene": 0,
  "scenes": [{ "nodes": [0] }],
  "nodes": [{ "mesh": 0, "name": "E2ETriNode" }],
  "meshes": [{
    "name": "E2ETriMesh",
    "primitives": [{
      "attributes": { "POSITION": 0 },
      "indices": 1,
      "material": 0
    }]
  }],
  "materials": [{
    "name": "E2EMat",
    "pbrMetallicRoughness": {
      "baseColorTexture": { "index": 0 },
      "metallicFactor": 0.0,
      "roughnessFactor": 0.5
    }
  }],
  "textures": [{ "source": 0 }],
  "images": [
    { "uri": "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGP43+DwHwAHAAK/K9fH4gAAAABJRU5ErkJggg==" }
  ],
  "buffers": [{
    "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAABAAIA",
    "byteLength": 42
  }],
  "bufferViews": [
    { "buffer": 0, "byteOffset": 0, "byteLength": 36, "target": 34962 },
    { "buffer": 0, "byteOffset": 36, "byteLength": 6, "target": 34963 }
  ],
  "accessors": [
    { "bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0, 0, 0], "max": [1, 1, 0] },
    { "bufferView": 1, "componentType": 5123, "count": 3, "type": "SCALAR" }
  ]
})JSON";
    }
}

TEST(IxTexAndHeaderTests, AllNativeAssets_WriteBinaryIGNA_AndExportCanonicalJson)
{
    Ref<Project> project = ignite::test::SharedTestProjectManager::EnsureProject(
        ignite::test::AssetAndSceneTestTag::Name,
        ignite::test::AssetAndSceneTestTag::GenerateCSharpProject);
    ASSERT_NE(project, nullptr);

    const std::filesystem::path dir = ignite::test::MakeTempDir("AllNativeAssetsIGNA");

    // --- Tier A (IGNA + CBOR + optional Zlib) ---
    // 1. Material (IMAT)
    {
        const auto p = dir / "mat.ixmat";
        auto mat = CreateRef<Material>();
        mat->name = "TestMat";
        mat->handle = ignite::AssetHandle(1001);
        ASSERT_TRUE(mat->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "IMAT", "igna-cbor");
        auto loaded = Material::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
        EXPECT_EQ(loaded->name, "TestMat");
    }

    // 2. Material2D (MT2D)
    {
        const auto p = dir / "mat2d.ixmat2d";
        auto mat = CreateRef<Material2D>();
        mat->name = "TestMat2D";
        mat->handle = ignite::AssetHandle(1002);
        ASSERT_TRUE(mat->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "MT2D", "igna-cbor");
        auto loaded = Material2D::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
        EXPECT_EQ(loaded->name, "TestMat2D");
    }

    // 3. Scene (SCEN)
    {
        const auto p = dir / "test.ixscene";
        auto scene = CreateRef<Scene>(project.get());
        scene->handle = ignite::AssetHandle(1003);
        SceneManager::CreateEmptyEntity(scene.get(), "Hero");
        SceneSerializer ser(scene, project.get());
        ASSERT_TRUE(ser.Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "SCEN", "igna-cbor");
        auto loaded = SceneSerializer::Deserialize(p, project.get());
        ASSERT_NE(loaded, nullptr);
    }

    // 4. WorldAsset (WRLD)
    {
        const auto p = dir / "test.ixworld";
        auto world = CreateRef<WorldAsset>();
        world->handle = ignite::AssetHandle(1004);
        world->cellSize = { 512.0f, 512.0f };
        ASSERT_TRUE(world->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "WRLD", "igna-cbor");
        auto loaded = WorldAsset::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
    }

    // 5. Prefab (PREF)
    {
        const auto p = dir / "test.ixprefab";
        auto prefab = CreateRef<Prefab>(project.get());
        prefab->handle = ignite::AssetHandle(1005);
        ASSERT_TRUE(prefab->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "PREF", "igna-cbor");
        auto loaded = Prefab::Deserialize(p, project.get());
        ASSERT_NE(loaded, nullptr);
    }

    // 6. WidgetCanvas (WDGT)
    {
        const auto p = dir / "test.wdgt";
        auto widget = CreateRef<WidgetCanvas>(nullptr);
        widget->handle = ignite::AssetHandle(1006);
        widget->SetName("TestHUD");
        widget->SetRmlSource("<rml><body><div>Hi</div></body></rml>");
        ASSERT_TRUE(widget->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "WDGT", "igna-cbor");
        auto loaded = WidgetCanvas::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
        EXPECT_EQ(loaded->GetName(), "TestHUD");
    }

    // 7. SpriteSheet (ISPR)
    {
        const auto p = dir / "test.ixsp";
        auto sheet = CreateRef<SpriteSheet>();
        sheet->handle = ignite::AssetHandle(1007);
        sheet->SetAtlasSize({ 256.0f, 256.0f });
        ASSERT_TRUE(sheet->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "ISPR", "igna-cbor");
        auto loaded = SpriteSheet::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
    }

    // 8. Animation2D (AN2D)
    {
        const auto p = dir / "test.anim2d";
        auto anim = Animation2D::Create("Walk2D");
        anim->handle = ignite::AssetHandle(1008);
        ASSERT_TRUE(anim->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "AN2D", "igna-cbor");
        auto loaded = Animation2D::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
    }

    // 9. AnimatorController (AC3D)
    {
        const auto p = dir / "test.ac";
        auto ac = AnimatorController::Create();
        ac->handle = ignite::AssetHandle(1009);
        ac->defaultState = "Idle";
        ASSERT_TRUE(ac->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "AC3D", "igna-cbor");
        auto loaded = AnimatorController::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
    }

    // 10. AnimatorController2D (AC2D)
    {
        const auto p = dir / "test.ac2d";
        auto ac2d = AnimatorController2D::Create();
        ac2d->handle = ignite::AssetHandle(1010);
        ASSERT_TRUE(ac2d->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "AC2D", "igna-cbor");
        auto loaded = AnimatorController2D::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
    }

    // 11. AnimationMontage (MONT)
    {
        const auto p = dir / "test.mtg";
        auto mtg = CreateRef<AnimationMontage>();
        mtg->handle = ignite::AssetHandle(1011);
        mtg->name = "SlashMontage";
        ASSERT_TRUE(mtg->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "MONT", "igna-cbor");
        auto loaded = AnimationMontage::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
    }

    // 12. BlendSpace (BLND)
    {
        const auto p = dir / "test.bsp";
        auto bs = BlendSpace::Create();
        bs->handle = ignite::AssetHandle(1012);
        bs->axisXName = "Strafe";
        ASSERT_TRUE(bs->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "BLND", "igna-cbor");
        auto loaded = BlendSpace::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
    }

    // 13. LocomotionController (LOCO)
    {
        const auto p = dir / "test.ixloco";
        auto loco = CreateRef<LocomotionController>();
        loco->handle = ignite::AssetHandle(1013);
        loco->name = "HeroLoco";
        ASSERT_TRUE(loco->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "LOCO", "igna-cbor");
        auto loaded = LocomotionController::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
    }

    // 14. SoundCue (ICUE)
    {
        const auto p = dir / "test.ixcue";
        auto cue = SoundCue::Create();
        cue->handle = ignite::AssetHandle(1014);
        ASSERT_TRUE(cue->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "ICUE", "igna-cbor");
        auto loaded = SoundCue::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
    }

    // 15. AudioMixer (IMIX)
    {
        const auto p = dir / "test.ixmixer";
        AudioMixer &mixer = AudioMixer::Get();
        mixer.EnsureBus("TestBus");
        ASSERT_TRUE(mixer.SaveToFile(p));
        VerifyIGNAAssetAndJsonExport(p, "IMIX", "igna-cbor");
        EXPECT_TRUE(mixer.LoadFromFile(p));
    }

    // 16. SurfaceAudioTable (ISRF)
    {
        const auto p = dir / "test.ixsurface";
        auto tbl = CreateRef<SurfaceAudioTable>();
        tbl->handle = ignite::AssetHandle(1016);
        tbl->SetEntry("Stone", { "Assets/Audio/step.ixcue", 0.9f, 0.95f, 1.05f });
        ASSERT_TRUE(tbl->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "ISRF", "igna-cbor");
        SurfaceAudioTable loaded;
        EXPECT_TRUE(loaded.Deserialize(p));
    }

    // 17. VfxEffect (IVFX)
    {
        const auto dummyEfk = dir / "dummy.efk";
        {
            std::ofstream out(dummyEfk, std::ios::binary | std::ios::trunc);
            ASSERT_TRUE(out.is_open());
            out << "EFK0";
        }
        const auto p = dir / "test.ixvfx";
        auto vfx = CreateRef<VfxEffect>();
        vfx->handle = ignite::AssetHandle(1017);
        vfx->SetEffectPath(dummyEfk);
        vfx->SetMagnification(2.0f);
        ASSERT_TRUE(vfx->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "IVFX", "igna-cbor");
        auto loaded = VfxEffect::CreateFromFile(p);
        ASSERT_NE(loaded, nullptr);
    }

    // 18. ScriptableObject (IXSO)
    {
        const auto p = dir / "test.ixso";
        auto so = ScriptableObject::Create("TestSettings");
        so->handle = ignite::AssetHandle(1018);
        ASSERT_TRUE(so->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "IXSO", "igna-cbor");
        auto loaded = ScriptableObject::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
    }

    // 19. InputMapping (INPT)
    {
        const auto p = dir / "test.ixinput";
        auto map = CreateRef<InputMapping>();
        map->handle = ignite::AssetHandle(1019);
        map->MapKey(Key::Space, "Jump");
        ASSERT_TRUE(map->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "INPT", "igna-cbor");
        auto loaded = InputMapping::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
    }

    // 20. InputAction (IACT)
    {
        const auto p = dir / "test.ixinputaction";
        auto action = InputAction::Create("Jump", InputValueType::Digital);
        action->handle = ignite::AssetHandle(1020);
        ASSERT_TRUE(action->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "IACT", "igna-cbor");
        auto loaded = InputAction::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
    }

    // 21. InputMappingContext (ICTX)
    {
        const auto p = dir / "test.ixinputctx";
        auto ctx = InputMappingContext::Create("Gameplay");
        ctx->handle = ignite::AssetHandle(1021);
        ASSERT_TRUE(ctx->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "ICTX", "igna-cbor");
        auto loaded = InputMappingContext::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
    }

    // 22. AssetRegistry.ixreg (IREG)
    {
        const std::filesystem::path regPath = project->GetDirectory() / "AssetRegistry.ixreg";
        project->SerializeAssetRegistry();
        VerifyIGNAAssetAndJsonExport(regPath, "IREG", "igna-cbor");
    }

    // --- Tier B (Packed binary with 64B IGNA header + CRC32) ---
    // 23. StaticMesh (MESH)
    {
        const auto p = dir / "cube.mesh";
        Ref<StaticMesh> mesh = MeshBuilder::CreateCube(glm::vec3(1.0f)).BuildStaticMesh("IGNACube", ignite::AssetHandle(0), false);
        ASSERT_NE(mesh, nullptr);
        mesh->handle = ignite::AssetHandle(2001);
        ASSERT_TRUE(mesh->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "MESH", "igna-mesh");
        auto loaded = StaticMesh::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
        EXPECT_EQ(loaded->handle, ignite::AssetHandle(2001));
    }

    // 24. SkeletalMesh (SKMS)
    {
        const auto p = dir / "skelmesh.skmesh";
        auto skm = CreateRef<SkeletalMesh>();
        skm->handle = ignite::AssetHandle(2002);
        ASSERT_TRUE(skm->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "SKMS", "igna-skmesh");
        auto loaded = SkeletalMesh::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
        EXPECT_EQ(loaded->handle, ignite::AssetHandle(2002));
    }

    // 25. Skeleton (SKEL)
    {
        const auto p = dir / "rig.ixskel";
        auto skel = CreateRef<Skeleton>();
        skel->handle = ignite::AssetHandle(2003);
        Joint root{};
        root.id = 0;
        root.name = "Root";
        root.parentJointId = -1;
        skel->joints.push_back(root);
        ASSERT_TRUE(skel->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "SKEL", "igna-skeleton");
        auto loaded = Skeleton::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
        EXPECT_EQ(loaded->handle, ignite::AssetHandle(2003));
    }

    // 26. SkeletalAnimation (ANIM)
    {
        const auto p = dir / "clip.ixanim";
        auto anim = CreateRef<SkeletalAnimation>();
        anim->handle = ignite::AssetHandle(2004);
        anim->name = "Idle";
        anim->duration = 30.0f;
        anim->ticksPerSeconds = 30.0f;
        ASSERT_TRUE(anim->Serialize(p));
        VerifyIGNAAssetAndJsonExport(p, "ANIM", "igna-animation");
        auto loaded = SkeletalAnimation::Deserialize(p);
        ASSERT_NE(loaded, nullptr);
        EXPECT_EQ(loaded->handle, ignite::AssetHandle(2004));
    }

    // 27. TerrainData (TERR)
    {
        const auto p = dir / "flat.ter";
        TerrainData terrain;
        terrain.InitFlat(17, 64.0f, 20.0f);
        terrain.handle = ignite::AssetHandle(2005);
        ASSERT_FALSE(BinarySerializer::SerializeTerrain(&terrain, p).empty());
        VerifyIGNAAssetAndJsonExport(p, "TERR", "igna-terrain");
        auto loaded = BinarySerializer::DeserializeTerrain(p);
        ASSERT_NE(loaded, nullptr);
        EXPECT_EQ(loaded->handle, ignite::AssetHandle(2005));
    }

    // 28. IxTex (ITEX)
    {
        const auto p = dir / "tex.ixtex";
        const auto rgba = MakeSolidRGBA8Pattern(64u, 64u, 255);
        std::string err;
        ASSERT_TRUE(TextureCompressor::CookFromMemory(
            rgba.data(), rgba.size(), 64u, 64u, false, p, 2006ULL, TextureUsage::DefaultColor, {}, nullptr, &err)) << err;
        VerifyIGNAAssetAndJsonExport(p, "ITEX", "igna-ixtex");
    }
}

TEST(IxTexAndHeaderTests, EndToEndMeshImport_ProducesAllBinaryIGNAAssets)
{
    Ref<Project> project = ignite::test::SharedTestProjectManager::EnsureProject(
        ignite::test::AssetAndSceneTestTag::Name,
        ignite::test::AssetAndSceneTestTag::GenerateCSharpProject);
    ASSERT_NE(project, nullptr);

    AssetManager *am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);
    am->SetActiveProject(project);

    const std::filesystem::path targetDir = project->GetAssetDirectory() / "E2EMeshIGNA";
    std::error_code ec;
    std::filesystem::remove_all(targetDir, ec);
    std::filesystem::create_directories(targetDir, ec);

    const std::filesystem::path sourceGltf = targetDir / "Source" / "E2ETri.gltf";
    WriteMinimalEmbeddedGltfForE2E(sourceGltf);

    StaticMeshImportPayload payload{};
    payload.targetDirectory = targetDir;
    payload.importMaterials = true;
    payload.generatePrefab = true;
    payload.forceRebuild = true;
    payload.overwriteExisting = false;

    const ignite::AssetHandle meshHandle;
    AssetMetaData meta{ sourceGltf, AssetType::StaticMesh };
    Ref<StaticMesh> mesh = AssetImporter::ImportStaticMesh(meshHandle, meta, am, payload);
    if (auto *app = Application::GetInstance())
    {
        app->ProcessMainThreadSubmissions();
    }
    Texture::ProcessAsyncUploads(8, 32 * 1024 * 1024);
    ASSERT_NE(mesh, nullptr);

    project->SerializeAssetRegistry();

    const std::filesystem::path meshPath = targetDir / "E2ETri.mesh";
    const std::filesystem::path matPath = targetDir / "E2EMat.ixmat";
    const std::filesystem::path texPath = targetDir / "E2ETri_BaseColor_texture.ixtex";
    const std::filesystem::path prefabPath = targetDir / "E2ETri.ixprefab";
    const std::filesystem::path regPath = project->GetDirectory() / "AssetRegistry.ixreg";

    VerifyIGNAAssetAndJsonExport(meshPath, "MESH", "igna-mesh");
    VerifyIGNAAssetAndJsonExport(matPath, "IMAT", "igna-cbor");
    VerifyIGNAAssetAndJsonExport(texPath, "ITEX", "igna-ixtex");
    VerifyIGNAAssetAndJsonExport(prefabPath, "PREF", "igna-cbor");
    VerifyIGNAAssetAndJsonExport(regPath, "IREG", "igna-cbor");

    // Verify every baked handle is non-zero and reloads cleanly
    IgniteAssetHeader meshHdr{}, matHdr{}, texHdr{}, prefabHdr{};
    ASSERT_TRUE(PeekAssetHeader(meshPath, meshHdr));
    ASSERT_TRUE(PeekAssetHeader(matPath, matHdr));
    ASSERT_TRUE(PeekAssetHeader(texPath, texHdr));
    ASSERT_TRUE(PeekAssetHeader(prefabPath, prefabHdr));
    EXPECT_NE(meshHdr.assetHandle, 0ULL);
    EXPECT_NE(matHdr.assetHandle, 0ULL);
    EXPECT_NE(texHdr.assetHandle, 0ULL);
    EXPECT_NE(prefabHdr.assetHandle, 0ULL);

    EXPECT_NE(StaticMesh::Deserialize(meshPath), nullptr);
    EXPECT_NE(Material::Deserialize(matPath), nullptr);
    EXPECT_NE(Prefab::Deserialize(prefabPath, project.get()), nullptr);

    mesh.reset();
    std::filesystem::remove_all(targetDir, ec);
}
