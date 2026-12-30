---@meta
-- Ignite Engine Lua API (LuaCATS definitions for lua-language-server).
-- Keep in sync with ignite/engine/src/ignite/scripting/lua/lua.cpp
-- (verified by scripts/gen_lua_stubs.py --check).

---@alias PrimitiveName "Cube"|"Sphere"|"Plane"|"Cylinder"|"Cone"|"Torus"
---@alias ComponentName "Rendering"|"Transform"|"Rigidbody2D"|"Rigidbody"|"Rigidbody3D"|"Sprite2D"|"Circle2D"|"StaticMesh"|"SkeletalMesh"|"AudioSource"|"AudioListener"|"Camera"|"DirectionalLight"|"PointLight"|"SpotLight"|"CharacterController"|"BoxCollider"|"SphereCollider"|"CapsuleCollider"|"BoxCollider2D"|"CircleCollider2D"|"Text"|"Widget"|"NetworkIdentity"|"PhysicsJoint"|"Joint"|"ParticleSystem"|"Particle"|"NavAgent"|"Ragdoll"

---@class Vec2
---@field x number
---@field y number
---@operator add(Vec2): Vec2
---@operator sub(Vec2): Vec2
---@operator mul(number|Vec2): Vec2
---@operator div(number|Vec2): Vec2
---@operator unm: Vec2
local Vec2 = {}
---@return number
function Vec2:length() end
---@return Vec2
function Vec2:normalized() end
---@param other Vec2
---@return number
function Vec2:dot(other) end
---@param other Vec2
---@return number
function Vec2:distance(other) end
---@param other Vec2
---@param t number
---@return Vec2
function Vec2:lerp(other, t) end

---@class Vec3
---@field x number
---@field y number
---@field z number
---@operator add(Vec3): Vec3
---@operator sub(Vec3): Vec3
---@operator mul(number|Vec3): Vec3
---@operator div(number|Vec3): Vec3
---@operator unm: Vec3
local Vec3 = {}
---@return number
function Vec3:length() end
---@return Vec3
function Vec3:normalized() end
---@param other Vec3
---@return number
function Vec3:dot(other) end
---@param other Vec3
---@return Vec3
function Vec3:cross(other) end
---@param other Vec3
---@return number
function Vec3:distance(other) end
---@param other Vec3
---@param t number
---@return Vec3
function Vec3:lerp(other, t) end

---@class Vec4
---@field x number
---@field y number
---@field z number
---@field w number
---@operator add(Vec4): Vec4
---@operator sub(Vec4): Vec4
---@operator mul(number|Vec4): Vec4
---@operator div(number|Vec4): Vec4
---@operator unm: Vec4
local Vec4 = {}
---@return number
function Vec4:length() end
---@return Vec4
function Vec4:normalized() end
---@param other Vec4
---@return number
function Vec4:dot(other) end
---@param other Vec4
---@return number
function Vec4:distance(other) end
---@param other Vec4
---@param t number
---@return Vec4
function Vec4:lerp(other, t) end

---@class Component
---@field [string] any  Component properties are dynamic; see the specific component classes.
local Component = {}

---@class TransformComponent : Component
---@field position Vec3 Local position
---@field rotation Vec3 Local Euler rotation in degrees
---@field scale Vec3
---@field world_position Vec3
---@field world_scale Vec3
---@field forward Vec3
---@field right Vec3
---@field up Vec3
local TransformComponent = {}
---@param delta Vec3
function TransformComponent:translate(delta) end
---@param eulerDegrees Vec3
function TransformComponent:rotate(eulerDegrees) end
---@param target Vec3
function TransformComponent:look_at(target) end

---@class RenderingComponent : Component
---@field visible boolean
local RenderingComponent = {}
---@param visible boolean
function RenderingComponent:set_visible(visible) end

---@class Rigidbody2DComponent : Component
---@field linear_velocity Vec2
---@field angular_velocity number
---@field gravity_scale number
---@field linear_damping number
---@field angular_damping number
---@field fixed_rotation boolean
---@field is_awake boolean
local Rigidbody2DComponent = {}
function Rigidbody2DComponent:apply_force(...) end
function Rigidbody2DComponent:apply_linear_impulse(...) end
function Rigidbody2DComponent:apply_torque(...) end

