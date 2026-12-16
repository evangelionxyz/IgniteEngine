// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_FFI_CORE_HPP
#define IGN_CORE_RUST_FFI_CORE_HPP

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

int32_t Ignite_Rust_Test_Connection(void);
bool Ignite_Rust_Engine_Init(void);
bool Ignite_Rust_Engine_Shutdown(void);
bool Ignite_Rust_Engine_Is_Initialized(void);
uint32_t Ignite_Rust_Engine_Get_Version(void);
uint64_t Ignite_Rust_UUID_New(void);
uint64_t Ignite_Rust_UUID_From_U64(uint64_t value);

#ifdef __cplusplus
}
#endif

#endif // IGN_CORE_RUST_FFI_CORE_HPP
