// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "font.hpp"

#include "ignite/core/logger.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/time.hpp"
#include "ignite/asset/asset_worker.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/graphics/bindless_system.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"

#include "GlyphGeometry.h"
#include "FontGeometry.h"
#include "BitmapAtlasStorage.h"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <cmath>
#include <fstream>

namespace ignite
{
    static constexpr auto DEFAULT_ANGLE_THRESHOLD = 3.0;
    static constexpr auto LCG_MULTIPLIER = 6364136223846793005ull;
    static constexpr auto LCG_INCREMENT = 1442695040888963407ull;

    template<typename T, typename S, int N, msdf_atlas::GeneratorFunction<S, N> GenFunc>
    static Ref<Texture> CreateAndCacheAtlas(const std::vector<msdf_atlas::GlyphGeometry> &glyphs, uint32_t width, uint32_t height, Font *f)
    {
        msdf_atlas::GeneratorAttributes attributes;
        attributes.config.overlapSupport = true;
        attributes.scanlinePass = true;

        msdf_atlas::ImmediateAtlasGenerator<S, N, GenFunc, msdf_atlas::BitmapAtlasStorage<T, N>> generator(width, height);
        generator.setAttributes(attributes);
        generator.setThreadCount(static_cast<int>(std::max(1u, std::thread::hardware_concurrency())));
        generator.generate(glyphs.data(), static_cast<int>(glyphs.size()));

        auto bitmap = static_cast<msdfgen::BitmapConstRef<T, N>>(generator.atlasStorage());

        const size_t pixelCount = static_cast<size_t>(bitmap.width) * static_cast<size_t>(bitmap.height);
        std::vector<uint8_t> rgbaPixels(pixelCount * 4u, 255u);

        float minValueF = std::numeric_limits<float>::max();
        float maxValueF = std::numeric_limits<float>::lowest();
        uint8_t minValue = 255;
        uint8_t maxValue = 0;
        size_t nonZeroCount = 0;
        for (size_t i = 0; i < pixelCount; ++i)
        {
            const size_t sourceOffset = i * static_cast<size_t>(N);
            const size_t targetOffset = i * 4u;

            auto readChannel = [&](size_t channel) -> float
            {
                if constexpr (std::is_floating_point_v<T>)
                {
                    return std::clamp(static_cast<float>(bitmap.pixels[sourceOffset + channel]), 0.0f, 1.0f);
                }
                else
                {
                    return std::clamp(static_cast<float>(bitmap.pixels[sourceOffset + channel]) / 255.0f, 0.0f, 1.0f);
                }
            };

            const float rf = readChannel(0);
            const float gf = readChannel(1);
            const float bf = readChannel(2);

            const uint8_t r = static_cast<uint8_t>(rf * 255.0f + 0.5f);
            const uint8_t g = static_cast<uint8_t>(gf * 255.0f + 0.5f);
            const uint8_t b = static_cast<uint8_t>(bf * 255.0f + 0.5f);
            rgbaPixels[targetOffset + 0] = r;
            rgbaPixels[targetOffset + 1] = g;
            rgbaPixels[targetOffset + 2] = b;

            minValueF = std::min(minValueF, std::min(rf, std::min(gf, bf)));
            maxValueF = std::max(maxValueF, std::max(rf, std::max(gf, bf)));
            minValue = std::min(minValue, std::min(r, std::min(g, b)));
            maxValue = std::max(maxValue, std::max(r, std::max(g, b)));
            nonZeroCount += (r != 0) + (g != 0) + (b != 0);
        }

        LOG_INFO("[Font] MSDF atlas float range: min={} max={}", minValueF, maxValueF);
        LOG_INFO("[Font] MSDF atlas 8-bit range: min={} max={} nonZeroChannels={}/{}", minValue, maxValue, nonZeroCount, pixelCount * 3ull);

        TextureCreateInfo createInfo;
        createInfo.width = width;
        createInfo.height = height;
        createInfo.mipLevels = 1;
        createInfo.format = nri::Format::RGBA8_UNORM;
        createInfo.initialLayout = nri::Layout::SHADER_RESOURCE;
        createInfo.samplerLinearFiltering = true;
        createInfo.keepInitialState = true;
        createInfo.keepCpuData = true;
        createInfo.deferGpuCreate = true;

        Ref<Texture> atlas = Texture::Create(rgbaPixels, createInfo, nullptr, "MSDF Font Atlas");
        atlas->SetReadyFlag(false);

        if (f)
        {
            f->SetAtlasTexture(atlas);
        }

        atlas->PrepareUploadData(4);
        std::weak_ptr<Asset> weakAsset = f ? f->weak_from_this() : std::weak_ptr<Asset>();
        Texture::SubmitAsyncUpload(atlas, [atlas, weakAsset]()
        {
            if (auto locked = weakAsset.lock())
            {
                auto font = std::static_pointer_cast<Font>(locked);
                font->SetReadyFlag(atlas->IsReady());
                font->SetLoadingFlag(false);
                font->NotifyChange();
            }
        });

        if (!DeviceManager::GetInstance() || !DeviceManager::GetInstance()->GetDevice())
        {
            if (f)
            {
                f->SetLoadingFlag(false);
            }
        }

        return atlas;
    }

