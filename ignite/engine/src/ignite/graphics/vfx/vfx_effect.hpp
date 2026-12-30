// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_VFX_EFFECT_HPP
#define IGN_VFX_EFFECT_HPP

#include "ignite/asset/asset.hpp"
#include "ignite/core/base.hpp"

#include <glm/glm.hpp>
#include <filesystem>
#include <vector>
#include <cstdint>

namespace ignite
{
    class IGN_API VfxEffect : public Asset
    {
    public:
        VfxEffect() = default;
        ~VfxEffect() override = default;

        AssetType GetAssetType() override { return AssetType::VfxEffect; }

        bool LoadFromFile(const std::filesystem::path &filepath);
        bool Serialize(const std::filesystem::path &filepath) override;

        const std::filesystem::path &GetEffectPath() const { return m_EffectPath; }
        void SetEffectPath(const std::filesystem::path &path) { m_EffectPath = path; }

        float GetMagnification() const { return m_Magnification; }
        void SetMagnification(float mag) { m_Magnification = mag; }

        float GetDefaultSpeed() const { return m_DefaultSpeed; }
        void SetDefaultSpeed(float speed) { m_DefaultSpeed = speed; }

        const glm::vec4 &GetDefaultTint() const { return m_DefaultTint; }
        void SetDefaultTint(const glm::vec4 &tint) { m_DefaultTint = tint; }

        const std::vector<uint8_t> &GetRawBytes() const { return m_RawBytes; }
        uint64_t GetEstimatedCpuBytes() const override { return m_RawBytes.size(); }

        static Ref<VfxEffect> CreateFromFile(const std::filesystem::path &filepath);

    private:
        std::filesystem::path m_EffectPath;
        float m_Magnification = 1.0f;
        float m_DefaultSpeed = 1.0f;
        glm::vec4 m_DefaultTint = glm::vec4(1.0f);
        std::vector<uint8_t> m_RawBytes;
    };
}

#endif
