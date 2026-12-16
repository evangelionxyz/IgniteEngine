// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_FFI_CORE_UTILS_HPP
#define IGN_CORE_RUST_FFI_CORE_UTILS_HPP

#include "ignite/core/result.hpp"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

bool Ignite_Rust_String_Ends_With(const char *str, const char *ending);
size_t Ignite_Rust_String_To_Lower(const char *str, char *out_buf, size_t max_len);
size_t Ignite_Rust_String_Trim(const char *str, char *out_buf, size_t max_len);
uint64_t Ignite_Rust_Hash_Combine(uint64_t seed, uint64_t hash_val);
uint64_t Ignite_Rust_Hash_String(const char *str);
uint64_t Ignite_Rust_Timer_Create(void);
bool Ignite_Rust_Timer_Reset(uint64_t timer_id);
float Ignite_Rust_Timer_Elapsed_Seconds(uint64_t timer_id);
bool Ignite_Rust_Timer_Destroy(uint64_t timer_id);
IgniteResult Ignite_Rust_Signal_Publish(const char *signal_name, const uint8_t *payload_ptr, size_t payload_len);

#ifdef __cplusplus
}
#endif

#endif // IGN_CORE_RUST_FFI_CORE_UTILS_HPP
