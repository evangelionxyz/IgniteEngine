// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_FFI_FRAME_HPP
#define IGN_CORE_RUST_FFI_FRAME_HPP

#include "ignite/core/result.hpp"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

IgniteResult Ignite_Rust_Engine_Begin_Frame(float delta_time);
IgniteResult Ignite_Rust_Engine_End_Frame(void);
uint64_t Ignite_Rust_Get_Frame_Count(void);
double Ignite_Rust_Get_Total_Time(void);
float Ignite_Rust_Get_Delta_Time(void);
bool Ignite_Rust_Is_In_Frame(void);
size_t Ignite_Rust_Get_Pending_Deferred_Count(void);

#ifdef __cplusplus
}
#endif

#endif // IGN_CORE_RUST_FFI_FRAME_HPP
