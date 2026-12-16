// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_FRAME_HPP
#define IGN_CORE_RUST_FRAME_HPP

#include "ignite/core/rust/ffi/frame.hpp"

namespace ignite::rust
{
    class Frame
    {
    public:
        static IgniteResult Begin(float delta_time) { return ::Ignite_Rust_Engine_Begin_Frame(delta_time); }
        static IgniteResult End() { return ::Ignite_Rust_Engine_End_Frame(); }
        static uint64_t GetCount() { return ::Ignite_Rust_Get_Frame_Count(); }
        static double GetTotalTime() { return ::Ignite_Rust_Get_Total_Time(); }
        static float GetDeltaTime() { return ::Ignite_Rust_Get_Delta_Time(); }
        static bool IsInFrame() { return ::Ignite_Rust_Is_In_Frame(); }
        static size_t GetPendingDeferredCount() { return ::Ignite_Rust_Get_Pending_Deferred_Count(); }
    };
}

#endif // IGN_CORE_RUST_FRAME_HPP
