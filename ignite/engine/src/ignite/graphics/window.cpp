// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "window.hpp"
#include "stb_image.h"
#include "ignite/core/logger.hpp"

#include "ignite/core/input/app_event.hpp"
#include "ignite/core/input/event.hpp"
#include "ignite/core/input/key_event.hpp"
#include "ignite/core/input/mouse_event.hpp"
#include "ignite/core/input/joystick_event.hpp"

#include <SDL3/SDL_video.h>

#ifdef PLATFORM_WINDOWS
    #include <dwmapi.h>
    #include <ShellScalingApi.h>
    #include <commctrl.h>
    #pragma comment(lib, "Dwmapi.lib") // Link to DWM API
    #pragma comment(lib, "shcore.lib")
    #pragma comment(lib, "comctl32.lib")
#endif

#include <ignite/core/input/joystick_codes.hpp>

namespace ignite
{
    static const struct
    {
        nri::Format format;
        uint32_t redBits;
        uint32_t greenBits;
        uint32_t blueBits;
        uint32_t alphaBits;
        uint32_t depthBits;
        uint32_t stencilBits;
    } formatInfo[] =
    {
        { nri::Format::UNKNOWN,                0,  0,  0,  0,  0,  0, },
        { nri::Format::R8_UINT,                8,  0,  0,  0,  0,  0, },
        { nri::Format::RG8_UINT,               8,  8,  0,  0,  0,  0, },
        { nri::Format::RG8_UNORM,              8,  8,  0,  0,  0,  0, },
        { nri::Format::R16_UINT,              16,  0,  0,  0,  0,  0, },
        { nri::Format::R16_UNORM,             16,  0,  0,  0,  0,  0, },
        { nri::Format::R16_SFLOAT,            16,  0,  0,  0,  0,  0, },
        { nri::Format::RGBA8_UNORM,            8,  8,  8,  8,  0,  0, },
        { nri::Format::RGBA8_SNORM,            8,  8,  8,  8,  0,  0, },
        { nri::Format::BGRA8_UNORM,            8,  8,  8,  8,  0,  0, },
        { nri::Format::RGBA8_SRGB,             8,  8,  8,  8,  0,  0, },
        { nri::Format::BGRA8_SRGB,             8,  8,  8,  8,  0,  0, },
        { nri::Format::R10_G10_B10_A2_UNORM,  10, 10, 10,  2,  0,  0, },
        { nri::Format::R11_G11_B10_UFLOAT,    11, 11, 10,  0,  0,  0, },
        { nri::Format::RG16_UINT,             16, 16,  0,  0,  0,  0, },
        { nri::Format::RG16_SFLOAT,           16, 16,  0,  0,  0,  0, },
        { nri::Format::R32_UINT,              32,  0,  0,  0,  0,  0, },
        { nri::Format::R32_SFLOAT,            32,  0,  0,  0,  0,  0, },
        { nri::Format::RGBA16_SFLOAT,         16, 16, 16, 16,  0,  0, },
        { nri::Format::RGBA16_UNORM,          16, 16, 16, 16,  0,  0, },
        { nri::Format::RGBA16_SNORM,          16, 16, 16, 16,  0,  0, },
        { nri::Format::RG32_UINT,             32, 32,  0,  0,  0,  0, },
        { nri::Format::RG32_SFLOAT,           32, 32,  0,  0,  0,  0, },
        { nri::Format::RGB32_UINT,            32, 32, 32,  0,  0,  0, },
        { nri::Format::RGB32_SFLOAT,          32, 32, 32,  0,  0,  0, },
        { nri::Format::RGBA32_UINT,           32, 32, 32, 32,  0,  0, },
        { nri::Format::RGBA32_SFLOAT,         32, 32, 32, 32,  0,  0, }
    };

#ifdef PLATFORM_WINDOWS
    static LRESULT CALLBACK ExternalViewportSubclassProc(
        HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
        UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
    {
        switch (msg)
        {
        case WM_LBUTTONDOWN:
            ::SetFocus(hwnd);
            break;
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
            ::SetFocus(hwnd);
            ::SetCapture(hwnd);
            break;
        case WM_RBUTTONUP:
        case WM_MBUTTONUP:
            if ((GetKeyState(VK_RBUTTON) >= 0) && (GetKeyState(VK_MBUTTON) >= 0) && (GetKeyState(VK_LBUTTON) >= 0))
            {
                ::ReleaseCapture();
            }
            break;
        case WM_KILLFOCUS:
            ::ReleaseCapture();
            break;
        case WM_MOUSEACTIVATE:
            return MA_ACTIVATE;
        case WM_GETDLGCODE:
            return DLGC_WANTALLKEYS;
        }
        return DefSubclassProc(hwnd, msg, wParam, lParam);
    }
#endif

    Window::Window(const char *windowTitle, const DeviceParameters &params, nri::GraphicsAPI graphicsApi)
        : m_WindowTitle(windowTitle)
    {
        m_DeviceManager = DeviceManager::Create(this, params, graphicsApi);

        DeviceParameters& deviceParams = m_DeviceManager->GetDeviceParameters();

        // Create device instance
        bool result = m_DeviceManager->CreateInstance(params);
        LOG_ASSERT(result, "Failed to create Instance");

        m_DeviceManager->SetHeadLessDevice(params.headlessDevice);

        if (params.headlessDevice)
        {
            m_Window = nullptr;
            result = m_DeviceManager->CreateDevice();
            LOG_ASSERT(result, "Failed to create Device Instance\n");
            return;
        }

        result = false;
        for (const auto& info : formatInfo)
        {
            if (info.format == deviceParams.swapChainFormat)
            {
                result = true;
                break;
            }
        }
        LOG_ASSERT(result, "SDL3 format not found\n");

        if (params.nativeWindowHandle)
        {
            SDL_PropertiesID props = SDL_CreateProperties();
            SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, windowTitle);
            SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, params.windowWidth);
            SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, params.windowHeight);
            if (graphicsApi == nri::GraphicsAPI::VK)
            {
                SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_VULKAN_BOOLEAN, true);
            }
