// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_FFI_MEMORY_HPP
#define IGN_CORE_RUST_FFI_MEMORY_HPP

#include "ignite/core/result.hpp"
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

IgniteResult Ignite_Rust_Test_Alloc_Buffer(size_t size, uint8_t fill_byte, uint64_t *out_handle, const uint8_t **out_ptr);
IgniteResult Ignite_Rust_Test_Free_Buffer(uint64_t handle);

#ifdef __cplusplus
}
#endif

#endif // IGN_CORE_RUST_FFI_MEMORY_HPP
