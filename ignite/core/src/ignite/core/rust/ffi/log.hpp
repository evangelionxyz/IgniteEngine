// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_FFI_LOG_HPP
#define IGN_CORE_RUST_FFI_LOG_HPP

#include "ignite/core/log.hpp"

#ifdef __cplusplus
extern "C" {
#endif

IgniteResult Ignite_Rust_Log_Register_Callback(LogCallbackFn callback);
IgniteResult Ignite_Rust_Log_Unregister_Callback(void);
IgniteResult Ignite_Rust_Log(IgniteLogLevel level, const char *message);

#ifdef __cplusplus
}
#endif

#endif // IGN_CORE_RUST_FFI_LOG_HPP