#ifdef PLATFORM_WINDOWS
            SDL_SetPointerProperty(props, SDL_PROP_WINDOW_CREATE_WIN32_HWND_POINTER, params.nativeWindowHandle);
#endif
            m_Window = SDL_CreateWindowWithProperties(props);
            SDL_DestroyProperties(props);
            LOG_ASSERT(m_Window, "Failed to create SDL3 window from native handle\n");
            m_IsExternalWindow = true;

#ifdef PLATFORM_WINDOWS
            SetWindowSubclass((HWND)params.nativeWindowHandle, ExternalViewportSubclassProc, 1, 0);
#endif

            int width, height;
            SDL_GetWindowSize(m_Window, &width, &height);
            deviceParams.backBufferWidth = width > 0 ? width : params.windowWidth;
            deviceParams.backBufferHeight = height > 0 ? height : params.windowHeight;
        }
        else
        {
#ifdef IGN_PLATFORM_ANDROID
            SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
            SDL_WindowFlags windowFlags = SDL_WINDOW_FULLSCREEN;
#else
            SDL_WindowFlags windowFlags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN;
#endif
            if (graphicsApi == nri::GraphicsAPI::VK)
            {
                windowFlags |= SDL_WINDOW_VULKAN;
            }

            m_Window = SDL_CreateWindow(windowTitle, params.windowWidth, params.windowHeight, windowFlags);
            LOG_ASSERT(m_Window, "Failed to create SDL3 window\n");

#ifndef IGN_PLATFORM_ANDROID
            if (params.startMaximized)
            {
                SDL_MaximizeWindow(m_Window);
            }

            if (params.startFullscreen)
            {
                SDL_SetWindowFullscreen(m_Window, SDL_WINDOW_FULLSCREEN);
            }
            else
#endif
            {
                int width = 0, height = 0;
                SDL_GetWindowSizeInPixels(m_Window, &width, &height);
                if (width <= 0 || height <= 0)
                {
                    SDL_GetWindowSize(m_Window, &width, &height);
                }
                if (width > 0 && height > 0)
                {
                    deviceParams.backBufferWidth = static_cast<uint32_t>(width);
                    deviceParams.backBufferHeight = static_cast<uint32_t>(height);
                }
            }

#ifndef IGN_PLATFORM_ANDROID
            SDL_SetWindowPosition(m_Window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
#endif

#if PLATFORM_WINDOWS
            HWND hwnd = GetNativeWindow();
            BOOL useDarkMode = TRUE;
            DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &useDarkMode, sizeof(useDarkMode));

            // 7160E8 visual studio purple
            COLORREF rgbRed = 0x00E86071;
            DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &rgbRed, sizeof(rgbRed));

            // DWM_WINDOW_CORNER_PREFERENCE cornerPreference = DWMWCP_ROUNDSMALL;
            // DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPreference, sizeof(cornerPreference));