---@class RigidbodyComponent : Component
---@field linear_velocity Vec3
---@field angular_velocity Vec3
---@field use_gravity boolean
---@field gravity_factor number
---@field friction number
---@field restitution number
---@field mass number
---@field linear_damping number
---@field angular_damping number

---@class SkeletalMeshComponent : Component
---@field animator_handle integer
---@field current_state string
---@field state_elapsed number
---@field state_normalized number
---@field unique_animator boolean
---@field has_root_motion boolean
---@field root_motion_delta Vec3
local SkeletalMeshComponent = {}
---@param name string
---@param value number
function SkeletalMeshComponent:set_float(name, value) end
---@param name string
---@param value boolean
function SkeletalMeshComponent:set_bool(name, value) end
---@param name string
---@param value integer
function SkeletalMeshComponent:set_int(name, value) end
---@param name string
---@param value string
function SkeletalMeshComponent:set_string(name, value) end
---@param name string
---@return number
function SkeletalMeshComponent:get_float(name) end
---@param name string
---@return boolean
function SkeletalMeshComponent:get_bool(name) end
---@param name string
---@return integer
function SkeletalMeshComponent:get_int(name) end
---@param state string
function SkeletalMeshComponent:play_state(state) end

---@class NavAgentComponent : Component
---@field radius number
---@field height number
---@field max_speed number
---@field acceleration number
---@field stopping_distance number
---@field auto_rotate boolean
---@field use_root_motion boolean
---@field angular_speed number
---@field draw_debug boolean
---@field has_target boolean
---@field target_position Vec3
---@field velocity Vec3
---@field desired_velocity Vec3
---@field remaining_distance number
local NavAgentComponent = {}
---@param target Vec3
function NavAgentComponent:set_target(target) end
function NavAgentComponent:clear_target() end

---@class AudioSourceComponent : Component
---@field volume number
---@field pitch number
---@field pan number
---@field loop boolean
---@field play_on_start boolean
---@field is_playing boolean
---@field is_paused boolean
---@field spatial boolean
---@field min_distance number
---@field max_distance number
local AudioSourceComponent = {}
function AudioSourceComponent:play() end
function AudioSourceComponent:stop() end
function AudioSourceComponent:pause() end
function AudioSourceComponent:resume() end

---@class AudioListenerComponent : Component
---@field enabled boolean
---@field primary boolean
---@field doppler_scale number
---@field distance_factor number
---@field rolloff_scale number

---@class CameraComponent : Component
---@field primary boolean
---@field fov number
---@field near_plane number
---@field far_plane number
---@field near_clip number
---@field far_clip number
---@field ortho_size number
---@field projection_type "perspective"|"orthographic"

---@class LightComponent : Component
---@field color Vec4
---@field intensity number
---@field range number
---@field enabled boolean
---@field inner_cone_angle number
---@field outer_cone_angle number
---@field shadow_distance number
---@field cascade_shadow boolean

---@class WidgetComponent : Component
---@field widget_handle integer
local WidgetComponent = {}
---@param itemName string
---@param visible boolean
function WidgetComponent:set_visible(itemName, visible) end
---@param itemName string
---@return boolean
function WidgetComponent:is_visible(itemName) end
---@param itemName string
---@param text string
function WidgetComponent:set_text(itemName, text) end
---@param itemName string
---@return string
function WidgetComponent:get_text(itemName) end
---@param itemName string
---@param color Vec4
function WidgetComponent:set_color(itemName, color) end
---@param itemName string
---@param size Vec2
function WidgetComponent:set_size(itemName, size) end
---@param itemName string
---@param pos Vec2
function WidgetComponent:set_position(itemName, pos) end
---@param enabled boolean
function WidgetComponent:set_canvas_enabled(enabled) end
---@return boolean
function WidgetComponent:is_canvas_enabled() end
---@param id string
---@param callback fun()
function WidgetComponent:on_click(id, callback) end
function WidgetComponent:reload_rml() end