    Font::Font()
    {
        m_Ready = false;
    }

    Font::Font(const std::filesystem::path &filepath)
    {
        m_Ready = false;
        m_Loading.store(true, std::memory_order_release);
        LoadGlyphs(filepath);
    }

    Font::~Font()
    {
        m_Glyphs.clear();
        std::lock_guard<std::mutex> lock(m_RasterMutex);
        m_RasterAtlases.clear();
    }

    bool Font::HasFontData() const
    {
        std::lock_guard<std::mutex> lock(m_RasterMutex);
        return !m_FontFileBytes.empty() || !m_ResolvedFilepath.empty();
    }

    const RasterFontAtlas *Font::GetOrCreateRasterAtlas(uint32_t pixelSize, nri::CommandBuffer *cmd, uint64_t frameIndex)
    {
        const uint32_t clampedSize = std::clamp(pixelSize, 8u, 128u);

        std::lock_guard<std::mutex> lock(m_RasterMutex);
        if (auto it = m_RasterAtlases.find(clampedSize); it != m_RasterAtlases.end())
        {
            RasterFontAtlas *existing = it->second.get();
            if (frameIndex != 0)
                existing->lastUsedFrame = frameIndex;
            if (existing->atlasTexture && !existing->atlasTexture->IsReady() && cmd)
            {
                existing->atlasTexture->SetData(cmd, 1);
                BindlessSystem::FlushPendingWrites();
            }
            return existing;
        }

        if (m_FontFileBytes.empty() && !m_ResolvedFilepath.empty())
        {
            std::ifstream ifs(m_ResolvedFilepath, std::ios::binary | std::ios::ate);
            if (ifs.is_open())
            {
                const std::streamsize size = ifs.tellg();
                if (size > 0)
                {
                    ifs.seekg(0, std::ios::beg);
                    m_FontFileBytes.resize(static_cast<size_t>(size));
                    if (!ifs.read(reinterpret_cast<char *>(m_FontFileBytes.data()), size))
                    {
                        m_FontFileBytes.clear();
                    }
                }
            }
        }

        if (m_FontFileBytes.empty())
        {
            return nullptr;
        }

        static std::mutex s_FreeTypeMutex;
        static FT_Library s_FTLibrary = nullptr;

        struct PackedGlyphBitmap
        {
            uint32_t codepoint = 0;
            uint32_t ftIndex = 0;
            int32_t bearingX = 0;
            int32_t bearingY = 0;
            int32_t width = 0;
            int32_t height = 0;
            float advanceX = 0.0f;
            std::vector<uint8_t> pixels;
        };

        std::vector<PackedGlyphBitmap> glyphBitmaps;
        glyphBitmaps.reserve(0x00FF - 0x0020 + 1);
        Scope<RasterFontAtlas> atlas = CreateScope<RasterFontAtlas>();
        atlas->pixelSize = clampedSize;
        atlas->lastUsedFrame = frameIndex;

        {
            std::lock_guard<std::mutex> ftLock(s_FreeTypeMutex);
            if (!s_FTLibrary)
            {
                if (FT_Init_FreeType(&s_FTLibrary) != 0)
                {
                    LOG_ERROR("[Font] FT_Init_FreeType failed");
                    return nullptr;
                }
            }

            FT_Face face = nullptr;
            if (FT_New_Memory_Face(
                    s_FTLibrary,
                    m_FontFileBytes.data(),
                    static_cast<FT_Long>(m_FontFileBytes.size()),
                    0,
                    &face) != 0 || !face)
            {
                LOG_ERROR("[Font] FT_New_Memory_Face failed for raster atlas {}px", clampedSize);
                return nullptr;
            }

            FT_Set_Pixel_Sizes(face, 0, clampedSize);

            atlas->ascender = std::round(static_cast<float>(face->size->metrics.ascender) / 64.0f);
            atlas->descender = std::round(static_cast<float>(face->size->metrics.descender) / 64.0f);
            atlas->lineHeight = std::max(
                static_cast<float>(clampedSize),
                std::round(static_cast<float>(face->size->metrics.height) / 64.0f));

            constexpr uint32_t kFirstCodepoint = 0x0020;
            constexpr uint32_t kLastCodepoint = 0x00FF;

            std::unordered_map<uint32_t, FT_UInt> asciiIndices;
            for (uint32_t cp = kFirstCodepoint; cp <= kLastCodepoint; ++cp)
            {
                const FT_UInt glyphIndex = FT_Get_Char_Index(face, cp);
                if (glyphIndex == 0 && cp != '?')
                    continue;

                if (FT_Load_Glyph(face, glyphIndex, FT_LOAD_RENDER | FT_LOAD_TARGET_LIGHT) != 0)
                    continue;

                FT_GlyphSlot slot = face->glyph;
                const FT_Bitmap &bm = slot->bitmap;

                PackedGlyphBitmap entry;
                entry.codepoint = cp;
                entry.ftIndex = glyphIndex;
                entry.bearingX = static_cast<int32_t>(slot->bitmap_left);
                entry.bearingY = static_cast<int32_t>(slot->bitmap_top);
                entry.width = static_cast<int32_t>(bm.width);
                entry.height = static_cast<int32_t>(bm.rows);
                entry.advanceX = std::round(static_cast<float>(slot->advance.x) / 64.0f);

                if (entry.width > 0 && entry.height > 0 && bm.buffer)
                {
                    entry.pixels.resize(static_cast<size_t>(entry.width) * static_cast<size_t>(entry.height), 0u);
                    const int srcPitchAbs = std::abs(bm.pitch);
                    for (int32_t row = 0; row < entry.height; ++row)
                    {
                        const uint8_t *srcRow = (bm.pitch >= 0)
                            ? (bm.buffer + static_cast<size_t>(row) * static_cast<size_t>(srcPitchAbs))
                            : (bm.buffer + static_cast<size_t>(entry.height - 1 - row) * static_cast<size_t>(srcPitchAbs));
                        uint8_t *dstRow = entry.pixels.data() + static_cast<size_t>(row) * static_cast<size_t>(entry.width);
                        std::memcpy(dstRow, srcRow, static_cast<size_t>(entry.width));
                    }
                }

                if (cp >= 0x20 && cp <= 0x7E)
                    asciiIndices.emplace(cp, glyphIndex);

                glyphBitmaps.push_back(std::move(entry));
            }

            if (FT_HAS_KERNING(face))
            {
                for (const auto &[cpL, idxL] : asciiIndices)
                {
                    for (const auto &[cpR, idxR] : asciiIndices)
                    {
                        FT_Vector kern = {};
                        if (FT_Get_Kerning(face, idxL, idxR, FT_KERNING_DEFAULT, &kern) == 0 && kern.x != 0)
                        {
                            const float kx = std::round(static_cast<float>(kern.x) / 64.0f);
                            if (std::abs(kx) >= 0.5f)
                            {
                                const uint64_t key = (static_cast<uint64_t>(cpL) << 32) | static_cast<uint64_t>(cpR);
                                atlas->kerningPairs.emplace(key, kx);
                            }
                        }
                    }
                }
            }

            FT_Done_Face(face);
        }

        // Shelf-pack glyphs with 1px zero padding on all sides into a power-of-two R8 atlas.
        constexpr uint32_t kPadding = 1u;
        uint32_t atlasW = (clampedSize <= 24u) ? 256u : ((clampedSize <= 56u) ? 512u : 1024u);
        uint32_t atlasH = atlasW;

        struct PackedPos
        {
            uint32_t x = 0;
            uint32_t y = 0;
        };
        std::vector<PackedPos> positions(glyphBitmaps.size());

        bool packed = false;
        while (!packed && atlasW <= 2048u && atlasH <= 2048u)
        {
            uint32_t penX = kPadding;
            uint32_t penY = kPadding;
            uint32_t shelfH = 0;
            packed = true;

            for (size_t i = 0; i < glyphBitmaps.size(); ++i)
            {
                const uint32_t gw = static_cast<uint32_t>(std::max(0, glyphBitmaps[i].width));
                const uint32_t gh = static_cast<uint32_t>(std::max(0, glyphBitmaps[i].height));
                if (gw == 0 || gh == 0)
                {
                    positions[i] = { 0, 0 };
                    continue;
                }

                if (penX + gw + kPadding > atlasW)
                {
                    penX = kPadding;
                    penY += shelfH + kPadding;
                    shelfH = 0;
                }
                if (penY + gh + kPadding > atlasH || penX + gw + kPadding > atlasW)
                {
                    packed = false;
                    break;
                }

                positions[i] = { penX, penY };
                penX += gw + kPadding;
                shelfH = std::max(shelfH, gh);
            }

            if (!packed)
            {
                if (atlasH < atlasW)
                    atlasH *= 2u;
                else
                    atlasW *= 2u;
            }
        }

        if (!packed)
        {
            LOG_ERROR("[Font] Raster atlas {}px exceeded 2048x2048 max dimensions", clampedSize);
            return nullptr;
        }

        atlas->atlasWidth = atlasW;
        atlas->atlasHeight = atlasH;

        std::vector<uint8_t> r8Pixels(static_cast<size_t>(atlasW) * static_cast<size_t>(atlasH), 0u);
        const float invW = 1.0f / static_cast<float>(atlasW);
        const float invH = 1.0f / static_cast<float>(atlasH);

        for (size_t i = 0; i < glyphBitmaps.size(); ++i)
        {
            const auto &src = glyphBitmaps[i];
            const auto &pos = positions[i];

            RasterGlyphMetrics m;
            m.bearingX = src.bearingX;
            m.bearingY = src.bearingY;
            m.width = src.width;
            m.height = src.height;
            m.advanceX = src.advanceX;

            if (src.width > 0 && src.height > 0 && !src.pixels.empty())
            {
                for (int32_t row = 0; row < src.height; ++row)
                {
                    uint8_t *dstRow = r8Pixels.data() + (static_cast<size_t>(pos.y + static_cast<uint32_t>(row)) * atlasW) + pos.x;
                    const uint8_t *srcRow = src.pixels.data() + static_cast<size_t>(row) * static_cast<size_t>(src.width);
                    std::memcpy(dstRow, srcRow, static_cast<size_t>(src.width));
                }
                m.uvMin = glm::vec2(static_cast<float>(pos.x) * invW, static_cast<float>(pos.y) * invH);
                m.uvMax = glm::vec2(static_cast<float>(pos.x + static_cast<uint32_t>(src.width)) * invW,
                                    static_cast<float>(pos.y + static_cast<uint32_t>(src.height)) * invH);
            }

            atlas->glyphs.emplace(src.codepoint, m);
        }

        if (DeviceManager::GetInstance() && DeviceManager::GetInstance()->GetDevice())
        {
            TextureCreateInfo info;
            info.width = atlasW;
            info.height = atlasH;
            info.mipLevels = 1;
            info.format = nri::Format::R8_UNORM;
            info.initialLayout = nri::Layout::SHADER_RESOURCE;
            info.samplerLinearFiltering = false;
            info.bindless = true;
            info.keepInitialState = true;
            info.keepCpuData = false;
            info.deferGpuCreate = true;

            Ref<Texture> tex = Texture::Create(r8Pixels, info, nullptr, std::format("Raster Font Atlas {}px", clampedSize));
            tex->SetData(cmd, 1);
            BindlessSystem::FlushPendingWrites();
            atlas->atlasTexture = std::move(tex);
        }

        // Safe LRU eviction: only evict when cache grows beyond 16 sizes and the entry is old enough
        // to no longer be referenced by any in-flight GPU frame.
        constexpr size_t kMaxRasterSizes = 16;
        if (m_RasterAtlases.size() >= kMaxRasterSizes)
        {
            auto victim = m_RasterAtlases.end();
            uint64_t oldestFrame = std::numeric_limits<uint64_t>::max();
            for (auto it = m_RasterAtlases.begin(); it != m_RasterAtlases.end(); ++it)
            {
                const uint64_t used = it->second ? it->second->lastUsedFrame : 0;
                const bool safeToEvict = (frameIndex == 0) || (used + 8u < frameIndex);
                if (safeToEvict && used < oldestFrame)
                {
                    oldestFrame = used;
                    victim = it;
                }
            }
            if (victim != m_RasterAtlases.end())
            {
                m_RasterAtlases.erase(victim);
            }
        }

        RasterFontAtlas *rawPtr = atlas.get();
        m_RasterAtlases.emplace(clampedSize, std::move(atlas));
        return rawPtr;
    }

