// Copyright (c) 2026 Evangelion Manuhutu

use std::ffi::{c_char, c_int};

unsafe extern "C" {
    /// Creates an entity under the specified parent and returns its UUID.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Entity_Create(name: *const c_char, parent_uuid: u64) -> u64;

    /// Deletes the specified entity with undo support.
    pub fn Ignite_Entity_Delete(uuid: u64) -> bool;

    /// Deletes selected entity roots in a single undoable operation.
    /// When `count` is nonzero, `uuids` must reference at least `count` values.
    pub fn Ignite_Entity_DeleteBatch(uuids: *const u64, count: u32) -> bool;

    /// Renames the specified entity.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Entity_Rename(uuid: u64, new_name: *const c_char) -> bool;

    /// Moves an entity under a new parent entity.
    pub fn Ignite_Entity_Reparent(entity_uuid: u64, new_parent_uuid: u64) -> bool;

    /// Duplicates the specified entity and returns the new engine-generated UUID.
    pub fn Ignite_Entity_Duplicate(uuid: u64) -> u64;

    /// Duplicates selected hierarchy roots as one undoable operation.
    /// Non-null input/output pointers must be valid for the supplied counts.
    pub fn Ignite_Entity_DuplicateBatch(
        uuids: *const u64,
        count: u32,
        out_uuids: *mut u64,
        out_capacity: u32,
    ) -> u32;

    /// Sets whether an entity is active.
    pub fn Ignite_Entity_SetActive(uuid: u64, active: bool) -> bool;

    /// Sets an entity transform from position, rotation, and scale components.
    pub fn Ignite_Entity_SetTransform(
        uuid: u64,
        px: f32,
        py: f32,
        pz: f32,
        rx: f32,
        ry: f32,
        rz: f32,
        sx: f32,
        sy: f32,
        sz: f32,
    ) -> bool;

    /// Sets the color on an entity sprite or circle component.
    pub fn Ignite_Entity_SetSpriteColor(uuid: u64, r: f32, g: f32, b: f32, a: f32) -> bool;

    /// Adds the requested component type to an entity.
    pub fn Ignite_Entity_AddComponent(uuid: u64, component_type: c_int) -> bool;

    /// Removes the requested component type from an entity.
    pub fn Ignite_Entity_RemoveComponent(uuid: u64, component_type: c_int) -> bool;

    /// Sets an entity camera component and projection parameters.
    pub fn Ignite_Entity_SetCamera(
        uuid: u64,
        is_perspective: bool,
        fov: f32,
        near_plane: f32,
        far_plane: f32,
        ortho_size: f32,
    ) -> bool;

    /// Sets an entity directional-light component.
    pub fn Ignite_Entity_SetDirectionalLight(
        uuid: u64,
        r: f32,
        g: f32,
        b: f32,
        a: f32,
        intensity: f32,
        shadow_distance: f32,
        cast_shadows: bool,
    ) -> bool;

    /// Sets an entity point-light component.
    pub fn Ignite_Entity_SetPointLight(
        uuid: u64,
        r: f32,
        g: f32,
        b: f32,
        a: f32,
        intensity: f32,
        range: f32,
        enabled: bool,
    ) -> bool;

    /// Sets an entity spot-light component.
    pub fn Ignite_Entity_SetSpotLight(
        uuid: u64,
        r: f32,
        g: f32,
        b: f32,
        a: f32,
        intensity: f32,
        range: f32,
        inner_cone: f32,
        outer_cone: f32,
        enabled: bool,
    ) -> bool;

    /// Sets an entity 2D point-light component.
    pub fn Ignite_Entity_SetPointLight2D(
        uuid: u64,
        r: f32,
        g: f32,
        b: f32,
        a: f32,
        radius: f32,
        intensity: f32,
        enabled: bool,
    ) -> bool;

    /// Sets an entity 2D sprite component.
    pub fn Ignite_Entity_SetSprite2D(
        uuid: u64,
        r: f32,
        g: f32,
        b: f32,
        a: f32,
        tiling_x: f32,
        tiling_y: f32,
        flip_x: bool,
        flip_y: bool,
    ) -> bool;

    /// Sets an entity 2D circle component.
    pub fn Ignite_Entity_SetCircle2D(
        uuid: u64,
        r: f32,
        g: f32,
        b: f32,
        a: f32,
        thickness: f32,
        fade: f32,
    ) -> bool;

    /// Sets an entity rigidbody component.
    pub fn Ignite_Entity_SetRigidbody(
        uuid: u64,
        body_type: c_int,
        mass: f32,
        linear_damping: f32,
        angular_damping: f32,
        friction: f32,
        restitution: f32,
        use_gravity: bool,
    ) -> bool;

    /// Sets an entity 2D rigidbody component.
    pub fn Ignite_Entity_SetRigidbody2D(
        uuid: u64,
        body_type: c_int,
        gravity_scale: f32,
        linear_damping: f32,
        angular_damping: f32,
        fixed_rotation: bool,
        is_awake: bool,
        is_enabled: bool,
    ) -> bool;

    /// Sets an entity box collider.
    pub fn Ignite_Entity_SetBoxCollider(
        uuid: u64,
        cx: f32,
        cy: f32,
        cz: f32,
        sx: f32,
        sy: f32,
        sz: f32,
    ) -> bool;

    /// Sets an entity sphere collider.
    pub fn Ignite_Entity_SetSphereCollider(
        uuid: u64,
        cx: f32,
        cy: f32,
        cz: f32,
        radius: f32,
    ) -> bool;

    /// Sets an entity capsule collider.
    pub fn Ignite_Entity_SetCapsuleCollider(
        uuid: u64,
        cx: f32,
        cy: f32,
        cz: f32,
        radius: f32,
        height: f32,
    ) -> bool;

    /// Sets an entity 2D box collider.
    pub fn Ignite_Entity_SetBoxCollider2D(
        uuid: u64,
        ox: f32,
        oy: f32,
        sx: f32,
        sy: f32,
        density: f32,
        friction: f32,
        restitution: f32,
        is_sensor: bool,
    ) -> bool;

    /// Sets an entity 2D circle collider.
    pub fn Ignite_Entity_SetCircleCollider2D(
        uuid: u64,
        cx: f32,
        cy: f32,
        radius: f32,
        density: f32,
        friction: f32,
        restitution: f32,
        is_sensor: bool,
    ) -> bool;

    /// Sets an entity character controller component.
    pub fn Ignite_Entity_SetCharacterController(
        uuid: u64,
        radius: f32,
        height: f32,
        step_height: f32,
        slope_angle: f32,
        mass: f32,
        friction: f32,
    ) -> bool;

    /// Sets an entity audio-source component.
    pub fn Ignite_Entity_SetAudioSource(
        uuid: u64,
        volume: f32,
        pitch: f32,
        pan: f32,
        play_on_start: bool,
        loop_audio: bool,
    ) -> bool;

    /// Sets an entity text component and its display properties.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Entity_SetText(
        uuid: u64,
        text: *const c_char,
        r: f32,
        g: f32,
        b: f32,
        a: f32,
        kerning: f32,
        line_spacing: f32,
        screen_space: bool,
    ) -> bool;

    /// Sets an entity world-environment component and its fog/exposure properties.
    pub fn Ignite_Entity_SetWorldEnvironment(
        uuid: u64,
        exposure: f32,
        gamma: f32,
        ambient: f32,
        fog_density: f32,
        fr: f32,
        fg: f32,
        fb: f32,
        fa: f32,
        fog_start: f32,
        fog_end: f32,
    ) -> bool;

    /// Reports whether the specified entity has the component type.
    pub fn Ignite_Entity_HasComponent(uuid: u64, component_type: c_int) -> bool;

    /// Returns component data as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Component_GetJson(uuid: u64, component_type: c_int) -> *const c_char;

    /// Applies component data from JSON.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Component_SetJson(uuid: u64, component_type: c_int, json: *const c_char) -> bool;

    /// Runs a component-specific action with optional JSON arguments.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Component_Action(
        uuid: u64,
        component_type: c_int,
        action: *const c_char,
        arg_json: *const c_char,
    ) -> bool;

    /// Returns discovered C# entity script class names as a JSON string array.
    /// The returned string is borrowed engine-owned storage; copy it promptly.
    pub fn Ignite_Script_GetClassListJson() -> *const c_char;
}