---@class ColliderComponent : Component
---@field center Vec3
---@field size Vec3
---@field scale Vec3
---@field radius number
---@field height number
---@field offset Vec2
---@field friction number
---@field restitution number
---@field density number
---@field is_sensor boolean

---@class Entity
---@field id integer
---@field valid boolean
---@field name string
local Entity = {}
---@param name ComponentName
---@return boolean
function Entity:has_component(name) end
---@param name "Transform"
---@return TransformComponent
---@overload fun(self: Entity, name: "Rendering"): RenderingComponent
---@overload fun(self: Entity, name: "Rigidbody2D"): Rigidbody2DComponent
---@overload fun(self: Entity, name: "Rigidbody"|"Rigidbody3D"): RigidbodyComponent
---@overload fun(self: Entity, name: "SkeletalMesh"): SkeletalMeshComponent
---@overload fun(self: Entity, name: "NavAgent"): NavAgentComponent
---@overload fun(self: Entity, name: "AudioSource"): AudioSourceComponent
---@overload fun(self: Entity, name: "AudioListener"): AudioListenerComponent
---@overload fun(self: Entity, name: "Camera"): CameraComponent
---@overload fun(self: Entity, name: "DirectionalLight"|"PointLight"|"SpotLight"): LightComponent
---@overload fun(self: Entity, name: "Widget"): WidgetComponent
---@overload fun(self: Entity, name: "BoxCollider"|"SphereCollider"|"CapsuleCollider"|"BoxCollider2D"|"CircleCollider2D"): ColliderComponent
---@overload fun(self: Entity, name: ComponentName): Component
function Entity:get_component(name) end
---@param name ComponentName
---@return Component
function Entity:add_component(name) end
---@param name ComponentName
function Entity:remove_component(name) end
---@return TransformComponent
function Entity:get_transform() end
function Entity:destroy() end
---@return boolean
function Entity:is_valid() end
---@return string
function Entity:get_name() end
---@return Entity?
function Entity:get_parent() end
---@param parent Entity?
function Entity:set_parent(parent) end
---@return Entity[]
function Entity:get_children() end

---@class RaycastHit
---@field hit boolean
---@field point Vec3
---@field normal Vec3
---@field fraction number
---@field distance number
---@field entity Entity?

---@class NetStats
---@field rtt integer
---@field packet_loss number
---@field in_kbps number
---@field out_kbps number
---@field client_count integer

---Ignite global API.
Ignite = {}

---@param ... any
function Ignite.Log(...) end
---@param ... any
function Ignite.LogWarn(...) end
---@param ... any
function Ignite.LogError(...) end
---@param x number
---@param y number
---@return Vec2
function Ignite.Vec2(x, y) end
---@param x number
---@param y number
---@param z number
---@return Vec3
function Ignite.Vec3(x, y, z) end
---@param x number
---@param y number
---@param z number
---@param w number
---@return Vec4
function Ignite.Vec4(x, y, z, w) end

---@param id integer
---@return Entity?
function Ignite.FindEntity(id) end
---@param name string
---@return Entity?
function Ignite.FindEntityByName(name) end
---@param name? string
---@return Entity
function Ignite.CreateEntity(name) end
---@param primitive PrimitiveName
---@return Entity
function Ignite.CreatePrimitive(primitive) end
---@param entity Entity
function Ignite.DestroyEntity(entity) end
---@param entity Entity
---@return Entity
function Ignite.DuplicateEntity(entity) end
---@param ... ComponentName
---@return Entity[]
function Ignite.GetEntitiesWith(...) end
---@param prefab string
---@return Entity?
function Ignite.InstantiatePrefab(prefab, ...) end