    glm::vec2 Font::MeasureString2D(const std::string &str, float physicalPxSize, float kerning, float lineSpacing, nri::CommandBuffer *cmd)
    {
        if (str.empty())
            return glm::vec2(0.0f);

        const uint32_t pxSize = std::clamp(static_cast<uint32_t>(std::lround(physicalPxSize)), 8u, 128u);
        const RasterFontAtlas *atlas = GetOrCreateRasterAtlas(pxSize, cmd, 0);
        if (!atlas)
            return glm::vec2(0.0f);

        float lineW = 0.0f;
        float maxW = 0.0f;
        float totalH = atlas->lineHeight;

        const auto spaceIt = atlas->glyphs.find(' ');
        const float spaceAdv = (spaceIt != atlas->glyphs.end()) ? spaceIt->second.advanceX : std::round(static_cast<float>(pxSize) * 0.25f);
        const auto fallbackIt = atlas->glyphs.find('?');

        for (size_t i = 0; i < str.size(); ++i)
        {
            const unsigned char ch = static_cast<unsigned char>(str[i]);
            if (ch == '\r')
                continue;
            if (ch == '\n')
            {
                maxW = std::max(maxW, lineW);
                lineW = 0.0f;
                totalH += atlas->lineHeight + lineSpacing;
                continue;
            }
            if (ch == '\t')
            {
                lineW += 4.0f * (spaceAdv + kerning);
                continue;
            }

            float adv = spaceAdv;
            if (ch != ' ')
            {
                auto it = atlas->glyphs.find(ch);
                if (it == atlas->glyphs.end())
                    it = fallbackIt;
                if (it == atlas->glyphs.end())
                    continue;
                adv = it->second.advanceX;
            }

            if (i + 1 < str.size())
            {
                const unsigned char nextCh = static_cast<unsigned char>(str[i + 1]);
                const uint64_t kernKey = (static_cast<uint64_t>(ch) << 32) | static_cast<uint64_t>(nextCh);
                if (auto kit = atlas->kerningPairs.find(kernKey); kit != atlas->kerningPairs.end())
                    adv += kit->second;
            }
            lineW += adv + kerning;
        }

        maxW = std::max(maxW, lineW);
        return glm::vec2(maxW, totalH);
    }

