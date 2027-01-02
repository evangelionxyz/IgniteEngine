// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_ASSET_JSON_EXPORTER_HPP
#define IGN_ASSET_JSON_EXPORTER_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/asset_header.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <string>

namespace ignite
{
    // Deterministic, sorted-key canonical JSON exporter for IgniteEngine assets.
    // Suitable for version-control diffs across both IGNA binary and plain JSON assets.
    class IGN_API AssetJsonExporter
    {
    public:
        static bool ExportToJson(
            const std::filesystem::path &assetPath,
            std::string &outJson,
            std::string *outError = nullptr);

        static bool ExportToJsonFile(
            const std::filesystem::path &assetPath,
            const std::filesystem::path &outJsonPath,
            std::string *outError = nullptr);

        static nlohmann::json HeaderToJson(const IgniteAssetHeader &hdr);
    };
}

#endif // IGN_ASSET_JSON_EXPORTER_HPP
