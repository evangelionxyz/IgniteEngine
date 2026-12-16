// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RESULT_HPP
#define IGN_CORE_RESULT_HPP

#include <string>
#include <cstring>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum IgniteResult
{
    IgniteResult_Ok = 0,
    IgniteResult_ErrNullPointer = 1,
    IgniteResult_ErrInvalidHandle = 2,
    IgniteResult_ErrInvalidParam = 3,
    IgniteResult_ErrNotFound = 4,
    IgniteResult_ErrAlreadyExists = 5,
    IgniteResult_ErrOperationFailed = 6,
    IgniteResult_ErrNotInitialized = 7,
    IgniteResult_ErrUnknown = 99,
} IgniteResult;


#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace ignite
{
    enum class Result
    {
        Ok = 0,
        ErrNullPointer,
        ErrInvalidHandle,
        ErrInvalidParam,
        ErrNotFound,
        ErrAlreadyExists,
        ErrOperationFailed,
        ErrNotInitialized,

        ErrUnknown = 99,
    };
}

namespace ignite::rust
{
    class Result
    {
    public:
        static std::string GetLastError();
        static const char *ToString(IgniteResult result);
        static std::string GetResultString(ignite::Result result);
    };

    inline std::string GetLastError()
    {
        return Result::GetLastError();
    }

    inline std::string GetResultString(ignite::Result result)
    {
        return Result::GetResultString(result);
    }
}
#endif

#ifdef __cplusplus
#include "ignite/core/rust/result.hpp"
#endif

#endif // IGN_CORE_RESULT_HPP