---@class LuaFieldDesc
local LuaFieldDesc = {}
---@param minValue number
---@return LuaFieldDesc
function LuaFieldDesc:min(minValue) end
---@param maxValue number
---@return LuaFieldDesc
function LuaFieldDesc:max(maxValue) end
---@param minValue number
---@param maxValue number
---@return LuaFieldDesc
function LuaFieldDesc:range(minValue, maxValue) end
---@param minValue? number
---@param maxValue? number
---@return LuaFieldDesc
function LuaFieldDesc:slider(minValue, maxValue) end
---@param step number
---@return LuaFieldDesc
function LuaFieldDesc:speed(step) end
---@return LuaFieldDesc
function LuaFieldDesc:color() end
---@return LuaFieldDesc
function LuaFieldDesc:entity() end
---@param assetType? string
---@return LuaFieldDesc
function LuaFieldDesc:asset(assetType) end
---@param options string[]
---@return LuaFieldDesc
function LuaFieldDesc:enum(options) end
---@return LuaFieldDesc
function LuaFieldDesc:int() end
---@return LuaFieldDesc
function LuaFieldDesc:float() end
---@param text string
---@return LuaFieldDesc
function LuaFieldDesc:tooltip(text) end

---@param defaultValue? any
---@return LuaFieldDesc
function Ignite.SerializeField(defaultValue) end
---@return LuaFieldDesc
function Ignite.EntityField() end
---@param assetType? string
---@return LuaFieldDesc
function Ignite.AssetField(assetType) end
---@param minValue number
---@param field? any
---@return LuaFieldDesc | fun(field: any): LuaFieldDesc
function Ignite.Min(minValue, field) end
---@param maxValue number
---@param field? any
---@return LuaFieldDesc | fun(field: any): LuaFieldDesc
function Ignite.Max(maxValue, field) end
---@param minValue number
---@param maxValue number
---@param field? any
---@return LuaFieldDesc | fun(field: any): LuaFieldDesc
function Ignite.Range(minValue, maxValue, field) end
---@param minValue? number|any
---@param maxValue? number
---@param field? any
---@return LuaFieldDesc | fun(field: any): LuaFieldDesc
function Ignite.Slider(minValue, maxValue, field) end
---@param step number
---@param field? any
---@return LuaFieldDesc | fun(field: any): LuaFieldDesc
function Ignite.Speed(step, field) end
---@param field? any
---@return LuaFieldDesc | fun(field: any): LuaFieldDesc
function Ignite.Color(field) end
---@param field? any
---@return LuaFieldDesc | fun(field: any): LuaFieldDesc
function Ignite.Entity(field) end
---@param assetType? string|any
---@param field? any
---@return LuaFieldDesc | fun(field: any): LuaFieldDesc
function Ignite.Asset(assetType, field) end
---@param options string[]
---@param field? any
---@return LuaFieldDesc | fun(field: any): LuaFieldDesc
function Ignite.Enum(options, field) end
---@param field? any
---@return LuaFieldDesc | fun(field: any): LuaFieldDesc
function Ignite.Int(field) end
---@param field? any
---@return LuaFieldDesc | fun(field: any): LuaFieldDesc
function Ignite.Float(field) end
---@param text string
---@param field? any
---@return LuaFieldDesc | fun(field: any): LuaFieldDesc
function Ignite.Tooltip(text, field) end

---@class IgniteMath
Ignite.Math = {}
---@param a number
---@param b number
---@param t number
---@return number
function Ignite.Math.Lerp(a, b, t) end
---@param v number
---@param min number
---@param max number
---@return number
function Ignite.Math.Clamp(v, min, max) end
---@param edge0 number
---@param edge1 number
---@param x number
---@return number
function Ignite.Math.Smoothstep(edge0, edge1, x) end
---@param deg number
---@return number
function Ignite.Math.Deg2Rad(deg) end
---@param rad number
---@return number
function Ignite.Math.Rad2Deg(rad) end
---@generic V
---@param a V
---@param b V
---@return number
function Ignite.Math.Dot(a, b) end
---@param a Vec3
---@param b Vec3
---@return Vec3
function Ignite.Math.Cross(a, b) end
---@generic V
---@param a V
---@param b V
---@return number
function Ignite.Math.Distance(a, b) end
---@param x number
---@param y number
---@return Vec2
function Ignite.Math.Vec2(x, y) end
---@param x number
---@param y number
---@param z number
---@return Vec3
function Ignite.Math.Vec3(x, y, z) end
---@param x number
---@param y number
---@param z number
---@param w number
---@return Vec4
function Ignite.Math.Vec4(x, y, z, w) end

