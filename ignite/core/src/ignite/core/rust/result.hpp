// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_RESULT_HPP
#define IGN_CORE_RUST_RESULT_HPP

#include "ignite/core/result.hpp"
#include "ignite/core/rust/ffi/result.hpp"

namespace ignite::rust
{
    inline std::string Result::GetLastError()
    {
        char buffer[1024] = {};
        const size_t size = ::Ignite_Rust_Get_Last_Error(buffer, sizeof(buffer));
        return std::string(buffer, size);
    }

    inline const char *Result::ToString(IgniteResult result)
    {
        return ::Ignite_Rust_Result_To_String(result);
    }

    inline std::string Result::GetResultString(ignite::Result result)
    {
        const char *str = ToString(static_cast<IgniteResult>(result));
        return str ? std::string(str) : "Unknown";
    }
}

#endif // IGN_CORE_RUST_RESULT_HPP
