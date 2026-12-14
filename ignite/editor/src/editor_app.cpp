//Copyright (c) 2026 Evangelion Manuhutu | IGNITE STUDIO

#include "pch.hpp"

#include <ignite/entry_point.hpp>
#include <ignite/core/application.hpp>
#include "editor_layer.hpp"

class EditorApp final : public ignite::Application
{
public:
    explicit EditorApp(const ignite::ApplicationCreateInfo &createInfo)
        : Application(createInfo)
    {
        if (ImGuiContext *sharedContext = GetImGuiContext())
        {
            ImGui::SetCurrentContext(sharedContext);
        }

        PushLayer(new ignite::EditorLayer("Ignite Editor Layer"));
    }
};

namespace ignite
{
    Application *CreateApplication(const ApplicationCommandLineArgs args)
    {
        ApplicationCreateInfo createInfo{};

        // Engine Versioning
        createInfo.version = version::MakeVersion(0, 1, 0);

        createInfo.cmdLineArgs = args;
        createInfo.name = "Ignite Editor";
        createInfo.width = 1640;
        createInfo.height = 940;
        createInfo.useGui = true;
        createInfo.maximized = true;

        bool hasAgentAutomation = false;
        bool explicitNoMaximize = false;
        for (int i = 1; i < args.count; ++i)
        {
            const std::string_view arg(args[i]);
            if (arg == "--command-script" || arg.rfind("--command-script=", 0) == 0
                || arg == "--watch-command-file" || arg.rfind("--watch-command-file=", 0) == 0)
            {
                hasAgentAutomation = true;
            }
            else if (arg == "--nogui" || arg == "--headless")
            {
                createInfo.useGui = false;
                createInfo.offscreen = true;
            }
            else if (arg == "--offscreen")
            {
                createInfo.offscreen = true;
            }
            else if (arg == "--maximized")
            {
                createInfo.maximized = true;
                explicitNoMaximize = false;
            }
            else if (arg == "--no-maximize")
            {
                createInfo.maximized = false;
                explicitNoMaximize = true;
            }
            else if (arg == "--windowed")
            {
                if (!hasAgentAutomation)
                {
                    createInfo.maximized = false;
                }
            }
        }

        if (hasAgentAutomation && !createInfo.offscreen && !explicitNoMaximize)
        {
            createInfo.maximized = true;
        }

        // vulkan by default
        createInfo.graphicsApi = nri::GraphicsAPI::VK;
        return new EditorApp(createInfo);
    }
}