---@class IgniteScene
Ignite.Scene = {}
---@param path string
function Ignite.Scene.Load(path) end

---Stops the active scene (exits Play/Simulate in the editor or closes standalone runtime).
function Ignite.Scene.Stop() end
---@return number
function Ignite.Scene.GetTime() end
---@param scale number
function Ignite.Scene.SetTimeScale(scale) end
---@return number
function Ignite.Scene.GetTimeScale() end
---@param durationSec number
---@param scale? number
---@param groupMask? integer
function Ignite.Scene.TriggerHitStop(durationSec, scale, groupMask) end
---@return number
function Ignite.Scene.GetUnscaledDeltaTime() end
---@return boolean
function Ignite.Scene.IsHitStopActive() end
---@return boolean
function Ignite.Scene.IsPlaying() end
---@return boolean
function Ignite.Scene.IsSimulating() end
---@return boolean
function Ignite.Scene.IsPaused() end
---@param paused boolean
function Ignite.Scene.SetGameplayPaused(paused) end
---@return boolean
function Ignite.Scene.IsGameplayPaused() end
---@return boolean
function Ignite.Scene.ToggleGameplayPause() end
---@return Entity?
function Ignite.Scene.GetPrimaryCamera() end

---@class IgniteNavMesh
Ignite.NavMesh = {}
---@return boolean
function Ignite.NavMesh.Bake() end
---@param start Vec3
---@param goal Vec3
---@return Vec3[]?
function Ignite.NavMesh.FindPath(start, goal) end
---@param center Vec3
---@param radius? number
---@return Vec3?
function Ignite.NavMesh.FindRandomPointInRadius(center, radius) end
---@param agentPos Vec3
---@param threatPos Vec3
---@param searchRadius? number
---@return Vec3?
function Ignite.NavMesh.FindCoverPoint(agentPos, threatPos, searchRadius) end
---@param start Vec3
---@param goal Vec3
---@return Vec3?
function Ignite.NavMesh.Raycast2D(start, goal) end
---@param min Vec3
---@param max Vec3
---@return integer
function Ignite.NavMesh.AddObstacleAABB(min, max) end
---@param id integer
---@param min Vec3
---@param max Vec3
---@return boolean
function Ignite.NavMesh.UpdateObstacleAABB(id, min, max) end
---@param center Vec3
---@param radius number
---@return integer
function Ignite.NavMesh.AddObstacleCircle(center, radius) end
---@param id integer
---@return boolean
function Ignite.NavMesh.RemoveObstacle(id) end

---@class BTNode
local BTNode = {}

---@class IgniteBT
Ignite.BT = {}
---@param name string
---@param children BTNode[]
---@return BTNode
function Ignite.BT.ReactiveSelector(name, children) end
---@param name string
---@param children BTNode[]
---@return BTNode
function Ignite.BT.Selector(name, children) end
---@param name string
---@param children BTNode[]
---@return BTNode
function Ignite.BT.Sequence(name, children) end
---@param name string
---@param duration number
---@return BTNode
function Ignite.BT.Wait(name, duration) end
---@param name string
---@param predicate fun(dt: number): boolean
---@return BTNode
function Ignite.BT.Condition(name, predicate) end
---@param name string
---@param action fun(dt: number): "success"|"failure"|"running"|boolean
---@return BTNode
function Ignite.BT.Action(name, action) end

---@class ignitePhysics
Ignite.Physics = {}
---@param origin Vec3
---@param direction Vec3
---@param maxDistance? number
---@return RaycastHit
function Ignite.Physics.Raycast(origin, direction, maxDistance) end

