#![allow(dead_code)]

//! Multiplayer connection, server, and network simulation controls.

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    App, Context, ElementId, Entity, FocusHandle, IntoElement, ParentElement, ScrollHandle, Styled,
    Window, div, prelude::*, px,
};

use crate::engine::EngineBridge;
use crate::ui::controls::{ButtonSize, ButtonVariant, collapsible_card, ui_badge, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::overlay::{EditorViewKind, notify_editor_views};
use crate::ui::scrollbar::{AxisMode, scroll_area};
use crate::ui::text_input::TextInput;
use crate::ui::theme::{
    ACCENT_NETWORK, BORDER_SUBTLE, BTN_BG, BTN_HOVER, FONT_UI, HEADER_BG, PANEL_BG, RADIUS_SM,
    STATUS_INFO, STATUS_SUCCESS, STATUS_WARNING, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c,
    font_sm, font_xs,
};

/// Panel for connecting to a server and configuring multiplayer simulation.
pub struct NetworkPanel {
    engine: Rc<RefCell<EngineBridge>>,
    scroll_handle: ScrollHandle,
    host_input: Option<Entity<TextInput>>,
    port_input: Option<Entity<TextInput>>,
    chat_input: Option<Entity<TextInput>>,
}

impl NetworkPanel {
    /// Creates a network panel backed by the shared engine bridge.
    pub fn new(engine: Rc<RefCell<EngineBridge>>) -> Self {
        Self {
            engine,
            scroll_handle: ScrollHandle::new(),
            host_input: None,
            port_input: None,
            chat_input: None,
        }
    }

    /// Returns focus targets exposed by this panel.
    pub fn focus_handles(&self, cx: &App) -> Vec<FocusHandle> {
        let mut out = Vec::new();
        if let Some(e) = &self.host_input {
            out.push(e.read(cx).focus_handle.clone());
        }
        if let Some(e) = &self.port_input {
            out.push(e.read(cx).focus_handle.clone());
        }
        if let Some(e) = &self.chat_input {
            out.push(e.read(cx).focus_handle.clone());
        }
        out
    }

    fn ensure_inputs(&mut self, cx: &mut Context<Self>) {
        if self.host_input.is_none() {
            self.host_input = Some(cx.new(|cx| {
                TextInput::new("127.0.0.1", cx)
                    .with_value("127.0.0.1")
                    .with_compact(true)
            }));
        }
        if self.port_input.is_none() {
            self.port_input = Some(cx.new(|cx| {
                TextInput::new("8192", cx)
                    .with_value("8192")
                    .with_compact(true)
            }));
        }
        if self.chat_input.is_none() {
            self.chat_input = Some(cx.new(|cx| {
                TextInput::new("Send chat message...", cx)
                    .with_clearable(true)
                    .with_compact(true)
            }));
        }
    }

    /// Renders the network connection, server, and simulation controls.
    pub fn render_panel(
        &mut self,
        _window: &mut Window,
        cx: &mut Context<Self>,
    ) -> impl IntoElement {
        self.ensure_inputs(cx);

        let host_ent = self.host_input.as_ref().unwrap().clone();
        let port_ent = self.port_input.as_ref().unwrap().clone();
        let chat_ent = self.chat_input.as_ref().unwrap().clone();

        let (stats, chat_msgs) = {
            let eng = self.engine.borrow();
            (eng.network_stats_json(), eng.network_chat_json())
        };

        let is_server = stats
            .get("isServer")
            .and_then(|v| v.as_bool())
            .unwrap_or(false);
        let is_conn = stats
            .get("isConnected")
            .and_then(|v| v.as_bool())
            .unwrap_or(false);
        let client_cnt = stats
            .get("clientCount")
            .and_then(|v| v.as_u64())
            .unwrap_or(0);
        let srv_tick = stats
            .get("serverTick")
            .and_then(|v| v.as_u64())
            .unwrap_or(0);
        let rtt = stats.get("rttMs").and_then(|v| v.as_i64()).unwrap_or(0);
        let loss = stats
            .get("packetLossPct")
            .and_then(|v| v.as_f64())
            .unwrap_or(0.0);
        let in_kbps = stats.get("inKbps").and_then(|v| v.as_f64()).unwrap_or(0.0);
        let out_kbps = stats.get("outKbps").and_then(|v| v.as_f64()).unwrap_or(0.0);
        let sim_lag = stats.get("simLagMs").and_then(|v| v.as_i64()).unwrap_or(0) as f32;
        let sim_loss = stats
            .get("simLossPct")
            .and_then(|v| v.as_f64())
            .unwrap_or(0.0) as f32;
        let clients: Vec<String> = stats
            .get("clients")
            .and_then(|v| v.as_array())
            .map(|a| {
                a.iter()
                    .filter_map(|x| x.as_str().map(|s| s.to_string()))
                    .collect()
            })
            .unwrap_or_default();

        let status_label = if is_server {
            "Hosting Server"
        } else if is_conn {
            "Connected"
        } else {
            "Offline"
        };
        let status_col = if is_server || is_conn {
            STATUS_SUCCESS
        } else {
            TEXT_MUTED
        };

        div()
            .id("network-panel")
            .size_full()
            .flex()
            .flex_col()
            .bg(c(PANEL_BG))
            .font_family(FONT_UI)
            .child(
                div()
                    .h(px(30.0))
                    .px_2()
                    .bg(c(HEADER_BG))
                    .border_b_1()
                    .border_color(c(BORDER_SUBTLE))
                    .flex()
                    .items_center()
                    .justify_between()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1p5()
                            .child(lucide_icon(Icon::Radio, 13.0, ACCENT_NETWORK))
                            .child(
                                div()
                                    .text_size(font_sm())
                                    .font_weight(gpui::FontWeight::SEMIBOLD)
                                    .text_color(c(TEXT))
                                    .child("Network"),
                            ),
                    )
                    .child(ui_badge(status_label, Some(status_col))),
            )
            .child(
                scroll_area(
                    "net-scroll",
                    &self.scroll_handle,
                    AxisMode::Both,
                    div()
                        .min_w(px(280.0))
                        .p_2()
                        .flex()
                        .flex_col()
                        .gap_2()
                        .child(div().flex_shrink_0().child(collapsible_card(
                        "net-session",
                        "Session & Transport",
                        Icon::Radio,
                        ACCENT_NETWORK,
                        false,
                        false,
                        |_, _| {},
                        None,
                        div()
                            .flex()
                            .flex_col()
                            .gap_1p5()
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .gap_1p5()
                                    .child(div().flex_1().child(host_ent.clone()))
                                    .child(div().w(px(72.0)).child(port_ent.clone())),
                            )
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .gap_1p5()
                                    .when(!is_server, |this| {
                                        this.child(
                                            ui_button(
                                                "net-host",
                                                "Start Server",
                                                ButtonVariant::Primary,
                                                ButtonSize::Xs,
                                                Some(Icon::Play),
                                            )
                                            .on_click(cx.listener({
                                                let port_input = port_ent.clone();
                                                move |this, _, _, cx| {
                                                    let port = port_input
                                                        .read(cx)
                                                        .value
                                                        .trim()
                                                        .parse()
                                                        .unwrap_or(8192);
                                                    this.engine.borrow().network_start_server(port);
                                                    cx.notify();
                                                }
                                            })),
                                        )
                                    })
                                    .when(is_server, |this| {
                                        this.child(
                                            ui_button(
                                                "net-stop-srv",
                                                "Stop Server",
                                                ButtonVariant::Destructive,
                                                ButtonSize::Xs,
                                                Some(Icon::Square),
                                            )
                                            .on_click(cx.listener(|this, _, _, cx| {
                                                this.engine.borrow().network_stop_server();
                                                cx.notify();
                                            })),
                                        )
                                    })
                                    .when(!is_conn && !is_server, |this| {
                                        let host_input = host_ent.clone();
                                        let port_input = port_ent.clone();
                                        this.child(
                                            ui_button(
                                                "net-conn",
                                                "Connect",
                                                ButtonVariant::Secondary,
                                                ButtonSize::Xs,
                                                Some(Icon::Radio),
                                            )
                                            .on_click(cx.listener(move |this, _, _, cx| {
                                                let host = host_input.read(cx).value.trim().to_string();
                                                let port = port_input
                                                    .read(cx)
                                                    .value
                                                    .trim()
                                                    .parse()
                                                    .unwrap_or(8192);
                                                this.engine.borrow().network_connect(&host, port);
                                                cx.notify();
                                            })),
                                        )
                                    })
                                    .when(is_conn, |this| {
                                        this.child(
                                            ui_button(
                                                "net-disc",
                                                "Disconnect",
                                                ButtonVariant::Secondary,
                                                ButtonSize::Xs,
                                                Some(Icon::X),
                                            )
                                            .on_click(cx.listener(|this, _, _, cx| {
                                                this.engine.borrow().network_disconnect();
                                                cx.notify();
                                            })),
                                        )
                                    }),
                            )
                            .into_any_element(),
                    )))
                    .child(div().flex_shrink_0().child(collapsible_card(
                        "net-stats-card",
                        "Statistics & Emulation",
                        Icon::Activity,
                        STATUS_INFO,
                        false,
                        false,
                        |_, _| {},
                        None,
                        div()
                            .flex()
                            .flex_col()
                            .gap_1()
                            .text_size(font_xs())
                            .child(format!("Tick: {srv_tick}  |  Clients: {client_cnt}  |  RTT: {rtt} ms"))
                            .child(format!("Bandwidth In/Out: {in_kbps:.1} / {out_kbps:.1} KB/s  |  Loss: {loss:.1}%"))
                            .when(!clients.is_empty(), |this| {
                                this.child(
                                    div()
                                        .text_color(c(TEXT_SECONDARY))
                                        .child(format!("Peers: {}", clients.join(", "))),
                                )
                            })
                            .child(
                                div()
                                    .mt_1()
                                    .pt_1()
                                    .border_t_1()
                                    .border_color(c(BORDER_SUBTLE))
                                    .flex()
                                    .items_center()
                                    .justify_between()
                                    .child(div().text_color(c(TEXT_SECONDARY)).child("Sim Latency"))
                                    .child(crate::ui::drag_number::ui_drag_number_with_steppers(
                                        "net-sim-lag",
                                        sim_lag,
                                        25.0,
                                        0.0,
                                        1000.0,
                                        "ms",
                                        Some(56.0),
                                        false,
                                        {
                                            let eng = self.engine.clone();
                                            move |next, cx| {
                                                eng.borrow().network_set_simulation(next, sim_loss, 0.0);
                                                notify_editor_views(EditorViewKind::Workspace, cx);
                                            }
                                        },
                                    )),
                            )
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .justify_between()
                                    .child(div().text_color(c(TEXT_SECONDARY)).child("Sim Packet Loss"))
                                    .child(crate::ui::drag_number::ui_drag_number_with_steppers(
                                        "net-sim-loss",
                                        sim_loss,
                                        2.0,
                                        0.0,
                                        50.0,
                                        "%",
                                        Some(56.0),
                                        false,
                                        {
                                            let eng = self.engine.clone();
                                            move |next, cx| {
                                                eng.borrow().network_set_simulation(sim_lag, next, 0.0);
                                                notify_editor_views(EditorViewKind::Workspace, cx);
                                            }
                                        },
                                    )),
                            )
                            .into_any_element(),
                    )))
                    .child(div().flex_shrink_0().child(collapsible_card(
                        "net-chat-card",
                        "Session Chat",
                        Icon::Terminal,
                        STATUS_WARNING,
                        false,
                        false,
                        |_, _| {},
                        None,
                        div()
                            .flex()
                            .flex_col()
                            .gap_1p5()
                            .child(
                                div()
                                    .h(px(120.0))
                                    .p_1p5()
                                    .rounded(px(RADIUS_SM))
                                    .bg(c(SURFACE))
                                    .border_1()
                                    .border_color(c(BORDER_SUBTLE))
                                    .flex()
                                    .flex_col()
                                    .gap_0p5()
                                    .overflow_hidden()
                                    .when(chat_msgs.is_empty(), |d| {
                                        d.child(div().text_size(font_xs()).text_color(c(TEXT_MUTED)).child("No chat messages yet."))
                                    })
                                    .children(chat_msgs.iter().rev().take(8).rev().enumerate().map(|(i, m)| {
                                        let sender = m.get("senderName").and_then(|v| v.as_str()).unwrap_or("Peer");
                                        let txt = m.get("text").and_then(|v| v.as_str()).unwrap_or("");
                                        div()
                                            .id(ElementId::Name(format!("net-c-{i}").into()))
                                            .text_size(font_xs())
                                            .text_color(c(TEXT_SECONDARY))
                                            .truncate()
                                            .child(format!("[{sender}] {txt}"))
                                    })),
                            )
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .gap_1()
                                    .child(div().flex_1().child(chat_ent.clone()))
                                    .child({
                                        let c_ent = self.chat_input.as_ref().unwrap().clone();
                                        ui_button("net-send", "Send", ButtonVariant::Primary, ButtonSize::Xs, None)
                                            .on_click(cx.listener(move |this, _, _, cx| {
                                                let msg = c_ent.read(cx).value.trim().to_string();
                                                if !msg.is_empty() {
                                                    this.engine.borrow().network_send_chat(&msg);
                                                    c_ent.update(cx, |ti, cx| {
                                                        ti.set_value("");
                                                        cx.notify();
                                                    });
                                                }
                                                cx.notify();
                                            }))
                                    }),
                            )
                            .into_any_element(),
                    ))),
                ),
            )
    }
}

fn sim_btn(
    id: &'static str,
    label: &'static str,
    on_click: impl Fn(&gpui::ClickEvent, &mut Window, &mut App) + 'static,
) -> gpui::Stateful<gpui::Div> {
    div()
        .id(id)
        .w(px(18.0))
        .h(px(18.0))
        .rounded(px(RADIUS_SM))
        .bg(c(BTN_BG))
        .hover(|s| s.bg(c(BTN_HOVER)))
        .flex()
        .items_center()
        .justify_center()
        .text_size(font_xs())
        .text_color(c(TEXT))
        .cursor_pointer()
        .on_click(on_click)
        .child(label)
}

impl gpui::Render for NetworkPanel {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        crate::ui::overlay::register_editor_view(
            crate::ui::overlay::EditorViewKind::Network,
            cx.entity_id(),
        );
        self.render_panel(window, cx)
    }
}
