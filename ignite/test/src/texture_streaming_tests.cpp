// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/graphics/dds_loader.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/texture_streamer.hpp"

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace
{
    using namespace ignite;

    constexpr uint32_t MakeCC(char a, char b, char c, char d)
    {
        return static_cast<uint32_t>(static_cast<uint8_t>(a))
            | (static_cast<uint32_t>(static_cast<uint8_t>(b)) << 8)
            | (static_cast<uint32_t>(static_cast<uint8_t>(c)) << 16)
            | (static_cast<uint32_t>(static_cast<uint8_t>(d)) << 24);
    }

    std::vector<uint8_t> BuildSyntheticDDS(
        uint32_t width,
        uint32_t height,
        uint32_t mipLevels,
        uint32_t fourCC,
        uint32_t dxgiFormat,
        uint32_t blockSizeBytes,
        bool appendDummyPixels)
    {
        std::vector<uint8_t> buf;
        const bool isDX10 = (fourCC == MakeCC('D', 'X', '1', '0'));
        const size_t headerSize = 128 + (isDX10 ? 20 : 0);
        buf.resize(headerSize, 0);

        auto writeU32 = [&](size_t off, uint32_t val)
        {
            std::memcpy(buf.data() + off, &val, sizeof(val));
        };

        writeU32(0, MakeCC('D', 'D', 'S', ' '));
        writeU32(4, 124); // DDS_HEADER size
        writeU32(8, 0x00021007u); // CAPS | HEIGHT | WIDTH | PIXELFORMAT | MIPMAPCOUNT
        writeU32(12, height);
        writeU32(16, width);
        writeU32(24, 1); // depth
        writeU32(28, mipLevels);
        writeU32(76, 32); // DDS_PIXELFORMAT size
        writeU32(80, 0x4u); // DDPF_FOURCC
        writeU32(84, fourCC);
        writeU32(108, 0x00401008u); // TEXTURE | MIPMAP | COMPLEX

        if (isDX10)
        {
            writeU32(128, dxgiFormat);
            writeU32(132, 3); // TEXTURE2D
            writeU32(136, 0); // miscFlag
            writeU32(140, 1); // arraySize
            writeU32(144, 0);
        }

        if (appendDummyPixels)
        {
            uint32_t mw = width;
            uint32_t mh = height;
            for (uint32_t mip = 0; mip < mipLevels; ++mip)
            {
                const uint32_t bx = std::max(1u, (mw + 3u) / 4u);
                const uint32_t by = std::max(1u, (mh + 3u) / 4u);
                const size_t sliceSize = static_cast<size_t>(bx) * by * blockSizeBytes;
                const size_t prev = buf.size();
                buf.resize(prev + sliceSize, static_cast<uint8_t>(mip + 1));
                mw = std::max(1u, mw / 2u);
                mh = std::max(1u, mh / 2u);
            }
        }

        return buf;
    }

    TEST(DDSLoaderTests, ParsesSyntheticBC1BC5BC7HeadersAndMipOffsets)
    {
        // 1. Legacy DXT1 (BC1)
        {
            auto bytes = BuildSyntheticDDS(256, 256, 9, MakeCC('D', 'X', 'T', '1'), 0, 8, false);
            DDSHeaderInfo info{};
            ASSERT_TRUE(DDSLoader::ParseHeaderFromMemory(bytes.data(), bytes.size(), info));
            EXPECT_EQ(info.width, 256u);
            EXPECT_EQ(info.height, 256u);
            EXPECT_EQ(info.mipLevels, 9u);
            EXPECT_EQ(info.format, nri::Format::BC1_RGBA_UNORM);
            EXPECT_EQ(info.blockSizeBytes, 8u);
            ASSERT_EQ(info.mips.size(), 9u);
            EXPECT_EQ(info.mips[0].fileOffset, 128u);
            EXPECT_EQ(info.mips[0].rowPitch, 64u * 8u);
            EXPECT_EQ(info.mips[0].slicePitch, 64u * 64u * 8u);
            for (size_t i = 1; i < info.mips.size(); ++i)
            {
                EXPECT_EQ(info.mips[i].fileOffset, info.mips[i - 1].fileOffset + info.mips[i - 1].slicePitch);
            }
        }

        // 2. Legacy ATI2 (BC5)
        {
            auto bytes = BuildSyntheticDDS(512, 512, 10, MakeCC('A', 'T', 'I', '2'), 0, 16, false);
            DDSHeaderInfo info{};
            ASSERT_TRUE(DDSLoader::ParseHeaderFromMemory(bytes.data(), bytes.size(), info));
            EXPECT_EQ(info.format, nri::Format::BC5_RG_UNORM);
            EXPECT_EQ(info.blockSizeBytes, 16u);
            EXPECT_EQ(info.mips[0].slicePitch, 128u * 128u * 16u);
        }

        // 3. DX10 BC7_UNORM_SRGB + tail-only ReadMipRange
        {
            auto bytes = BuildSyntheticDDS(256, 256, 9, MakeCC('D', 'X', '1', '0'), 99u /*BC7_UNORM_SRGB*/, 16, true);
            const auto tmpPath = std::filesystem::temp_directory_path() / "ignite_test_bc7_srgb.dds";
            {
                std::ofstream out(tmpPath, std::ios::binary);
                ASSERT_TRUE(out.is_open());
                out.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            }

            DDSHeaderInfo info{};
            ASSERT_TRUE(DDSLoader::ReadHeader(tmpPath, info));
            EXPECT_EQ(info.format, nri::Format::BC7_RGBA_SRGB);
            EXPECT_EQ(info.mips[0].fileOffset, 148u);

            std::vector<MipLevelData> tailMips;
            ASSERT_TRUE(DDSLoader::ReadMipRange(tmpPath, info, 2, 7, tailMips)); // 64x64 down to 1x1
            ASSERT_EQ(tailMips.size(), 7u);
            EXPECT_EQ(tailMips[0].width, 64u);
            EXPECT_EQ(tailMips[0].height, 64u);
            EXPECT_EQ(tailMips[0].data[0], 3u); // mip index 2 -> filled with (2 + 1)
            EXPECT_EQ(tailMips.back().width, 1u);
            EXPECT_EQ(tailMips.back().slicePitch, 16u);

            std::error_code ec;
            std::filesystem::remove(tmpPath, ec);
        }
    }

    TEST(DDSLoaderTests, ParsesRealBistroDDSIfPresent)
    {
        const std::filesystem::path baseColor = "D:/Dev/IgniteEngine/projects/ExternalAssets/Bistro_v5_2/Textures/Antenna_Metal_BaseColor.dds";
        const std::filesystem::path normalMap = "D:/Dev/IgniteEngine/projects/ExternalAssets/Bistro_v5_2/Textures/Antenna_Metal_Normal.dds";
        if (!std::filesystem::exists(baseColor) || !std::filesystem::exists(normalMap))
        {
            GTEST_SKIP() << "Bistro DDS textures not present on disk.";
        }

        DDSHeaderInfo bcInfo{};
        ASSERT_TRUE(DDSLoader::ReadHeader(baseColor, bcInfo));
        EXPECT_TRUE(texture_utils::IsBlockCompressedFormat(bcInfo.format));
        EXPECT_GE(bcInfo.mipLevels, 4u);

        DDSHeaderInfo normInfo{};
        ASSERT_TRUE(DDSLoader::ReadHeader(normalMap, normInfo));
        EXPECT_TRUE(texture_utils::IsBlockCompressedFormat(normInfo.format));

        // Verify tail-only read succeeds on real Bistro DDS
        const uint32_t tailStart = bcInfo.mipLevels > 6 ? (bcInfo.mipLevels - 6) : 0;
        std::vector<MipLevelData> tail;
        ASSERT_TRUE(DDSLoader::ReadMipRange(baseColor, bcInfo, tailStart, bcInfo.mipLevels - tailStart, tail));
        EXPECT_FALSE(tail.empty());
    }

    TEST(TextureStreamingTests, CalculateEstimatedGPUBytes_BlockCompressed)
    {
        TextureCreateInfo bc1Info{};
        bc1Info.width = 2048;
        bc1Info.height = 2048;
        bc1Info.mipLevels = 12;
        bc1Info.format = nri::Format::BC1_RGBA_UNORM;
        bc1Info.deferGpuCreate = true;
        auto bc1Tex = Texture::Create(bc1Info, "TestBC1");
        const uint64_t bc1Full = bc1Tex->CalculateEstimatedGPUBytes(0);
        // 2048x2048 BC1 full chain = 2,796,216 bytes (~2.67 MB)
        EXPECT_GT(bc1Full, 2700000ull);
        EXPECT_LT(bc1Full, 2900000ull);

        const uint64_t bc1Tail = bc1Tex->CalculateEstimatedGPUBytes(5); // 64x64..1x1
        EXPECT_LT(bc1Tail, 10240ull);

        TextureCreateInfo bc7Info = bc1Info;
        bc7Info.format = nri::Format::BC7_RGBA_UNORM;
        auto bc7Tex = Texture::Create(bc7Info, "TestBC7");
        const uint64_t bc7Full = bc7Tex->CalculateEstimatedGPUBytes(0);
        // 2048x2048 BC7 full chain = 5,592,432 bytes (~5.33 MB)
        EXPECT_GT(bc7Full, 5400000ull);
        EXPECT_LT(bc7Full, 5700000ull);
    }

    TEST(TextureStreamingTests, BudgetStaleDemotionAndHysteresis)
    {
        TextureStreamer::ResetForTest();

        TextureCreateInfo info{};
        info.width = 2048;
        info.height = 2048;
        info.mipLevels = 12;
        info.format = nri::Format::BC7_RGBA_UNORM;
        info.deferGpuCreate = true;

        auto texA = Texture::Create(info, "StreamA");
        auto texB = Texture::Create(info, "StreamB");
        texA->InitializeStreamingMetadata();
        texB->InitializeStreamingMetadata();

        TextureStreamerConfig cfg{};
        cfg.vramBudgetBytes = 6ull * 1024ull * 1024ull; // fits ~1 full 2048x2048 BC7 texture
        cfg.maxUploadsPerFrame = 2;
        cfg.maxUploadBytesPerFrame = 16ull * 1024ull * 1024ull;
        cfg.demoteAfterUnseenFrames = 5;
        cfg.minFramesBetweenResChanges = 2;
        TextureStreamer::SetConfig(cfg);

        texA->SetResidentMipOffset(texA->GetTailMipOffset());
        texB->SetResidentMipOffset(texB->GetTailMipOffset());

        TextureStreamer::RequestTexture(texA, 1.0f, 1.0f);
        TextureStreamer::ProcessFrame();
        EXPECT_EQ(texA->GetResidentMipOffset(), 0u);
        const uint64_t vramWithA = TextureStreamer::GetTrackedVRAMBytes();
        EXPECT_LE(vramWithA, cfg.vramBudgetBytes);

        // Request B closely without requesting A; wait past hysteresis + stale window
        for (int i = 0; i < 8; ++i)
        {
            TextureStreamer::RequestTexture(texB, 1.0f, 1.0f);
            TextureStreamer::ProcessFrame();
        }
        EXPECT_EQ(texA->GetResidentMipOffset(), texA->GetTailMipOffset());
        EXPECT_EQ(texB->GetResidentMipOffset(), 0u);
        EXPECT_GE(TextureStreamer::GetEvictionCount(), 1u);
        EXPECT_LE(TextureStreamer::GetTrackedVRAMBytes(), cfg.vramBudgetBytes);

        TextureStreamer::ResetForTest();
    }

    TEST(TextureStreamingTests, CpuBufferFreedAfterUpload)
    {
        TextureCreateInfo info{};
        info.width = 64;
        info.height = 64;
        info.mipLevels = 1;
        info.format = nri::Format::RGBA8_UNORM;
        info.keepCpuData = false;
        info.deferGpuCreate = false;

        std::vector<uint8_t> pixels(64 * 64 * 4, 255);
        auto tex = Texture::Create(pixels, info, nullptr, "CpuFreeTest");
        ASSERT_NE(tex, nullptr);
        EXPECT_EQ(tex->GetEstimatedCpuBytes(), 0u);
        EXPECT_EQ(tex->GetBufferCapacityBytes(), 0u);
    }

    TEST(TextureStreamingTests, UncompressedDownsampleCap)
    {
        // Construct a minimal 128x64? No, use raw synthetic DDS or skip if no image encoder;
        // verify downsampling directly with TextureCreateInfo::maxTextureDimension via a BMP/TGA file.
        const uint32_t w = 256;
        const uint32_t h = 128;
        const auto tmpTga = std::filesystem::temp_directory_path() / "ignite_test_downsample_cap.tga";
        {
            uint8_t hdr[18]{};
            hdr[2] = 2; // uncompressed true-color TGA
            hdr[12] = static_cast<uint8_t>(w & 0xFF);
            hdr[13] = static_cast<uint8_t>((w >> 8) & 0xFF);
            hdr[14] = static_cast<uint8_t>(h & 0xFF);
            hdr[15] = static_cast<uint8_t>((h >> 8) & 0xFF);
            hdr[16] = 32; // 32 bpp
            std::vector<uint8_t> img(w * h * 4, 128);
            std::ofstream out(tmpTga, std::ios::binary);
            ASSERT_TRUE(out.is_open());
            out.write(reinterpret_cast<const char *>(hdr), sizeof(hdr));
            out.write(reinterpret_cast<const char *>(img.data()), static_cast<std::streamsize>(img.size()));
        }

        TextureCreateInfo info{};
        info.format = nri::Format::RGBA8_UNORM;
        info.mipLevels = 1;
        info.keepCpuData = false;
        info.deferGpuCreate = true;
        info.maxTextureDimension = 64;

        auto tex = Texture::Create(tmpTga, info, nullptr, "DownsampleCapTest");
        ASSERT_NE(tex, nullptr);
        EXPECT_EQ(tex->GetWidth(), 64);
        EXPECT_EQ(tex->GetHeight(), 32);

        std::error_code ec;
        std::filesystem::remove(tmpTga, ec);
    }

    static uint64_t PackBC4Rows(uint16_t r0, uint16_t r1, uint16_t r2, uint16_t r3)
    {
        return static_cast<uint64_t>(r0 & 0xFFFu)
            | (static_cast<uint64_t>(r1 & 0xFFFu) << 12)
            | (static_cast<uint64_t>(r2 & 0xFFFu) << 24)
            | (static_cast<uint64_t>(r3 & 0xFFFu) << 36);
    }

    static void WriteBC4Block(uint8_t *dst, uint8_t e0, uint8_t e1, uint16_t r0, uint16_t r1, uint16_t r2, uint16_t r3)
    {
        dst[0] = e0;
        dst[1] = e1;
        const uint64_t bits = PackBC4Rows(r0, r1, r2, r3);
        std::memcpy(dst + 2, &bits, 6);
    }

    static uint64_t ReadBC4Bits(const uint8_t *src)
    {
        uint64_t bits = 0;
        std::memcpy(&bits, src + 2, 6);
        return bits;
    }

    TEST(DDSLoaderTests, FlipMipVertical_BC1_BC3_BC5_AndRoundTrip)
    {
        // BC1 8x8 (2x2 blocks)
        {
            MipLevelData mip;
            mip.width = 8;
            mip.height = 8;
            mip.rowPitch = 2 * 8;
            mip.slicePitch = mip.rowPitch * 2;
            mip.data.resize(mip.slicePitch, 0);

            auto setBC1 = [&](uint32_t bx, uint32_t by, uint16_t c0, uint16_t c1, uint8_t r0, uint8_t r1, uint8_t r2, uint8_t r3)
            {
                uint8_t *b = mip.data.data() + by * mip.rowPitch + bx * 8;
                std::memcpy(b, &c0, 2);
                std::memcpy(b + 2, &c1, 2);
                b[4] = r0; b[5] = r1; b[6] = r2; b[7] = r3;
            };
            setBC1(0, 0, 0x1111, 0x2222, 0x10, 0x20, 0x30, 0x40);
            setBC1(1, 0, 0x3333, 0x4444, 0x11, 0x21, 0x31, 0x41);
            setBC1(0, 1, 0x5555, 0x6666, 0xA0, 0xB0, 0xC0, 0xD0);
            setBC1(1, 1, 0x7777, 0x8888, 0xA1, 0xB1, 0xC1, 0xD1);

            const std::vector<uint8_t> orig = mip.data;
            ASSERT_TRUE(DDSLoader::FlipMipVertical(mip, nri::Format::BC1_RGBA_UNORM));

            // Block (0,0) should now contain old block (0,1) with rows reversed
            const uint8_t *b00 = mip.data.data();
            uint16_t c0 = 0;
            std::memcpy(&c0, b00, 2);
            EXPECT_EQ(c0, 0x5555u);
            EXPECT_EQ(b00[4], 0xD0u);
            EXPECT_EQ(b00[5], 0xC0u);
            EXPECT_EQ(b00[6], 0xB0u);
            EXPECT_EQ(b00[7], 0xA0u);

            // Block (1,1) should now contain old block (1,0) with rows reversed
            const uint8_t *b11 = mip.data.data() + mip.rowPitch + 8;
            std::memcpy(&c0, b11, 2);
            EXPECT_EQ(c0, 0x3333u);
            EXPECT_EQ(b11[4], 0x41u);
            EXPECT_EQ(b11[5], 0x31u);
            EXPECT_EQ(b11[6], 0x21u);
            EXPECT_EQ(b11[7], 0x11u);

            // Double flip round-trip
            ASSERT_TRUE(DDSLoader::FlipMipVertical(mip, nri::Format::BC1_RGBA_UNORM));
            EXPECT_EQ(mip.data, orig);
        }

        // BC3 8x8 (2x2 blocks)
        {
            MipLevelData mip;
            mip.width = 8;
            mip.height = 8;
            mip.rowPitch = 2 * 16;
            mip.slicePitch = mip.rowPitch * 2;
            mip.data.resize(mip.slicePitch, 0);

            uint8_t *b00 = mip.data.data();
            WriteBC4Block(b00, 10, 20, 0x123, 0x456, 0x789, 0xABC);
            b00[12] = 1; b00[13] = 2; b00[14] = 3; b00[15] = 4;

            uint8_t *b01 = mip.data.data() + mip.rowPitch;
            WriteBC4Block(b01, 30, 40, 0x111, 0x222, 0x333, 0x444);
            b01[12] = 5; b01[13] = 6; b01[14] = 7; b01[15] = 8;

            const std::vector<uint8_t> orig = mip.data;
            ASSERT_TRUE(DDSLoader::FlipMipVertical(mip, nri::Format::BC3_RGBA_UNORM));

            EXPECT_EQ(mip.data[0], 30u);
            EXPECT_EQ(mip.data[1], 40u);
            EXPECT_EQ(ReadBC4Bits(mip.data.data()), PackBC4Rows(0x444, 0x333, 0x222, 0x111));
            EXPECT_EQ(mip.data[12], 8u);
            EXPECT_EQ(mip.data[13], 7u);
            EXPECT_EQ(mip.data[14], 6u);
            EXPECT_EQ(mip.data[15], 5u);

            const uint8_t *flipped01 = mip.data.data() + mip.rowPitch;
            EXPECT_EQ(flipped01[0], 10u);
            EXPECT_EQ(ReadBC4Bits(flipped01), PackBC4Rows(0xABC, 0x789, 0x456, 0x123));
            EXPECT_EQ(flipped01[12], 4u);
            EXPECT_EQ(flipped01[15], 1u);

            ASSERT_TRUE(DDSLoader::FlipMipVertical(mip, nri::Format::BC3_RGBA_UNORM));
            EXPECT_EQ(mip.data, orig);
        }

        // BC5 8x8 (2x2 blocks)
        {
            MipLevelData mip;
            mip.width = 8;
            mip.height = 8;
            mip.rowPitch = 2 * 16;
            mip.slicePitch = mip.rowPitch * 2;
            mip.data.resize(mip.slicePitch, 0);

            WriteBC4Block(mip.data.data(), 1, 2, 0x001, 0x002, 0x003, 0x004);
            WriteBC4Block(mip.data.data() + 8, 3, 4, 0x101, 0x102, 0x103, 0x104);
            WriteBC4Block(mip.data.data() + mip.rowPitch, 5, 6, 0x201, 0x202, 0x203, 0x204);
            WriteBC4Block(mip.data.data() + mip.rowPitch + 8, 7, 8, 0x301, 0x302, 0x303, 0x304);

            const std::vector<uint8_t> orig = mip.data;
            ASSERT_TRUE(DDSLoader::FlipMipVertical(mip, nri::Format::BC5_RG_UNORM));

            EXPECT_EQ(ReadBC4Bits(mip.data.data()), PackBC4Rows(0x204, 0x203, 0x202, 0x201));
            EXPECT_EQ(ReadBC4Bits(mip.data.data() + 8), PackBC4Rows(0x304, 0x303, 0x302, 0x301));
            EXPECT_EQ(ReadBC4Bits(mip.data.data() + mip.rowPitch), PackBC4Rows(0x004, 0x003, 0x002, 0x001));
            EXPECT_EQ(ReadBC4Bits(mip.data.data() + mip.rowPitch + 8), PackBC4Rows(0x104, 0x103, 0x102, 0x101));

            ASSERT_TRUE(DDSLoader::FlipMipVertical(mip, nri::Format::BC5_RG_UNORM));
            EXPECT_EQ(mip.data, orig);
        }

        // Edge cases: 2x2 swaps only rows 0<->1; 1x1 is unchanged
        {
            MipLevelData mip2;
            mip2.width = 2;
            mip2.height = 2;
            mip2.rowPitch = 8;
            mip2.slicePitch = 8;
            mip2.data = { 0, 0, 0, 0, 0xAA, 0xBB, 0xCC, 0xDD };
            ASSERT_TRUE(DDSLoader::FlipMipVertical(mip2, nri::Format::BC1_RGBA_UNORM));
            EXPECT_EQ(mip2.data[4], 0xBBu);
            EXPECT_EQ(mip2.data[5], 0xAAu);
            EXPECT_EQ(mip2.data[6], 0xCCu);
            EXPECT_EQ(mip2.data[7], 0xDDu);

            MipLevelData mip1;
            mip1.width = 1;
            mip1.height = 1;
            mip1.rowPitch = 8;
            mip1.slicePitch = 8;
            mip1.data = { 1, 2, 3, 4, 0xAA, 0xBB, 0xCC, 0xDD };
            const std::vector<uint8_t> orig1 = mip1.data;
            ASSERT_TRUE(DDSLoader::FlipMipVertical(mip1, nri::Format::BC1_RGBA_UNORM));
            EXPECT_EQ(mip1.data, orig1);
        }

        // Uncompressed RGBA8 4x4
        {
            MipLevelData mip;
            mip.width = 4;
            mip.height = 4;
            mip.rowPitch = 16;
            mip.slicePitch = 64;
            mip.data.resize(64);
            for (uint32_t y = 0; y < 4; ++y)
                std::fill_n(mip.data.data() + y * 16, 16, static_cast<uint8_t>(y + 1));

            const std::vector<uint8_t> orig = mip.data;
            ASSERT_TRUE(DDSLoader::FlipMipVertical(mip, nri::Format::RGBA8_UNORM));
            EXPECT_EQ(mip.data[0], 4u);
            EXPECT_EQ(mip.data[16], 3u);
            EXPECT_EQ(mip.data[32], 2u);
            EXPECT_EQ(mip.data[48], 1u);

            ASSERT_TRUE(DDSLoader::FlipMipVertical(mip, nri::Format::RGBA8_UNORM));
            EXPECT_EQ(mip.data, orig);
        }
    }
}
