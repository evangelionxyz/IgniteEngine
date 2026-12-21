// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite/graphics/ui/widget_canvas.hpp"
#include "ignite/graphics/ui/widget_renderer.hpp"
#include "ignite/graphics/ui/game_ui_system.hpp"
#include "ignite/graphics/ui/rmlui_nri_backend.hpp"
#include "ignite/core/vfs/vfs.hpp"

#include <RmlUi/Core/Dictionary.h>
#include <RmlUi/Core/Types.h>

#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>

using namespace ignite;

class WidgetSystemTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        std::filesystem::create_directories("test-resources/temp");
    }
};

TEST_F(WidgetSystemTest, RmlUi_WidgetCanvasSerializationRoundtrip)
{
    std::filesystem::path filepath = "test-resources/temp/widget_full_test.wdgt";

    Ref<WidgetCanvas> canvasSrc = CreateRef<WidgetCanvas>();
    canvasSrc->SetName("MainMenu");
    canvasSrc->SetEnabled(true);
    canvasSrc->SetBlocksWidgetsBelow(true);
    canvasSrc->SetScaleMode(WidgetScaleMode::ScaleDpWithViewport);
    canvasSrc->SetReferenceResolution({ 2560, 1440 });
    canvasSrc->SetRmlDocumentPath("Assets/UI/menu.rml");
    canvasSrc->SetRmlSource("<rml><body><div id=\"root\"><button id=\"play_btn\">Play</button></div></body></rml>");
    canvasSrc->SetRmlStyleSheet("#play_btn { width: 200dp; height: 48dp; }");
    canvasSrc->GetChildWidgets().push_back({ AssetHandle(123456ULL), true, false });

    ASSERT_TRUE(canvasSrc->Serialize(filepath));

    Ref<WidgetCanvas> canvasDst = WidgetCanvas::Deserialize(filepath);
    ASSERT_NE(canvasDst, nullptr);
    EXPECT_EQ(canvasDst->GetName(), "MainMenu");
    EXPECT_TRUE(canvasDst->IsEnabled());
    EXPECT_TRUE(canvasDst->BlocksWidgetsBelow());
    EXPECT_EQ(canvasDst->GetScaleMode(), WidgetScaleMode::ScaleDpWithViewport);
    EXPECT_EQ(canvasDst->GetReferenceResolution(), glm::uvec2(2560, 1440));
    EXPECT_EQ(canvasDst->GetRmlDocumentPath(), "Assets/UI/menu.rml");
    EXPECT_EQ(canvasDst->GetRmlSource(), canvasSrc->GetRmlSource());
    EXPECT_EQ(canvasDst->GetRmlStyleSheet(), canvasSrc->GetRmlStyleSheet());
    ASSERT_EQ(canvasDst->GetChildWidgets().size(), 1u);
    EXPECT_EQ(static_cast<uint64_t>(canvasDst->GetChildWidgets()[0].handle), 123456ULL);
    EXPECT_TRUE(canvasDst->HasRmlElementId("play_btn"));
}

TEST_F(WidgetSystemTest, RmlUi_LayoutBlockSpacingAndDomEvents)
{
    ASSERT_TRUE(GameUISystem::IsRmlInitialized());

    const std::filesystem::path uiDir = std::filesystem::absolute("test-resources/temp/rml_dom_test");
    std::error_code ec;
    std::filesystem::remove_all(uiDir, ec);
    std::filesystem::create_directories(uiDir, ec);

    {
        std::ofstream rcss(uiDir / "theme.rcss");
        rcss << "body { margin: 0dp; width: 800dp; height: 600dp; }\n"
             << "#FirstBlock { height: 40dp; margin-bottom: 12dp; }\n"
             << "#SecondBlock { height: 30dp; }\n"
             << "#ActionBtn { display: block; width: 200dp; height: 44dp; }\n";
    }
    {
        std::ofstream rml(uiDir / "test_doc.rml");
        rml << "<rml>\n<head>\n<link type=\"text/rcss\" href=\"theme.rcss\" />\n</head>\n<body>\n"
            << "<div id=\"FirstBlock\">First</div>\n"
            << "<div id=\"SecondBlock\">Second</div>\n"
            << "<button id=\"ActionBtn\">Click Me</button>\n"
            << "</body>\n</rml>\n";
    }

    Ref<WidgetCanvas> canvas = CreateRef<WidgetCanvas>();
    canvas->SetRmlDocumentPath((uiDir / "test_doc.rml").string());
    canvas->SetScaleMode(WidgetScaleMode::ConstantPixelSize);

    Ref<WidgetRenderer> renderer = WidgetRenderer::Create(800, 600);
    ASSERT_NE(renderer, nullptr);
    renderer->SetActiveWidget(canvas);
    renderer->SetPrimaryGameContext(true);
    renderer->Update(1.0f / 60.0f);

    ASSERT_NE(canvas->GetAttachedRmlDocument(), nullptr);
    EXPECT_TRUE(canvas->HasRmlElementId("ActionBtn"));

    const glm::vec2 firstPos = canvas->GetRmlElementPosition("FirstBlock");
    const glm::vec2 firstSize = canvas->GetRmlElementSize("FirstBlock");
    const glm::vec2 secondPos = canvas->GetRmlElementPosition("SecondBlock");
    EXPECT_GE(secondPos.y, firstPos.y + firstSize.y + 10.0f);

    canvas->SetRmlElementText("SecondBlock", "Updated Text");
    EXPECT_EQ(canvas->GetRmlElementText("SecondBlock"), "Updated Text");

    canvas->SetRmlElementVisible("FirstBlock", false);
    EXPECT_FALSE(canvas->GetRmlElementVisible("FirstBlock"));
    canvas->SetRmlElementVisible("FirstBlock", true);
    EXPECT_TRUE(canvas->GetRmlElementVisible("FirstBlock"));

    bool clicked = false;
    bool hovered = false;
    bool pressed = false;
    bool released = false;
    canvas->SetRmlEventCallback("ActionBtn", WidgetDomEventType::HoverEnter, [&]() { hovered = true; });
    canvas->SetRmlEventCallback("ActionBtn", WidgetDomEventType::Pressed, [&]() { pressed = true; });
    canvas->SetRmlEventCallback("ActionBtn", WidgetDomEventType::Released, [&]() { released = true; });
    canvas->SetRmlEventCallback("ActionBtn", WidgetDomEventType::Click, [&]() { clicked = true; });

    const glm::vec2 btnPos = canvas->GetRmlElementPosition("ActionBtn");
    const glm::vec2 btnSize = canvas->GetRmlElementSize("ActionBtn");
    const float hitX = btnPos.x + btnSize.x * 0.5f;
    const float hitY = btnPos.y + btnSize.y * 0.5f;

    GameUISystem::ProcessViewportMouseMove(hitX, hitY, true);
    GameUISystem::ProcessViewportMouseButton(0, true);
    GameUISystem::ProcessViewportMouseButton(0, false);

    EXPECT_TRUE(hovered);
    EXPECT_TRUE(pressed);
    EXPECT_TRUE(released);
    EXPECT_TRUE(clicked);

    renderer.reset();
    std::filesystem::remove_all(uiDir, ec);
}