---@class IgniteTerrain
Ignite.Terrain = {}
---@param entity Entity
---@param x number
---@param z number
---@return number
function Ignite.Terrain.SampleHeight(entity, x, z) end
---@param entity Entity
---@param x number
---@param z number
---@return Vec3
function Ignite.Terrain.SampleNormal(entity, x, z) end
---@param entity Entity
---@param x number
---@param z number
---@return integer
function Ignite.Terrain.GetDominantLayer(entity, x, z) end

---@class IgniteDebug
Ignite.Debug = {}
function Ignite.Debug.DrawTextWorld(...) end
function Ignite.Debug.DrawTextScreen(...) end
function Ignite.Debug.DrawLine(...) end
---@param show boolean
function Ignite.Debug.SetShowEntityNames(show) end
---@return boolean
function Ignite.Debug.GetShowEntityNames() end

---@class IgniteNet
Ignite.Net = {}
---@return boolean
function Ignite.Net.IsConnected() end
---@return boolean
function Ignite.Net.IsServerRunning() end
---@return boolean
function Ignite.Net.IsConnecting() end
---@return integer
function Ignite.Net.GetClientId() end
function Ignite.Net.StartServer(...) end
function Ignite.Net.StopServer() end
function Ignite.Net.Connect(...) end
function Ignite.Net.Disconnect() end
function Ignite.Net.SpawnEntity(...) end
function Ignite.Net.SendInput(...) end
---@param message string
function Ignite.Net.SendChat(message) end
---@return NetStats
function Ignite.Net.GetStats() end
---@return integer
function Ignite.Net.GetServerTick() end
---@return integer
function Ignite.Net.GetClientServerTick() end
---@return integer
function Ignite.Net.GetClientCount() end

---@class IgniteInput
Ignite.Input = {}
---@param key integer Ignite.Key.*
---@return boolean
function Ignite.Input.IsKeyPressed(key) end
---@param button integer Ignite.Mouse.*
---@return boolean
function Ignite.Input.IsMouseButtonPressed(button) end
---@param action string
---@return boolean
function Ignite.Input.IsActionPressed(action) end
---@return Vec2
function Ignite.Input.GetMousePosition() end
---@return Vec2
function Ignite.Input.GetMouseDelta() end
---@param x number
---@param y number
function Ignite.Input.SetMousePosition(x, y) end
---@param mode "Normal"|"Hidden"|"Disabled"|"Captured"|integer
function Ignite.Input.SetCursorMode(mode) end
---@return integer
function Ignite.Input.GetCursorMode() end
---@return boolean
function Ignite.Input.IsMouseOverUI() end
function Ignite.Input.SetMouseToCenter() end

---@class IgniteKey
---@field Space integer
---@field Enter integer
---@field Escape integer
---@field Tab integer
---@field Backspace integer
---@field Left integer
---@field Right integer
---@field Up integer
---@field Down integer
---@field LeftShift integer
---@field RightShift integer
---@field LeftControl integer
---@field RightControl integer
---@field LeftAlt integer
---@field RightAlt integer
---@field A integer
---@field B integer
---@field C integer
---@field D integer
---@field E integer
---@field F integer
---@field G integer
---@field H integer
---@field I integer
---@field J integer
---@field K integer
---@field L integer
---@field M integer
---@field N integer
---@field O integer
---@field P integer
---@field Q integer
---@field R integer
---@field S integer
---@field T integer
---@field U integer
---@field V integer
---@field W integer
---@field X integer
---@field Y integer
---@field Z integer
---@field D0 integer
---@field D1 integer
---@field D2 integer
---@field D3 integer
---@field D4 integer
---@field D5 integer
---@field D6 integer
---@field D7 integer
---@field D8 integer
---@field D9 integer
---@field F1 integer
---@field F2 integer
---@field F3 integer
---@field F4 integer
---@field F5 integer
---@field F6 integer
---@field F7 integer
---@field F8 integer
---@field F9 integer
---@field F10 integer
---@field F11 integer
---@field F12 integer
Ignite.Key = {}

---@class IgniteMouse
---@field Left integer
---@field Right integer
---@field Middle integer
Ignite.Mouse = {}