#endif
        }

        result = m_DeviceManager->CreateDevice();
        LOG_ASSERT(result, "Failed to create Device Instance\n");

        result = m_DeviceManager->CreateSwapChain();
        LOG_ASSERT(result, "Failed to create Swap Chain\n");

        m_DeviceManager->CreateBackBuffers();

        if (params.enablePerMonitorDPI)
        {
#ifdef PLATFORM_WINDOWS
            HWND hwnd = GetNativeWindow();
            HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            uint32_t dpiX, dpiY;
            GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
            m_DeviceManager->SetDPISacaleFactors(dpiX / 96.f, dpiY / 96.f);
#else
#endif
        }

        JoystickManager::Init(this);
    }

    void Window::PollEvents(const SDL_Event &event)
    {
        if (m_DeviceManager->GetDeviceParameters().headlessDevice)
            return;

        DeviceParameters &deviceParams = m_DeviceManager->GetDeviceParameters();
        const SDL_WindowID mainWindowId = m_Window ? SDL_GetWindowID(m_Window) : 0;

        auto getWindowSource = [mainWindowId, this](SDL_WindowID wid) -> std::pair<bool, EventSource> {
            if (mainWindowId != 0 && wid == mainWindowId)
                return { true, EventSource::Viewport };
            if (wid == 0 || m_WatchedWindowIDs.count(wid) > 0)
                return { true, EventSource::Editor };
            return { false, EventSource::Viewport };
        };

        auto dispatch = [this](Event &e, EventSource source)
        {
            e.SetSource(source);
            if (m_Callback)
            {
                m_Callback(e);
            }
        };

        switch (event.type)
        {
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            {
                auto [allowed, source] = getWindowSource(event.window.windowID);
                if (event.window.windowID == mainWindowId)
                {
                    m_Looping = false;
                }
                WindowCloseEvent e;
                dispatch(e, source);
                break;
            }
            case SDL_EVENT_QUIT:
            {
                m_Looping = false;
                break;
            }
            case SDL_EVENT_WINDOW_RESIZED:
            {
                auto [allowed, source] = getWindowSource(event.window.windowID);
                if (!allowed)
                    break;

                WindowResizeEvent e(event.window.data1, event.window.data2);
                dispatch(e, source);

                if (event.window.windowID == mainWindowId)
                {
                    if (event.window.data1 == 0 || event.window.data2 == 0)
                    {
                        m_IsVisible = false;
                        break;
                    }

                    SDL_WindowFlags flags = SDL_GetWindowFlags(m_Window);
                    // m_DeviceManager->m_WindowIsInFocus = (flags & SDL_WINDOW_INPUT_FOCUS) == 0;
                    m_IsVisible = true;

                    deviceParams.windowWidth = event.window.data1;
                    deviceParams.windowHeight = event.window.data2;
                }
                break;
            }
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            {
                if (event.window.windowID != mainWindowId)
                    break;

                FramebufferResizeEvent e(event.window.data1, event.window.data2);
                dispatch(e, EventSource::Viewport);

                // window is not minimized, and the size has changed
                if (event.window.data1 > 0 && event.window.data2 > 0)
                {
                    if (deviceParams.backBufferWidth != (uint32_t)event.window.data1 ||
                        deviceParams.backBufferHeight != (uint32_t)event.window.data2)
                    {
                        deviceParams.backBufferWidth = event.window.data1;
                        deviceParams.backBufferHeight = event.window.data2;

                        m_DeviceManager->ResizeSwapChain();
                        m_DeviceManager->CreateBackBuffers();
                    }
                }
                break;
            }
            case SDL_EVENT_WINDOW_MAXIMIZED:
            {
                auto [allowed, source] = getWindowSource(event.window.windowID);
                if (!allowed)
                    break;

                WindowMaximizedEvent e(true);
                dispatch(e, source);
                break;
            }
            case SDL_EVENT_WINDOW_MINIMIZED:
            {
                auto [allowed, source] = getWindowSource(event.window.windowID);
                if (!allowed)
                    break;

                WindowMinimizedEvent e(true);
                dispatch(e, source);
                break;
            }
            case SDL_EVENT_WINDOW_RESTORED:
            {
                auto [allowed, source] = getWindowSource(event.window.windowID);
                if (!allowed)
                    break;

                WindowMinimizedEvent event(false);
                dispatch(event, source);
                break;
            }
            case SDL_EVENT_WINDOW_DESTROYED:
            {
                auto [allowed, source] = getWindowSource(event.window.windowID);
                if (!allowed)
                    break;

                WindowCloseEvent e;
                dispatch(e, source);
                break;
            }
            case SDL_EVENT_JOYSTICK_ADDED:
            {
                SDL_JoystickID jID = event.jdevice.which;
                JoystickManager::ConnectJoystick(jID);
                break;
            }
            case SDL_EVENT_JOYSTICK_REMOVED:
            {
                SDL_JoystickID jID = event.jdevice.which;
                JoystickManager::DisconnectJoystick(jID);
                break;
            }
            case SDL_EVENT_TEXT_INPUT:
            {
                auto [allowed, source] = getWindowSource(event.text.windowID);
                if (!allowed)
                    break;

                /*KeyTypedEvent e(std::string(event.text.text));
                dispatch(e, source);*/
                break;
            }
            case SDL_EVENT_KEY_DOWN:
            {
                auto [allowed, source] = getWindowSource(event.key.windowID);
                if (!allowed)
                    break;

                if (event.key.repeat)
                {
                    KeyPressedEvent e(event.key.key, 1);
                    dispatch(e, source);
                }
                else
                {
                    KeyPressedEvent e(event.key.key, 0);
                    dispatch(e, source);
                }
                break;
            }
            case SDL_EVENT_KEY_UP:
            {
                auto [allowed, source] = getWindowSource(event.key.windowID);
                if (!allowed)
                    break;

                KeyReleasedEvent e(event.key.key);
                dispatch(e, source);
                break;
            }
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            {
                auto [allowed, source] = getWindowSource(event.button.windowID);
                if (!allowed)
                    break;

                MouseButtonPressedEvent e(event.button.button);
                dispatch(e, source);
                break;
            }
            case SDL_EVENT_MOUSE_BUTTON_UP:
            {
                auto [allowed, source] = getWindowSource(event.button.windowID);
                if (!allowed)
                    break;

                MouseButtonReleasedEvent e(event.button.button);
                dispatch(e, source);
                break;
            }
            case SDL_EVENT_MOUSE_WHEEL:
            {
                auto [allowed, source] = getWindowSource(event.wheel.windowID);
                if (!allowed)
                    break;

                MouseScrolledEvent e(event.wheel.x, event.wheel.y);
                dispatch(e, source);
                break;
            }
            case SDL_EVENT_MOUSE_MOTION:
            {
                auto [allowed, source] = getWindowSource(event.motion.windowID);
                if (!allowed)
                    break;

                MouseMovedEvent e((int)event.motion.x, (int)event.motion.y);
                dispatch(e, source);
                break;
            }
            case SDL_EVENT_DROP_FILE:
            {
                // TODO: implement multiple file drop
                auto [allowed, source] = getWindowSource(event.drop.windowID);
                if (!allowed)
                    break;
#if 0
                std::vector<ignite::Path> filepaths(event.drop.reserved);

                LOG_INFO("Paths: ");
                for (uint32_t i = 0; i < static_cast<uint32_t>(filepaths.size()); i++)
                {
                    filepaths[i] = ignite::Path(std::string(event.drop.data));
                    LOG_INFO(" {}", filepaths[i].generic_string().c_str());
                }

                WindowDropEvent e(std::move(filepaths));
                dispatch(e, source);
#endif
                break;
            }
            case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
            {
                if (deviceParams.enablePerMonitorDPI)
                {
                    WindowDPIScaleChangedEvent e(static_cast<float>(event.display.data1), static_cast<float>(event.display.data2));
                    dispatch(e, EventSource::Viewport);
#ifdef _WIN32
                    HWND hwnd = GetNativeWindow();
                    HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                    uint32_t dpiX, dpiY;
                    GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
                    m_DeviceManager->SetDPISacaleFactors(dpiX / 96.f, dpiY / 96.f);
#else
#endif
                }
                break;
            }
        }

        for (const Ref<Joystick>& j : JoystickManager::GetConnectedJoystick())
        {
            j->Update();
        }
    }

    void Window::Destroy()
    {
#ifdef PLATFORM_WINDOWS
        if (m_IsExternalWindow)
        {
            HWND hwnd = GetNativeWindow();
            if (hwnd)
            {
                RemoveWindowSubclass(hwnd, ExternalViewportSubclassProc, 1);
            }
        }
#endif
        if (m_Window)
        {
            SDL_DestroyWindow(m_Window);
            m_Window = nullptr;
        }

        if (!m_IsExternalWindow)
        {
            SDL_Quit();
        }
    }

    void Window::SetTitle(const std::string &title) const
    {
        if (m_Window)
            SDL_SetWindowTitle(m_Window, title.c_str());
    }

    void Window::SetIcon(const std::string &filepath)
    {
        if (!m_Window)
            return;
        int width, height, channels;
        if (uint8_t *pixels = stbi_load(filepath.c_str(), &width, &height, &channels, 4))
        {
            SDL_Surface *icon = SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, pixels, width * 4);
            SDL_SetWindowIcon(m_Window, icon);
        }
        else
        {
            LOG_ERROR("Window icon file not found: {}", filepath);
        }
    }

    void Window::Minimize() const
    {
        if (m_Window)
            SDL_MinimizeWindow(m_Window);
    }

    void Window::Maximize() const
    {
        if (m_Window)
            SDL_MaximizeWindow(m_Window);
    }

    void Window::Restore() const
    {
        if (m_Window)
            SDL_RestoreWindow(m_Window);
    }

    void Window::Shutdown()
    {
        m_Looping = false;
    }

    void Window::Show()
    {
        if (!m_Window)
            return;
#ifndef IGN_PLATFORM_ANDROID
        if (!m_IsExternalWindow && !m_DeviceManager->GetDeviceParameters().startMaximized)
        {
            int width = 0, height = 0;
            SDL_GetWindowSize(m_Window, &width, &height);

            SDL_Rect rect{};
            const SDL_DisplayID primaryDisplay = SDL_GetPrimaryDisplay();
            if (primaryDisplay != 0 && SDL_GetDisplayBounds(primaryDisplay, &rect))
            {
                SDL_SetWindowPosition(m_Window, rect.x + rect.w / 2 - width / 2, rect.y + rect.h / 2 - height / 2);
            }
        }
#endif

        m_IsVisible = true;
        if (!m_IsExternalWindow)
        {
            SDL_ShowWindow(m_Window);
        }
    }

    void Window::Hide()
    {
        if (m_Window)
        {
            m_IsVisible = false;
            SDL_HideWindow(m_Window);
        }
    }

    glm::ivec2 Window::GetPosition()
    {
        if (!m_Window)
            return { 0, 0 };
        int x, y;
        SDL_GetWindowPosition(m_Window, &x, &y);
        return { x, y };
    }

    glm::ivec2 Window::GetFramebufferSize()
    {
        const auto &deviceParams = m_DeviceManager->GetDeviceParameters();
        return { deviceParams.backBufferWidth, deviceParams.backBufferHeight };
    }

    glm::ivec2 Window::GetSize()
    {
        if (!m_Window)
            return { 0, 0 };
        int width, height;
        SDL_GetWindowSize(m_Window, &width, &height);
        return { width, height };
    }

