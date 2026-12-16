// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_CORE_UTILS_HPP
#define IGN_CORE_RUST_CORE_UTILS_HPP

#include "ignite/core/rust/ffi/core_utils.hpp"

namespace ignite::rust
{
    class String
    {
    public:
        static bool EndsWith(const char *str, const char *ending) { return ::Ignite_Rust_String_Ends_With(str, ending); }
        static size_t ToLower(const char *str, char *out_buf, size_t max_len) { return ::Ignite_Rust_String_To_Lower(str, out_buf, max_len); }
        static size_t Trim(const char *str, char *out_buf, size_t max_len) { return ::Ignite_Rust_String_Trim(str, out_buf, max_len); }
    };

    class Hash
    {
    public:
        static uint64_t Combine(uint64_t seed, uint64_t hash_val) { return ::Ignite_Rust_Hash_Combine(seed, hash_val); }
        static uint64_t String(const char *str) { return ::Ignite_Rust_Hash_String(str); }
    };

    class Timer
    {
    public:
        static uint64_t Create() { return ::Ignite_Rust_Timer_Create(); }
        static bool Reset(uint64_t timer_id) { return ::Ignite_Rust_Timer_Reset(timer_id); }
        static float ElapsedSeconds(uint64_t timer_id) { return ::Ignite_Rust_Timer_Elapsed_Seconds(timer_id); }
        static bool Destroy(uint64_t timer_id) { return ::Ignite_Rust_Timer_Destroy(timer_id); }
    };

    class Signal
    {
    public:
        static IgniteResult Publish(const char *name, const uint8_t *payload, size_t payload_len)
        {
            return ::Ignite_Rust_Signal_Publish(name, payload, payload_len);
        }
    };
}

#endif // IGN_CORE_RUST_CORE_UTILS_HPP
