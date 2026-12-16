// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_CORE_HPP
#define IGN_CORE_RUST_CORE_HPP

#include "ignite/core/rust/ffi/core.hpp"

namespace ignite::rust
{
    class Core
    {
    public:
        static int32_t TestConnection() { return ::Ignite_Rust_Test_Connection(); }
        static bool Init() { return ::Ignite_Rust_Engine_Init(); }
        static bool Shutdown() { return ::Ignite_Rust_Engine_Shutdown(); }
        static bool IsInitialized() { return ::Ignite_Rust_Engine_Is_Initialized(); }
        static uint32_t GetVersion() { return ::Ignite_Rust_Engine_Get_Version(); }
        static uint64_t NewUuid() { return ::Ignite_Rust_UUID_New(); }
        static uint64_t UuidFromU64(uint64_t value) { return ::Ignite_Rust_UUID_From_U64(value); }
    };
}

#endif // IGN_CORE_RUST_CORE_HPP
