/* MIT License
* 
* Copyright (c) 2026 Evangelion Manuhutu
* 
* Permission is hereby granted, free of charge, to any person obtaining a copy
* of this software and associated documentation files (the "Software"), to deal
* in the Software without restriction, including without limitation the rights
* to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
* copies of the Software, and to permit persons to whom the Software is
* furnished to do so, subject to the following conditions:
* 
* The above copyright notice and this permission notice shall be included in all
* copies or substantial portions of the Software.
* 
* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
* AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
* OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
* SOFTWARE.
*/

#pragma once
#include "component.hpp"
#include "ignite/physics/2d/physics_2d_component.hpp"

namespace ignite
{
    template<typename... Component>
    struct ComponentGroup
    {
    };

    using AllComponents = ComponentGroup<
        // ID, // do not copy ID component
        TransformComponent, 
        RenderingComponent, 
        ArrowComponent,
        CameraComponent, 
        Sprite2DComponent,
        Circle2DComponent,
        PointLight2DComponent,
        WidgetComponent,
        Rigidbody2DComponent,
        BoxCollider2DComponent,
        CircleCollider2DComponent,
        CharacterControllerComponent,
        StaticMeshComponent,
        SkeletalMeshComponent,
        RigidbodyComponent,
        BoxColliderComponent,
        SphereColliderComponent,
        CapsuleColliderComponent,
        MeshColliderComponent,
        PlaneColliderComponent,
        AudioSourceComponent,
        AudioListenerComponent,
        ScriptComponent,
        LuaScriptComponent,
        TextComponent,
        WorldEnvironment,
        DirectionalLightComponent,
        PointLightComponent,
        SpotLightComponent,
        IrradianceVolumeComponent,
        ReflectionProbeComponent,
        Animator2DComponent,
        TerrainComponent,
        HeightFieldColliderComponent,
        ParticleSystemComponent,
        PrefabComponent,
        PhysicsJointComponent,
        NetworkIdentityComponent,
        VehicleComponent,
        RagdollComponent,
        NavMeshComponent,
        NavAgentComponent,
        BehaviorTreeComponent,
        DecalComponent,
        VirtualCameraComponent,
        SpringArmComponent,
        TimeDilationComponent,
        GameplayTagComponent,
        VfxEffectComponent,
        TrailRendererComponent,
        AudioReverbZoneComponent,
        SaveableEntityComponent,
        StreamingVolumeComponent
    >; 
}