TEST_F(WidgetSystemTest, RmlUi_InlineDocumentAndAttributeRoundtrip)
{
    ASSERT_TRUE(GameUISystem::IsRmlInitialized());

    Ref<WidgetCanvas> canvas = CreateRef<WidgetCanvas>();
    canvas->SetScaleMode(WidgetScaleMode::ConstantPixelSize);
    canvas->SetRmlSource("<rml><body><div id=\"icon\" src=\"\"></div></body></rml>");
    canvas->SetRmlStyleSheet("body { display: block; width: 640dp; height: 480dp; } #icon { display: block; width: 64dp; height: 64dp; }");

    Ref<WidgetRenderer> renderer = WidgetRenderer::Create(640, 480);
    ASSERT_NE(renderer, nullptr);
    renderer->SetActiveWidget(canvas);
    renderer->Update(1.0f / 60.0f);

    ASSERT_NE(canvas->GetAttachedRmlDocument(), nullptr);
    canvas->SetRmlElementAttribute("icon", "src", "Assets/Textures/crosshair.png");
    renderer->Update(1.0f / 60.0f);
    EXPECT_EQ(canvas->GetRmlElementAttribute("icon", "src"), "Assets/Textures/crosshair.png");
    EXPECT_FLOAT_EQ(canvas->GetRmlElementSize("icon").x, 64.0f);
    EXPECT_FLOAT_EQ(canvas->GetRmlElementSize("icon").y, 64.0f);
}

TEST_F(WidgetSystemTest, RmlUi_RenderInterfaceFiltersAndShaders)
{
    RmlUiRenderInterface ri;

    const char *kFilterNames[] = {
        "opacity", "blur", "drop-shadow", "brightness", "contrast",
        "invert", "grayscale", "sepia", "hue-rotate", "saturate"
    };
    for (const char *name : kFilterNames)
    {
        Rml::Dictionary params;
        params["value"] = 0.5f;
        params["sigma"] = 4.0f;
        params["color"] = Rml::Colourb(0, 0, 0, 128);
        params["offset"] = Rml::Vector2f(2.0f, 4.0f);
        Rml::CompiledFilterHandle h = ri.CompileFilter(name, params);
        EXPECT_NE(h, 0u) << "Failed filter: " << name;
        ri.ReleaseFilter(h);
    }

    const char *kGradNames[] = { "linear-gradient", "radial-gradient", "conic-gradient" };
    for (const char *name : kGradNames)
    {
        Rml::Dictionary params;
        params["repeating"] = false;
        params["p0"] = Rml::Vector2f(0.0f, 0.0f);
        params["p1"] = Rml::Vector2f(1.0f, 1.0f);
        params["center"] = Rml::Vector2f(0.5f, 0.5f);
        params["radius"] = Rml::Vector2f(0.5f, 0.5f);
        Rml::CompiledShaderHandle h = ri.CompileShader(name, params);
        EXPECT_NE(h, 0u) << "Failed shader: " << name;
        ri.ReleaseShader(h);
    }

    Rml::Dictionary creationParams;
    creationParams["value"] = Rml::String("creation");
    creationParams["dimensions"] = Rml::Vector2f(256.0f, 256.0f);
    Rml::CompiledShaderHandle creationHandle = ri.CompileShader("shader", creationParams);
    EXPECT_NE(creationHandle, 0u);
    ri.ReleaseShader(creationHandle);
}

TEST(RmlUiBackend, GameUISystemShutdownClearsSystemInterface)
{
    GameUISystem ui;
    if (!GameUISystem::IsRmlInitialized())
    {
        ui.Init();
    }
    ASSERT_TRUE(GameUISystem::IsRmlInitialized());
    EXPECT_TRUE(GameUISystem::HasActiveSystemInterface());

    ui.Shutdown();
    EXPECT_FALSE(GameUISystem::IsRmlInitialized());
    EXPECT_FALSE(GameUISystem::HasActiveSystemInterface());

    // Restore RmlUi so later tests in the same process run cleanly.
    ui.Init();
    EXPECT_TRUE(GameUISystem::IsRmlInitialized());
    EXPECT_TRUE(GameUISystem::HasActiveSystemInterface());
}
