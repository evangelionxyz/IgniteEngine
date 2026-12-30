// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/graphics/ui/game_ui_system.hpp"
#include "ignite/graphics/ui/rmlui_preview_session.hpp"
#include "ignite/graphics/ui/widget_canvas.hpp"
#include "ignite/graphics/ui/widget_renderer.hpp"

#include <nlohmann/json.hpp>

namespace
{
    using namespace ignite;

    class M3RmlUiFixture : public ::testing::Test
    {
    protected:
        Ref<WidgetRenderer> m_Renderer;
        Ref<WidgetCanvas> m_Canvas;

        void SetUp() override
        {
            if (!GameUISystem::IsRmlInitialized())
                GameUISystem().Init();
            ASSERT_TRUE(GameUISystem::IsRmlInitialized());

            m_Canvas = CreateRef<WidgetCanvas>();
            m_Canvas->SetName("M3TestCanvas");
            m_Renderer = WidgetRenderer::Create(1280, 720);
            ASSERT_NE(m_Renderer, nullptr);
            m_Renderer->SetPrimaryGameContext(true);
            m_Renderer->SetActiveWidget(m_Canvas);
        }

        void LoadMemoryDoc(const std::string &rml, const std::string &virtualPath)
        {
            m_Canvas->SetRmlDocumentPath(virtualPath);
            m_Canvas->SetRmlSource(rml);
            m_Canvas->SetRmlStyleSheet("");
            m_Canvas->MarkRmlDirty();
            m_Renderer->Update(0.0f);
        }

        void TearDown() override
        {
            m_Renderer.reset();
            m_Canvas.reset();
            GameUISystem::ClearLastTriggeredSfx();
        }
    };

    TEST_F(M3RmlUiFixture, M3RmlUiSpatialNavTests_DirectionalConeMovesFocusAndPublishesRect)
    {
        const std::string docSrc = R"(<rml><head><style>
            body { font-family: "Geist"; }
            button { display:block; position:absolute; width:120dp; height:40dp; }
        </style></head><body>
            <button id="b1" style="left:100dp;top:100dp;">Top</button>
            <button id="b2" style="left:100dp;top:220dp;">Bottom</button>
            <button id="b3" style="left:320dp;top:100dp;">Right</button>
        </body></rml>)";

        LoadMemoryDoc(docSrc, "spatial_nav.rml");
        ASSERT_TRUE(GameUISystem::FocusElement("b1"));
        m_Renderer->Update(0.0f);

        // Down -> b2
        EXPECT_TRUE(GameUISystem::ProcessGamepadNav(1));
        EXPECT_EQ(GameUISystem::GetFocusedElementId(), "b2");

        // Up -> b1
        EXPECT_TRUE(GameUISystem::ProcessGamepadNav(0));
        EXPECT_EQ(GameUISystem::GetFocusedElementId(), "b1");

        // Right -> b3
        EXPECT_TRUE(GameUISystem::ProcessGamepadNav(3));
        EXPECT_EQ(GameUISystem::GetFocusedElementId(), "b3");

        bool focusVis = false;
        EXPECT_TRUE(GameUISystem::GetDataModelBool("ui", "focus_visible", focusVis));
        EXPECT_TRUE(focusVis);
    }

    TEST_F(M3RmlUiFixture, M3RmlUiDataModelAndSfxTests_SfxAttributesAndManagedEventQueue)
    {
        const std::string docSrc = R"(<rml><head><style>
            body { font-family: "Geist"; }
        </style></head><body data-sfx-back="Assets/Audio/back.ixcue">
            <button id="ok" style="position:absolute;left:20dp;top:20dp;width:120dp;height:40dp;"
                    data-sfx-hover="Assets/Audio/hover.ixcue"
                    data-sfx-click="Assets/Audio/click.ixcue">OK</button>
        </body></rml>)";

        LoadMemoryDoc(docSrc, "sfx_test.rml");
        GameUISystem::ClearLastTriggeredSfx();
        ASSERT_TRUE(GameUISystem::FocusElement("ok"));
        EXPECT_EQ(GameUISystem::GetLastTriggeredSfx(), "Assets/Audio/hover.ixcue");

        ASSERT_TRUE(GameUISystem::ClickElement("ok"));
        EXPECT_EQ(GameUISystem::GetLastTriggeredSfx(), "Assets/Audio/click.ixcue");

        // Element helper APIs
        EXPECT_TRUE(GameUISystem::SetElementText("ok", "Confirm"));
        EXPECT_TRUE(GameUISystem::SetElementClass("ok", "active", true));
        EXPECT_TRUE(GameUISystem::HasElementClass("ok", "active"));
        EXPECT_TRUE(GameUISystem::SetElementAttribute("ok", "data-state", "ready"));
        EXPECT_EQ(GameUISystem::GetElementAttribute("ok", "data-state"), "ready");
        EXPECT_TRUE(GameUISystem::SetElementStyle("ok", "opacity", "0.5"));

        // DataModel CRUD
        EXPECT_TRUE(GameUISystem::CreateDataModel("m3_hud"));
        GameUISystem::SetDataModelFloat("m3_hud", "hp", 75.5);
        double hp = 0.0;
        EXPECT_TRUE(GameUISystem::GetDataModelFloat("m3_hud", "hp", hp));
        EXPECT_NEAR(hp, 75.5, 1e-4);
        GameUISystem::BindManagedDataModelEvent("m3_hud", "on_ping");
        GameUISystem::RemoveDataModel("m3_hud");
    }

    TEST(M3RmlUiStudioMockTests, ExtractsMustacheAndDataValueBindingsAndAppliesMockValues)
    {
        if (!GameUISystem::IsRmlInitialized())
            GameUISystem().Init();

        RmlUiPreviewSession session;
        const std::string rml = R"(<rml><head><style>body { font-family: "Geist"; }</style></head><body data-model="hud">
            <div>{{hp_text}}</div>
            <input data-value="player.volume" />
            <div>{{hp_text}}</div>
        </body></rml>)";
        session.SetSources(rml, "", "", "mock_test.rml");

        const auto arr = nlohmann::json::parse(session.GetMockBindingsJson());
        ASSERT_TRUE(arr.is_array());
        ASSERT_EQ(arr.size(), 2u);
        EXPECT_EQ(arr[0]["model"], "hud");
        EXPECT_EQ(arr[0]["key"], "hp_text");
        EXPECT_EQ(arr[1]["model"], "player");
        EXPECT_EQ(arr[1]["key"], "volume");

        session.SetMockValueJson(R"({"model":"player","key":"volume","type":"float","value":0.65})");
        const auto updated = nlohmann::json::parse(session.GetMockBindingsJson());
        EXPECT_EQ(updated[1]["kind"], "float");
        EXPECT_NEAR(updated[1]["value"].get<double>(), 0.65, 1e-4);
    }
}