---@class IgniteUI
Ignite.UI = {}
---@return boolean
function Ignite.UI.IsMouseOverUI() end
---@return string|nil
function Ignite.UI.GetHoveredElement() end
---@param visible boolean
function Ignite.UI.SetDebuggerVisible(visible) end
---@return boolean
function Ignite.UI.IsDebuggerVisible() end
function Ignite.UI.ToggleDebugger() end
function Ignite.UI.TriggerHotReload() end
---@param enabled boolean
function Ignite.UI.SetHotReloadEnabled(enabled) end
---@return boolean
function Ignite.UI.IsTextInputFocused() end
---@param name string
---@return boolean
function Ignite.UI.CreateModel(name) end
---@param name string
function Ignite.UI.RemoveModel(name) end
---@param model string
---@param key string
---@param value string|number|boolean
function Ignite.UI.SetValue(model, key, value) end
---@param model string
---@param key string
---@return string|number|boolean|nil
function Ignite.UI.GetValue(model, key) end
---@param model string
---@param key string
---@param items string[]
function Ignite.UI.SetList(model, key, items) end
---@param model string
---@param eventName string
---@param callback fun(args: string[])
function Ignite.UI.OnEvent(model, eventName, callback) end
---@param x number
---@param y number
---@param z number
---@return { x: number, y: number, isBehind: boolean, isOnScreen: boolean, distance: number }?
function Ignite.UI.WorldToScreenEx(x, y, z) end

---Callback table a gameplay script returns.
---@class ScriptCallbacks
---@field on_create? fun(entity: Entity)
---@field on_update? fun(entity: Entity, dt: number)
---@field on_fixed_update? fun(entity: Entity, fixedDt: number) Called at 60 Hz
---@field on_collision_enter? fun(entity: Entity, other: Entity, contactPoint: Vec3, contactNormal: Vec3)
---@field on_collision_stay? fun(entity: Entity, other: Entity, contactPoint: Vec3, contactNormal: Vec3)
---@field on_collision_exit? fun(entity: Entity, other: Entity, contactPoint: Vec3, contactNormal: Vec3)
---@field on_destroy? fun(entity: Entity)

---@class BehaviorTreeComponent : Component
---@field enabled boolean
---@field auto_update_perception boolean
---@field tick_interval number
---@field tree_name string
---@field sight_range number
---@field sight_half_angle number
---@field hearing_range number
---@field can_see_target boolean
---@field has_alert boolean
---@field has_heard_sound boolean
---@field last_known_pos Vec3
---@field last_heard_pos Vec3
local BehaviorTreeComponent = {}
---@param root any
function BehaviorTreeComponent:set_root(root) end
function BehaviorTreeComponent:reset() end
---@param pos Vec3
---@param radius number
function BehaviorTreeComponent:notify_sound(pos, radius) end
---@param targetPos Vec3
---@param targetId integer
---@param dt number
function BehaviorTreeComponent:update_perception(targetPos, targetId, dt) end
---@param key string
---@param value boolean
function BehaviorTreeComponent:set_bb_bool(key, value) end
---@param key string
---@param default? boolean
---@return boolean
function BehaviorTreeComponent:get_bb_bool(key, default) end
---@param key string
---@param value number
function BehaviorTreeComponent:set_bb_float(key, value) end
---@param key string
---@param default? number
---@return number
function BehaviorTreeComponent:get_bb_float(key, default) end
---@param key string
---@param value Vec3
function BehaviorTreeComponent:set_bb_vec3(key, value) end
---@param key string
---@param default? Vec3
---@return Vec3
function BehaviorTreeComponent:get_bb_vec3(key, default) end

---@class IgniteAI
Ignite.AI = {}
---@param pos Vec3
---@param radius? number
---@param sourceEntity? Entity|integer
function Ignite.AI.EmitNoiseStimulus(pos, radius, sourceEntity) end

