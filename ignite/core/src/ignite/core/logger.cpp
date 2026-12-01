// Copyright (c) 2026 Evangelion Manuhutu

#include "logger.hpp"

#include <memory>
#include <spdlog/sinks/base_sink.h>
#if defined(IGN_PLATFORM_ANDROID) || defined(__ANDROID__)
    #include <spdlog/sinks/android_sink.h>
#endif
#include <mutex>
#include <vector>

namespace ignite
{
    static LogCallbackFn s_LogCallback = nullptr;

    class ImGuiConsoleSink : public spdlog::sinks::base_sink<std::mutex>
    {
    public:
        void sink_it_(const spdlog::details::log_msg& msg) override
        {
            spdlog::memory_buf_t formatted;
            spdlog::sinks::base_sink<std::mutex>::formatter_->format(msg, formatted);
            m_Messages.push_back({ msg.level, fmt::to_string(formatted) });

            if (s_LogCallback)
            {
                std::string rawMsg(msg.payload.data(), msg.payload.size());
                s_LogCallback(static_cast<int>(msg.level), rawMsg.c_str());
            }
        }

        void flush_() override {}

        std::vector<LogMessage> m_Messages;
    };
}

struct LoggerImpl
{
    std::shared_ptr<spdlog::logger> logger;
    std::shared_ptr<spdlog::sinks::stdout_color_sink_mt> stdoutSink;
    std::shared_ptr<ignite::ImGuiConsoleSink> imguiSink;
#if defined(IGN_PLATFORM_ANDROID) || defined(__ANDROID__)
    std::shared_ptr<spdlog::sinks::android_sink_mt> androidSink;
#endif
};

static LoggerImpl *impl = nullptr;

namespace ignite
{
    void Logger::Init()
    {
        impl = new LoggerImpl();

        spdlog::init_thread_pool(8192, 1);
        impl->stdoutSink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
        impl->stdoutSink->set_pattern("%^[%T] %n: %v%$");

        impl->imguiSink = std::make_shared<ImGuiConsoleSink>();
        impl->imguiSink->set_pattern("[%T] %n: %v"); // Without color codes

        std::vector<spdlog::sink_ptr> sinks { impl->stdoutSink, impl->imguiSink };

#if defined(IGN_PLATFORM_ANDROID) || defined(__ANDROID__)
        impl->androidSink = std::make_shared<spdlog::sinks::android_sink_mt>("Ignite");
        impl->androidSink->set_pattern("%v");
        sinks.push_back(impl->androidSink);
#endif

        impl->logger = std::make_shared<spdlog::logger>(
            "[IGNITE]",
            sinks.begin(), sinks.end()
        );

        impl->logger->set_level(spdlog::level::trace);
    }

    void Logger::Shutdown()
    {
        if (impl)
        {
            impl->stdoutSink->flush();
            impl->imguiSink->flush();
#if defined(IGN_PLATFORM_ANDROID) || defined(__ANDROID__)
            if (impl->androidSink)
                impl->androidSink->flush();
#endif
            impl->logger->flush();
            delete impl;
        }
    }

    spdlog::logger *Logger::GetLogger()
    {
        return impl ? impl->logger.get() : nullptr;
    }

    const std::vector<LogMessage>& Logger::GetLogs()
    {
        return impl->imguiSink->m_Messages;
    }

    void Logger::ClearLogs()
    {
        impl->imguiSink->m_Messages.clear();
    }

    void Logger::SetLogCallback(LogCallbackFn callback)
    {
        s_LogCallback = callback;
    }
}