#ifdef PLATFORM_WINDOWS
    HWND Window::GetNativeWindow() const
    {
        if (m_DeviceManager && m_DeviceManager->GetDeviceParameters().nativeWindowHandle)
        {
            return (HWND)m_DeviceManager->GetDeviceParameters().nativeWindowHandle;
        }

        if (!m_Window)
            return nullptr;

        // Retrieve HWND
        SDL_PropertiesID props = SDL_GetWindowProperties(m_Window);
        HWND hwnd = (HWND)SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
        return hwnd;
    }
#else
    void *Window::GetNativeWindow() const
    {
        if (m_DeviceManager && m_DeviceManager->GetDeviceParameters().nativeWindowHandle)
        {
            return m_DeviceManager->GetDeviceParameters().nativeWindowHandle;
        }

        if (!m_Window)
            return nullptr;

        SDL_PropertiesID props = SDL_GetWindowProperties(m_Window);
#ifdef IGN_PLATFORM_ANDROID
        return SDL_GetPointerProperty(props, SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, nullptr);
#else
        void *x11_window = (void *)(uintptr_t)SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
        if (x11_window)
            return x11_window;

        return SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr);
#endif
    }
#endif

    void Window::SetEventCallback(const std::function<void(Event &)> &callback)
    {
        m_Callback = callback;
    }
}
