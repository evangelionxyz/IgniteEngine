// Copyright (c) 2026 Evangelion Manuhutu

#ifndef IGN_FONT_HPP
#define IGN_FONT_HPP

#include "ignite/asset/asset.hpp"
#include "ignite/core/types.hpp"
#include "ignite/core/buffer.hpp"

#include "texture.hpp"

#include <atomic>
#include <filesystem>
#include <mutex>
#include <unordered_map>
#include <vector>

#include <msdf-atlas-gen.h>
#include <glm/glm.hpp>

namespace ignite
{
    struct RasterGlyphMetrics
    {
        glm::vec2 uvMin = glm::vec2(0.0f);
        glm::vec2 uvMax = glm::vec2(0.0f);
        int32_t bearingX = 0; // FT_GlyphSlot->bitmap_left (px)
        int32_t bearingY = 0; // FT_GlyphSlot->bitmap_top  (px)
        int32_t width = 0;    // bitmap.width (px)
        int32_t height = 0;   // bitmap.rows  (px)
        float advanceX = 0.0f; // integer-rounded pixel advance
    };

    struct RasterFontAtlas
    {
        uint32_t pixelSize = 0;
        uint32_t atlasWidth = 0;
        uint32_t atlasHeight = 0;
        float ascender = 0.0f;
        float descender = 0.0f;
        float lineHeight = 0.0f;
        uint64_t lastUsedFrame = 0;
        Ref<Texture> atlasTexture; // R8_UNORM, mipLevels=1, samplerLinearFiltering=false
        std::unordered_map<uint32_t, RasterGlyphMetrics> glyphs;
        std::unordered_map<uint64_t, float> kerningPairs; // key: (uint64_t(left) << 32) | right
    };

    class IGN_API Font : public Asset
    {
    public:
        Font();
        Font(const std::filesystem::path &filepath);
        virtual ~Font() override;

        static Ref<Font> Create(const std::filesystem::path &filepath, bool async = true);

        const Ref<Texture> GetAtlasTexture() const
        {
            std::lock_guard<std::mutex> lock(m_AtlasMutex);
            return m_AtlasTexture;
        }

        const std::vector<msdf_atlas::GlyphGeometry> &GetGlyphs() { return m_Glyphs; }
        const msdf_atlas::FontGeometry &GetGeometry() { return m_FontGeometry; }

        bool IsLoading() const { return m_Loading.load(std::memory_order_acquire); }
        void SetLoadingFlag(bool loading) { m_Loading.store(loading, std::memory_order_release); }
        void SetAtlasTexture(const Ref<Texture> &atlas)
        {
            std::lock_guard<std::mutex> lock(m_AtlasMutex);
            m_AtlasTexture = atlas;
        }

        const RasterFontAtlas *GetOrCreateRasterAtlas(uint32_t pixelSize, nri::CommandBuffer *cmd = nullptr, uint64_t frameIndex = 0);
        glm::vec2 MeasureString2D(const std::string &str, float physicalPxSize, float kerning = 0.0f, float lineSpacing = 0.0f, nri::CommandBuffer *cmd = nullptr);
        bool HasFontData() const;

        glm::vec2 MeasureString(const std::string &str, float kerning = 0.0f, float linespacing = 0.0f) const;

        static AssetType GetStaticType() { return AssetType::Font; }
        AssetType GetAssetType() override { return GetStaticType(); }

    private:
        void LoadGlyphs(const std::filesystem::path &filepath);

		std::vector<msdf_atlas::GlyphGeometry> m_Glyphs;
		msdf_atlas::FontGeometry m_FontGeometry;

        Ref<Texture> m_AtlasTexture;
        mutable std::mutex m_AtlasMutex;
        std::atomic<bool> m_Loading{ false };

        std::filesystem::path m_ResolvedFilepath;
        std::vector<uint8_t> m_FontFileBytes;
        mutable std::mutex m_RasterMutex;
        std::unordered_map<uint32_t, Scope<RasterFontAtlas>> m_RasterAtlases;
    };

}

#endif