	Ref<Font> Font::Create(const std::filesystem::path &filepath, bool async)
	{
        Ref<Font> font = CreateRef<Font>();
        font->m_Loading.store(true, std::memory_order_release);

        if (async)
        {
            std::weak_ptr<Asset> weakAsset = font->weak_from_this();
            const std::string jobName = std::format("Loading font {}...", filepath.filename().string());
            AssetWorker::SubmitJob(jobName, [weakAsset, filepath]()
            {
                if (auto locked = weakAsset.lock())
                {
                    auto lockedFont = std::static_pointer_cast<Font>(locked);
                    lockedFont->LoadGlyphs(filepath);
                }
            });
        }
        else
        {
            font->LoadGlyphs(filepath);
        }

		return font;
	}

	glm::vec2 Font::MeasureString(const std::string &str, float kerning, float linespacing) const
	{
        if (!IsReady() || str.empty())
        {
            return glm::vec2(0.0f);
        }

		double x = 0.0;
		double y = 0.0;
		double maxX = 0.0;
		double minY = 0.0;

		const auto &metrics = m_FontGeometry.getMetrics();
        const double metricHeight = metrics.ascenderY - metrics.descenderY;
        if (metricHeight == 0.0)
        {
            return glm::vec2(0.0f);
        }

		double fsScale = 1.0 / metricHeight;
        const auto *spaceGlyph = m_FontGeometry.getGlyph(' ');
		const double spaceGlypAdvance = spaceGlyph ? spaceGlyph->getAdvance() : 0.25;

		for (size_t i = 0; i < str.size(); ++i)
		{
			char character = str[i];
			if (character == '\r') continue;

			if (character == '\n')
			{
				maxX = std::max(maxX, x);
				x = 0.0;
				y -= fsScale * metrics.lineHeight + linespacing;
				minY = std::min(minY, y);
				continue;
			}

			if (character == ' ')
			{
				float advance = static_cast<float>(spaceGlypAdvance);
				if (i < str.size() - 1)
				{
					char nextCharacter = str[i + 1];
					double dAdvance;
					m_FontGeometry.getAdvance(dAdvance, character, nextCharacter);
					advance = static_cast<float>(dAdvance);
				}
				x += fsScale * advance + kerning;
				continue;
			}

			if (character == '\t')
			{
				x += 4.0 * (fsScale * spaceGlypAdvance + kerning);
				continue;
			}

			auto glyph = m_FontGeometry.getGlyph(character);
			if (!glyph) glyph = m_FontGeometry.getGlyph('?');
			if (!glyph) continue;

			double advance = glyph->getAdvance();
			if (i < str.size() - 1)
			{
				char nextCharacter = str[i + 1];
				m_FontGeometry.getAdvance(advance, character, nextCharacter);
			}
			x += fsScale * advance + kerning;
		}

		maxX = std::max(maxX, x);
		y -= fsScale * metrics.lineHeight;
		minY = std::min(minY, y);

		return glm::vec2(static_cast<float>(maxX), static_cast<float>(-minY));
	}

