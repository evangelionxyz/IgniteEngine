// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_FFI_RESULT_HPP
#define IGN_CORE_RUST_FFI_RESULT_HPP


#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

size_t Ignite_Rust_Get_Last_Error(char *out_buf, size_t max_len);
const char *Ignite_Rust_Result_To_String(IgniteResult result);

#ifdef __cplusplus
}
#endif

#endif // IGN_CORE_RUST_FFI_RESULT_HPP