---@class IgniteTimer
Ignite.Timer = {}
---@param delay number
---@param callback fun()
---@param owner? Entity
---@return integer
function Ignite.Timer.After(delay, callback, owner) end
---@param interval number
---@param callback fun()
---@param maxRepeats? integer
---@param owner? Entity
---@return integer
function Ignite.Timer.Every(interval, callback, maxRepeats, owner) end
---@param callback fun()
---@param owner? Entity
---@return integer
function Ignite.Timer.NextFrame(callback, owner) end
---@param taskId integer
---@return boolean
function Ignite.Timer.Cancel(taskId) end
---@param taskId integer
---@return boolean
function Ignite.Timer.Pause(taskId) end
---@param taskId integer
---@return boolean
function Ignite.Timer.Resume(taskId) end
---@param owner Entity|integer
function Ignite.Timer.CancelAllForEntity(owner) end

---@param name string
---@param children any[]
---@return any
function Ignite.BT.Parallel(name, children) end
---@param name string
---@param child any
---@return any
function Ignite.BT.Inverter(name, child) end
---@param name string
---@param child any
---@param maxCount? integer
---@return any
function Ignite.BT.Repeater(name, child, maxCount) end
---@param name string
---@param child any
---@param cooldownSeconds? number
---@return any
function Ignite.BT.Cooldown(name, child, cooldownSeconds) end

---@param worldPos Vec3
---@param maxRadius? number
---@return Vec3|nil
function Ignite.NavMesh.SampleNearestPoint(worldPos, maxRadius) end

---@param origin Vec3
---@param dir Vec3
---@param maxDistance? number
---@param layerMask? integer
---@return table[]
function Ignite.Physics.RaycastAll(origin, dir, maxDistance, layerMask) end
---@param origin Vec3
---@param radius number
---@param dir Vec3
---@param maxDistance? number
---@param layerMask? integer
---@return table|nil
function Ignite.Physics.SphereCast(origin, radius, dir, maxDistance, layerMask) end
---@param center Vec3
---@param radius number
---@param layerMask? integer
---@return Entity[]
function Ignite.Physics.OverlapSphere(center, radius, layerMask) end
---@param center Vec3
---@param halfExtents Vec3
---@param layerMask? integer
---@return Entity[]
function Ignite.Physics.OverlapBox(center, halfExtents, layerMask) end

---@param center Vec3
---@param radius number
---@param color? Vec4
---@param segments? integer
function Ignite.Debug.DrawWireSphere(center, radius, color, segments) end
---@param center Vec3
---@param halfExtents Vec3
---@param color? Vec4
function Ignite.Debug.DrawWireBox(center, halfExtents, color) end
---@param center Vec3
---@param radius number
---@param halfHeight number
---@param color? Vec4
---@param segments? integer
function Ignite.Debug.DrawCapsule(center, radius, halfHeight, color, segments) end

---@class IgniteEnhancedInput
Ignite.EnhancedInput = {}
---@param pathOrHandle string|integer
---@param priority? integer
function Ignite.EnhancedInput.PushContext(pathOrHandle, priority) end
---@param nameOrHandle string|integer
function Ignite.EnhancedInput.PopContext(nameOrHandle) end
function Ignite.EnhancedInput.ClearContexts() end
---@param actionName string
---@return boolean
function Ignite.EnhancedInput.GetBool(actionName) end
---@param actionName string
---@return number
function Ignite.EnhancedInput.GetAxis1D(actionName) end
---@param actionName string
---@return Vec2
function Ignite.EnhancedInput.GetAxis2D(actionName) end
---@param actionName string
---@return number
function Ignite.EnhancedInput.GetHoldProgress(actionName) end
---@return string
function Ignite.EnhancedInput.GetActiveDevice() end
---@param lowFreq number
---@param highFreq number
---@param durationMs integer
---@return boolean
function Ignite.EnhancedInput.Rumble(lowFreq, highFreq, durationMs) end

---@class IgniteCamera
Ignite.Camera = {}
---@param amount number
---@param decay? number
function Ignite.Camera.AddTrauma(amount, decay) end
---@param direction Vec3
---@param strength? number
function Ignite.Camera.AddImpulse(direction, strength) end
---@return integer
function Ignite.Camera.GetActiveVirtualCamera() end
---@param entityId integer
---@param priority? integer
function Ignite.Camera.SetActiveVirtualCamera(entityId, priority) end



