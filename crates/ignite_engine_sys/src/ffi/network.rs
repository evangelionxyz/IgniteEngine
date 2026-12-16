// Copyright (c) 2026 Evangelion Manuhutu

use std::ffi::c_char;

unsafe extern "C" {
    /// Returns network statistics as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Network_GetStatsJson() -> *const c_char;

    /// Returns network chat data as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Network_GetChatJson() -> *const c_char;

    /// Connects the network client to the supplied host and port.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Network_Connect(host: *const c_char, port: u16) -> bool;

    /// Disconnects the network client.
    pub fn Ignite_Network_Disconnect();

    /// Starts a network server on the supplied port.
    pub fn Ignite_Network_StartServer(port: u16) -> bool;

    /// Stops the network server.
    pub fn Ignite_Network_StopServer();

    /// Sends a chat message through the network client.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Network_SendChat(message: *const c_char) -> bool;

    /// Configures simulated network latency, packet loss, and jitter.
    pub fn Ignite_Network_SetSimulation(
        latency_ms: f32,
        packet_loss_pct: f32,
        jitter_ms: f32,
    ) -> bool;
}
