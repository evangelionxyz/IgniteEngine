// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite/graphics/ui/widget_canvas.hpp"
#include "ignite/graphics/ui/widget_renderer.hpp"
#include "ignite/graphics/ui/game_ui_system.hpp"
#include "ignite/graphics/ui/rmlui_nri_backend.hpp"
#include "ignite/graphics/ui/rmlui_preview_session.hpp"
#include "ignite/core/vfs/vfs.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Dictionary.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Types.h>

#include "shared_test_project.hpp"
#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>

using namespace ignite;

class WidgetSystemTest : public ::testing::Test
{
protected:
    std::filesystem::path m_TempDir;

    void SetUp() override
    {
        m_TempDir = ignite::test::SharedTestProjectManager::GetSubdir(
            ignite::test::GameplayAndInputTestTag::Name, "WidgetSystemTest", false);
    }
};

TEST_F(WidgetSystemTest, RmlUi_WidgetCanvasSerializationRoundtrip)
{
    std::filesystem::path filepath = m_TempDir / "widget_full_test.wdgt";

    Ref<WidgetCanvas> canvasSrc = CreateRef<WidgetCanvas>();
    canvasSrc->SetName("MainMenu");
    canvasSrc->SetEnabled(true);
    canvasSrc->SetBlocksWidgetsBelow(true);
    canvasSrc->SetScaleMode(WidgetScaleMode::ScaleDpWithViewport);
    canvasSrc->SetReferenceResolution({ 2560, 1440 });
    canvasSrc->SetMatchWidthOrHeight(0.35f);
    canvasSrc->SetMinUiScale(0.75f);
    canvasSrc->SetMaxUiScale(1.8f);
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
    EXPECT_FLOAT_EQ(canvasDst->GetMatchWidthOrHeight(), 0.35f);
    EXPECT_FLOAT_EQ(canvasDst->GetMinUiScale(), 0.75f);
    EXPECT_FLOAT_EQ(canvasDst->GetMaxUiScale(), 1.8f);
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

    const std::filesystem::path uiDir = m_TempDir / "rml_dom_test";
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

TEST_F(WidgetSystemTest, RmlUi_NativeDpRatioScalingMath)
{
    const float dockedSmall = WidgetRenderer::ComputeEffectiveDpRatio(
        WidgetScaleMode::ScaleToReferenceResolution, 1000, 540, 1920, 1080, 1.0f, 0.5f, 0.85f, 2.0f);
    EXPECT_FLOAT_EQ(dockedSmall, 0.85f);

    const float hd1080 = WidgetRenderer::ComputeEffectiveDpRatio(
        WidgetScaleMode::ScaleToReferenceResolution, 1920, 1080, 1920, 1080, 1.0f, 0.5f, 0.85f, 2.0f);
    EXPECT_FLOAT_EQ(hd1080, 1.0f);

    const float uhd4kHiDpi = WidgetRenderer::ComputeEffectiveDpRatio(
        WidgetScaleMode::ScaleToReferenceResolution, 3840, 2160, 1920, 1080, 2.0f, 0.5f, 0.85f, 2.0f);
    EXPECT_FLOAT_EQ(uhd4kHiDpi, 2.0f);

    const float constantPx = WidgetRenderer::ComputeEffectiveDpRatio(
        WidgetScaleMode::ConstantPixelSize, 1000, 540, 1920, 1080, 1.5f, 0.5f, 0.85f, 2.0f);
    EXPECT_FLOAT_EQ(constantPx, 1.5f);

    const std::string converted = WidgetRenderer::ConvertCssPxToDp(
        "/* 16px */ .b { padding: 8px 12px; border: 1px solid #fff; font-size: 14px; }", true);
    EXPECT_NE(converted.find("/* 16px */"), std::string::npos);
    EXPECT_NE(converted.find("padding: 8dp 12dp;"), std::string::npos);
    EXPECT_NE(converted.find("border: 1px solid #fff;"), std::string::npos);
    EXPECT_NE(converted.find("font-size: 14dp;"), std::string::npos);
}

TEST_F(WidgetSystemTest, RmlUi_InteractiveHitTestAndPointerEventsNone)
{
    ASSERT_TRUE(GameUISystem::IsRmlInitialized());

    Ref<WidgetCanvas> canvas = CreateRef<WidgetCanvas>();
    canvas->SetScaleMode(WidgetScaleMode::ConstantPixelSize);
    canvas->SetRmlSource(
        "<rml><body>"
        "<div id=\"overlay\" style=\"position:absolute;left:0;top:0;width:800dp;height:600dp;pointer-events:none;\">"
        "<button id=\"btn\" style=\"position:absolute;left:20dp;top:20dp;width:120dp;height:40dp;pointer-events:auto;\">Go</button>"
        "</div></body></rml>");

    Ref<WidgetRenderer> renderer = WidgetRenderer::Create(800, 600);
    renderer->SetActiveWidget(canvas);
    renderer->SetPrimaryGameContext(true);
    renderer->Update(1.0f / 60.0f);

    EXPECT_TRUE(GameUISystem::IsMouseOverUI(50.0f, 35.0f));
    EXPECT_FALSE(GameUISystem::IsMouseOverUI(400.0f, 300.0f));
    EXPECT_TRUE(GameUISystem::ProcessViewportMouseButton(0, true, 50.0f, 35.0f));
    GameUISystem::ProcessViewportMouseButton(0, false, 50.0f, 35.0f);
    EXPECT_FALSE(GameUISystem::ProcessViewportMouseButton(0, true, 400.0f, 300.0f));
}

TEST_F(WidgetSystemTest, RmlUi_DiagnosticsRingBufferAndPreviewSession)
{
    ASSERT_TRUE(GameUISystem::IsRmlInitialized());
    RmlUiSystemInterface::ClearDiagnostics();

    RmlUiPreviewSession session;
    session.ApplySettingsJson(R"({"width":800,"height":600,"dpiScale":1.0,"scaleMode":0})");
    session.SetSources(
        "<!DOCTYPE html><html><head><link rel=\"stylesheet\" href=\"stale.rcss\"/></head>"
        "<body><div id=\"card\"><button id=\"play\">Play</button></div></body></html>",
        "#card { position: absolute; left: 10dp; top: 10dp; width: 200dp; height: 80dp; unknown-prop: 123xyz; }"
        "#play { width: 120dp; height: 36dp; }",
        "",
        "preview.html");

    const std::string domJson = session.GetDomTreeJson();
    EXPECT_NE(domJson.find("card"), std::string::npos);
    EXPECT_NE(domJson.find("play"), std::string::npos);

    const std::string picked = session.PickElementJson(40.0f, 25.0f);
    EXPECT_NE(picked.find("\"found\":true"), std::string::npos);
    EXPECT_NE(picked.find("\"play\""), std::string::npos);

    const std::string diagJson = session.GetDiagnosticsJson();
    EXPECT_NE(diagJson, "[]");
}

TEST_F(WidgetSystemTest, RmlUi_DataModelBindingAndKeyboardNavigation)
{
    ASSERT_TRUE(GameUISystem::IsRmlInitialized());
    GameUISystem::ClearAllDataModels();

    Ref<WidgetCanvas> canvas = CreateRef<WidgetCanvas>();
    canvas->SetScaleMode(WidgetScaleMode::ConstantPixelSize);
    canvas->SetRmlSource(
        "<rml><head></head><body>"
        "<div id=\"hud\" data-model=\"hud\">"
        "<span id=\"score\">{{score}}</span>"
        "<button id=\"act\" data-event-click=\"fire('boom')\">Fire</button>"
        "<div id=\"items\"><span data-for=\"it : items\">{{it}}</span></div>"
        "</div></body></rml>");

    Ref<WidgetRenderer> renderer = WidgetRenderer::Create(800, 600);
    renderer->SetActiveWidget(canvas);
    renderer->SetPrimaryGameContext(true);

    ASSERT_TRUE(GameUISystem::CreateDataModel("hud"));
    GameUISystem::SetDataModelInt("hud", "score", 42);
    GameUISystem::SetDataModelStringList("hud", "items", { "Alpha", "Beta" });

    std::string firedArg;
    GameUISystem::SetDataModelEventCallback("hud", "fire", [&](const std::vector<std::string> &args) {
        if (!args.empty())
            firedArg = args[0];
    });

    renderer->Update(1.0f / 60.0f);
    Rml::Element *scoreEl = canvas->FindRmlElementById("score");
    ASSERT_NE(scoreEl, nullptr);
    EXPECT_EQ(scoreEl->GetInnerRML(), "42");

    GameUISystem::SetDataModelInt("hud", "score", 99);
    renderer->Update(1.0f / 60.0f);
    EXPECT_EQ(scoreEl->GetInnerRML(), "99");

    const glm::vec2 btnPos = canvas->GetRmlElementPosition("act");
    const glm::vec2 btnSz = canvas->GetRmlElementSize("act");
    GameUISystem::ProcessViewportMouseButton(0, true, btnPos.x + btnSz.x * 0.5f, btnPos.y + btnSz.y * 0.5f);
    GameUISystem::ProcessViewportMouseButton(0, false, btnPos.x + btnSz.x * 0.5f, btnPos.y + btnSz.y * 0.5f);
    EXPECT_EQ(firedArg, "boom");

    GameUISystem::ProcessKeyEvent(SDLK_TAB, true, 0);
    GameUISystem::ProcessKeyEvent(SDLK_TAB, false, 0);
    GameUISystem::ClearAllDataModels();
}

TEST_F(WidgetSystemTest, RmlUi_SanitizeDocumentUrlPreventsMalformedWindowsProtocol)
{
    const std::filesystem::path starterHud = ignite::test::StarterProjectDir("Hello") / "Assets" / "UI" / "TacticalGymHUD.rml";
    const std::string badWinPath = starterHud.generic_string() + R"(\..\TacticalGymHUD.rml)";
    const std::string sanitized = RmlUiFileInterface::SanitizeDocumentUrl(badWinPath);
    EXPECT_EQ(sanitized.find('\\'), std::string::npos);
    const bool isSafe = sanitized.rfind("file:///", 0) == 0 ||
        !(sanitized.size() >= 2 && std::isalpha(static_cast<unsigned char>(sanitized[0])) && sanitized[1] == ':');
    EXPECT_TRUE(isSafe) << "Sanitized URL still has bare Windows drive prefix: " << sanitized;

    const std::string fileUrl = "file:///" + starterHud.generic_string();
    const std::filesystem::path resolved = RmlUiFileInterface::ResolvePath(fileUrl);
    EXPECT_EQ(resolved.generic_string().find("file://"), std::string::npos);
}
