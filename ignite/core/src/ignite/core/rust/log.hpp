// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_LOG_HPP
#define IGN_CORE_RUST_LOG_HPP

#include "ignite/core/rust/ffi/log.hpp"

namespace ignite::rust
{
    class Log
    {
    public:
        static IgniteResult RegisterCallback(::LogCallbackFn callback) { return ::Ignite_Rust_Log_Register_Callback(callback); }
        static IgniteResult UnregisterCallback() { return ::Ignite_Rust_Log_Unregister_Callback(); }
        static IgniteResult Write(IgniteLogLevel level, const char *message) { return ::Ignite_Rust_Log(level, message); }
    };
}

#endif // IGN_CORE_RUST_LOG_HPP