    void Font::LoadGlyphs(const std::filesystem::path &filepath)
    {
        m_Ready = false;
        m_Loading.store(true, std::memory_order_release);

        msdfgen::FreetypeHandle *ft = msdfgen::initializeFreetype();

        std::filesystem::path resolvedPath = filepath;
        std::error_code ec;
        if (!std::filesystem::exists(resolvedPath, ec))
        {
            const std::filesystem::path candidates[] = {
                filepath.parent_path() / "JetBrainsMono-Bold.ttf",
                "Assets/Fonts/JetBrainsMono-Bold.ttf",
                "example/Assets/Fonts/JetBrainsMono-Bold.ttf",
                "resources/fonts/segoeui.ttf",
                "ignite/editor/resources/fonts/segoeui.ttf",
                "C:/Windows/Fonts/consolab.ttf",
                "C:/Windows/Fonts/segoeuib.ttf",
                "C:/Windows/Fonts/segoeui.ttf"
            };
            for (const auto &candidate : candidates)
            {
                if (!candidate.empty() && std::filesystem::exists(candidate, ec))
                {
                    resolvedPath = candidate;
                    break;
                }
            }
        }

        std::string filepathStr = resolvedPath.generic_string();
        {
            std::ifstream ifs(resolvedPath, std::ios::binary | std::ios::ate);
            if (ifs.is_open())
            {
                const std::streamsize size = ifs.tellg();
                if (size > 0)
                {
                    ifs.seekg(0, std::ios::beg);
                    std::vector<uint8_t> bytes(static_cast<size_t>(size));
                    if (ifs.read(reinterpret_cast<char *>(bytes.data()), size))
                    {
                        std::lock_guard<std::mutex> lock(m_RasterMutex);
                        m_ResolvedFilepath = resolvedPath;
                        m_FontFileBytes = std::move(bytes);
                    }
                }
            }
            else
            {
                std::lock_guard<std::mutex> lock(m_RasterMutex);
                m_ResolvedFilepath = resolvedPath;
            }
        }
        msdfgen::FontHandle *font = msdfgen::loadFont(ft, filepathStr.c_str());
        if (!font)
        {
            LOG_ERROR("[Font] Failed to load \"{}\"", filepathStr);
            msdfgen::deinitializeFreetype(ft);
            m_Loading.store(false, std::memory_order_release);
            return;
        }

        struct CharsetRange
        {
            uint32_t begin;
            uint32_t end;
        };

        static const CharsetRange charsetRanges[] = { {0x0020, 0x00FF} };

        msdf_atlas::Charset charset;
        for (CharsetRange range : charsetRanges)
        {
            for (uint32_t c = range.begin; c <= range.end; ++c)
                charset.add(c);
        }

        const double fontScale = 1.0;

        m_Glyphs.clear();
        m_FontGeometry = msdf_atlas::FontGeometry(&m_Glyphs);
        const int glyphsCount = m_FontGeometry.loadCharset(font, fontScale, charset);
        LOG_INFO("[Font] Loaded {} glyphs from font (out of {})", glyphsCount, charset.size());

        double emSize = 56.0;
        msdf_atlas::TightAtlasPacker packer;
        packer.setPixelRange(6.0);
        packer.setMiterLimit(1.0);
        packer.setPadding(2);
        packer.setScale(emSize);

        const int remaining = packer.pack(m_Glyphs.data(), static_cast<int>(m_Glyphs.size()));
        LOG_ASSERT(remaining == 0, "");

        int width, height;
        packer.getDimensions(width, height);
        emSize = packer.getScale();

        // Get thread count
        const auto THREAD_COUNT = std::max(std::thread::hardware_concurrency() / 2u, 1u);

        uint64_t coloringSeed = static_cast<uint64_t>(std::hash<std::string>{}(filepathStr));
        if (coloringSeed == 0)
        {
            coloringSeed = static_cast<uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
        }
        bool expensiveColoring = true;

        {
            Timer timer;
            msdf_atlas::Workload([&glyphs = m_Glyphs, &coloringSeed, expensiveColoring](int i, int threadNo) -> bool
            {
                const uint64_t glyphSeed = expensiveColoring
                    ? (LCG_MULTIPLIER * (coloringSeed ^ i) + LCG_INCREMENT) * !!coloringSeed
                    : coloringSeed;

                glyphs[i].edgeColoring(msdfgen::edgeColoringInkTrap, DEFAULT_ANGLE_THRESHOLD, glyphSeed);

                return true;
            }, static_cast<int>(m_Glyphs.size())).finish(THREAD_COUNT);

            LOG_WARN("[Font] Edge coloring takes {}s to be done.", timer.Elapsed());
        }

        CreateAndCacheAtlas<float, float, 3, msdf_atlas::msdfGenerator>(m_Glyphs, width, height, this);

        msdfgen::destroyFont(font);
        msdfgen::deinitializeFreetype(ft);
    }
}
