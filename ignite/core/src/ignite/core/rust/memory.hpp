// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_MEMORY_HPP
#define IGN_CORE_RUST_MEMORY_HPP

#include "ignite/core/rust/ffi/memory.hpp"

namespace ignite::rust
{
    class Memory
    {
    public:
        static IgniteResult AllocBuffer(size_t size, uint8_t fill_byte, uint64_t *out_handle, const uint8_t **out_ptr)
        {
            return ::Ignite_Rust_Test_Alloc_Buffer(size, fill_byte, out_handle, out_ptr);
        }

        static IgniteResult FreeBuffer(uint64_t handle) { return ::Ignite_Rust_Test_Free_Buffer(handle); }
    };
}

#endif // IGN_CORE_RUST_MEMORY_HPP
