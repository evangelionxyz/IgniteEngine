// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_ENTRY_POINT_HPP
#define IGN_ENTRY_POINT_HPP

#include "core/application.hpp"
#include "ignite/core/logger.hpp"

#ifdef IGN_PLATFORM_ANDROID
#include <SDL3/SDL_main.h>
#endif

inline int Main(const int argc, char **argv)
{
    ignite::Logger::Init();
    ignite::Application *app = ignite::CreateApplication({argc, argv});
    if (!app)
    {
        const int exitCode = ignite::Application::GetHeadlessCliExitCode();
        ignite::Logger::Shutdown();
        return exitCode;
    }
    app->Run();
    delete app;
    ignite::Logger::Shutdown();
    return 0;
}

int main(int argc, char **argv)
{
    return Main(argc, argv);
}

#endif
