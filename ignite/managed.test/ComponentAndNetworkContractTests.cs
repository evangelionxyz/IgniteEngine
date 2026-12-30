// Copyright (c) 2026 Evangelion Manuhutu

using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using Ignite.Core;
using Ignite.Core.Component;
using NUnit.Framework;

namespace Ignite.Managed.Test;

[TestFixture]
public class ComponentAndNetworkContractTests
{
    private static readonly Type[] s_ExpectedComponents =
    {
        typeof(TransformComponent),
        typeof(RenderingComponent),
        typeof(CameraComponent),
        typeof(DirectionalLightComponent),
        typeof(PointLightComponent),
        typeof(SpotLightComponent),
        typeof(PointLight2DComponent),
        typeof(StaticMeshComponent),
        typeof(WorldEnvironmentComponent),
        typeof(ParticleSystemComponent),
        typeof(NetworkIdentityComponent),
        typeof(PlaneColliderComponent),
        typeof(TextComponent),
        typeof(AnimatorComponent),
        typeof(AudioSourceComponent),
        typeof(AudioListenerComponent),
        typeof(WidgetComponent),
        typeof(Sprite2DComponent),
        typeof(Circle2DComponent),
        typeof(RigidbodyComponent),
        typeof(Rigidbody2DComponent),
        typeof(BoxColliderComponent),
        typeof(SphereColliderComponent),
        typeof(CapsuleColliderComponent),
        typeof(CharacterControllerComponent),
        typeof(BoxCollider2DComponent),
        typeof(CircleCollider2DComponent),
        typeof(NavAgentComponent),
        typeof(BehaviorTreeComponent),
        typeof(RagdollComponent),
        typeof(SkeletalMeshComponent),
        typeof(VirtualCameraComponent),
        typeof(SpringArmComponent),
        typeof(TimeDilationComponent),
        typeof(GameplayTagComponent),
        typeof(VfxEffectComponent),
        typeof(TrailRendererComponent),
        typeof(DecalComponent),
        typeof(AudioReverbZoneComponent)
    };

    private sealed class SampleNetworkBehaviour : Entity
    {
        public bool JoinedCalled;
        public uint JoinedClientId;
        public string JoinedClientName = string.Empty;
        public bool InputCalled;
        public ushort InputButtons;

        public override void OnNetworkClientJoined(uint clientId, string clientName)
        {
            JoinedCalled = true;
            JoinedClientId = clientId;
            JoinedClientName = clientName;
        }

        public override void OnNetworkInput(uint clientId, float moveX, float moveY, ushort buttons, float yaw, float deltaTime)
        {
            InputCalled = true;
            InputButtons = buttons;
        }
    }

    [Test]
    public void AllExpectedComponentsAreConstructibleIComponents()
    {
        foreach (Type compType in s_ExpectedComponents)
        {
            Assert.That(typeof(IComponent).IsAssignableFrom(compType), Is.True,
                $"{compType.Name} must inherit IComponent");
            Assert.That(compType.IsAbstract, Is.False,
                $"{compType.Name} must not be abstract");

            object? instance = Activator.CreateInstance(compType);
            Assert.That(instance, Is.Not.Null,
                $"{compType.Name} must have a parameterless constructor");
        }
    }

    [Test]
    public void NewlyExposedComponentsExposeExpectedMembers()
    {
        Assert.That(typeof(RenderingComponent).GetProperty(nameof(RenderingComponent.Visible)), Is.Not.Null);
        Assert.That(typeof(CameraComponent).GetProperty(nameof(CameraComponent.Primary)), Is.Not.Null);
        Assert.That(typeof(CameraComponent).GetProperty(nameof(CameraComponent.Fov)), Is.Not.Null);
        Assert.That(typeof(CameraComponent).GetProperty(nameof(CameraComponent.ProjectionType)), Is.Not.Null);
        Assert.That(typeof(DirectionalLightComponent).GetProperty(nameof(DirectionalLightComponent.ShadowDistance)), Is.Not.Null);
        Assert.That(typeof(PointLightComponent).GetProperty(nameof(PointLightComponent.Range)), Is.Not.Null);
        Assert.That(typeof(SpotLightComponent).GetProperty(nameof(SpotLightComponent.InnerConeAngle)), Is.Not.Null);
        Assert.That(typeof(PointLight2DComponent).GetProperty(nameof(PointLight2DComponent.Radius)), Is.Not.Null);
        Assert.That(typeof(StaticMeshComponent).GetProperty(nameof(StaticMeshComponent.MeshHandle)), Is.Not.Null);
        Assert.That(typeof(WorldEnvironmentComponent).GetProperty(nameof(WorldEnvironmentComponent.FogDensity)), Is.Not.Null);
        Assert.That(typeof(WorldEnvironmentComponent).GetMethod(nameof(WorldEnvironmentComponent.MarkDirty)), Is.Not.Null);
        Assert.That(typeof(ParticleSystemComponent).GetMethod(nameof(ParticleSystemComponent.Play)), Is.Not.Null);
        Assert.That(typeof(ParticleSystemComponent).GetMethod(nameof(ParticleSystemComponent.Restart)), Is.Not.Null);
        Assert.That(typeof(NetworkIdentityComponent).GetProperty(nameof(NetworkIdentityComponent.NetId)), Is.Not.Null);
        Assert.That(typeof(NetworkIdentityComponent).GetProperty(nameof(NetworkIdentityComponent.Prefab)), Is.Not.Null);
        Assert.That(typeof(NetworkIdentityComponent).GetMethod(nameof(NetworkIdentityComponent.MarkDirty)), Is.Not.Null);
        Assert.That(typeof(PlaneColliderComponent).GetProperty(nameof(PlaneColliderComponent.Scale)), Is.Not.Null);
        Assert.That(typeof(TextComponent).GetProperty(nameof(TextComponent.ScreenSpace)), Is.Not.Null);
        Assert.That(typeof(TextComponent).GetProperty(nameof(TextComponent.FontSize)), Is.Not.Null);
        Assert.That(typeof(AudioListenerComponent).GetProperty(nameof(AudioListenerComponent.Primary)), Is.Not.Null);
        Assert.That(typeof(AudioSourceComponent).GetProperty(nameof(AudioSourceComponent.Spatial)), Is.Not.Null);
    }

    [Test]
    public void EntityExposesNetworkLifecycleCallbacksAndRemoveComponent()
    {
        Assert.That(typeof(Entity).GetMethod(nameof(Entity.RemoveComponent)), Is.Not.Null);

        string[] nativeCallbacks =
        {
            "Internal_OnNetworkClientJoinedNative",
            "Internal_OnNetworkClientLeftNative",
            "Internal_OnNetworkConnectedNative",
            "Internal_OnNetworkDisconnectedNative",
            "Internal_OnNetworkInputNative"
        };

        foreach (string methodName in nativeCallbacks)
        {
            MethodInfo? m = typeof(Entity).GetMethod(methodName, BindingFlags.Instance | BindingFlags.NonPublic);
            Assert.That(m, Is.Not.Null, $"Missing native callback bridge Entity.{methodName}");
        }

        // Simulate native UTF-8 string marshaling into SampleNetworkBehaviour
        var script = new SampleNetworkBehaviour();
        IntPtr utf8Ptr = NativeObject.StringToUtf8("ManagedTestClient");
        try
        {
            MethodInfo joinedNative = typeof(Entity).GetMethod("Internal_OnNetworkClientJoinedNative", BindingFlags.Instance | BindingFlags.NonPublic)!;
            joinedNative.Invoke(script, new object[] { 7u, (ulong)utf8Ptr.ToInt64() });
        }
        finally
        {
            Marshal.FreeCoTaskMem(utf8Ptr);
        }

        Assert.That(script.JoinedCalled, Is.True);
        Assert.That(script.JoinedClientId, Is.EqualTo(7u));
        Assert.That(script.JoinedClientName, Is.EqualTo("ManagedTestClient"));

        MethodInfo inputNative = typeof(Entity).GetMethod("Internal_OnNetworkInputNative", BindingFlags.Instance | BindingFlags.NonPublic)!;
        inputNative.Invoke(script, new object[] { 7u, 1.0f, -0.5f, (ushort)NetInputButtons.Jump, 90.0f, 0.016f });
        Assert.That(script.InputCalled, Is.True);
        Assert.That(script.InputButtons, Is.EqualTo((ushort)NetInputButtons.Jump));
    }

    [Test]
    public void NetStaticApiHasAllServerAndClientMethods()
    {
        string[] expectedMembers =
        {
            nameof(Net.IsConnected),
            nameof(Net.IsServerRunning),
            nameof(Net.IsConnecting),
            nameof(Net.GetClientId),
            nameof(Net.StartServer),
            nameof(Net.StopServer),
            nameof(Net.Connect),
            nameof(Net.Disconnect),
            nameof(Net.SpawnEntity),
            nameof(Net.DespawnEntity),
            nameof(Net.SendInput),
            nameof(Net.SendChat),
            nameof(Net.KickClient),
            nameof(Net.GetStats),
            nameof(Net.GetServerTick),
            nameof(Net.GetClientServerTick),
            nameof(Net.GetClientCount),
            nameof(Net.GetConnectedClients),
            nameof(Net.GetChatHistory),
            nameof(Net.SetSimulationSettings)
        };

        var members = new HashSet<string>(typeof(Net).GetMembers(BindingFlags.Public | BindingFlags.Static).Select(m => m.Name));
        foreach (string expected in expectedMembers)
        {
            Assert.That(members.Contains(expected), Is.True, $"Missing Net.{expected}");
        }

        // Calling Net API without an active native HostFXR bridge should throw InvalidOperationException rather than AV
        Assert.Throws<InvalidOperationException>(() => _ = Net.IsServerRunning);
    }

    [Test]
    public void NativeApiStructsMatchExpectedSequentialLayout()
    {
        // Verify CoreNativeAPI.API and ComponentNativeAPI.API have only IntPtr sequential fields
        FieldInfo[] coreFields = typeof(CoreNativeAPI.API).GetFields(BindingFlags.Public | BindingFlags.Instance);
        Assert.That(coreFields.Length, Is.EqualTo(127));
        Assert.That(coreFields.All(f => f.FieldType == typeof(IntPtr)), Is.True);

        // Verify AssetManager_IsAssetLoaded sits immediately after AssetManager_IsAssetHandleValid (matches C++ CoreScriptGlueAPI)
        int validIdx = Array.FindIndex(coreFields, f => f.Name == nameof(CoreNativeAPI.API.AssetManager_IsAssetHandleValid));
        int loadedIdx = Array.FindIndex(coreFields, f => f.Name == nameof(CoreNativeAPI.API.AssetManager_IsAssetLoaded));
        Assert.That(loadedIdx, Is.EqualTo(validIdx + 1));

        int coreExpectedBytes = coreFields.Length * IntPtr.Size;
        Assert.That(Marshal.SizeOf<CoreNativeAPI.API>(), Is.EqualTo(coreExpectedBytes));

        FieldInfo[] compFields = typeof(ComponentNativeAPI.API).GetFields(BindingFlags.Public | BindingFlags.Instance);
        Assert.That(compFields.Length, Is.GreaterThanOrEqualTo(330));
        Assert.That(compFields.All(f => f.FieldType == typeof(IntPtr)), Is.True);

        int compExpectedBytes = compFields.Length * IntPtr.Size;
        Assert.That(Marshal.SizeOf<ComponentNativeAPI.API>(), Is.EqualTo(compExpectedBytes));
    }

    [Test]
    public void M0GameplayParityApiSurfaceExists()
    {
        Assert.That(typeof(Entity).GetMethod(nameof(Entity.TryGetComponent)), Is.Not.Null);
        Assert.That(typeof(Entity).GetMethod(nameof(Entity.GetOrAddComponent)), Is.Not.Null);
        Assert.That(typeof(Entity).GetMethod(nameof(Entity.OnTriggerEnter)), Is.Not.Null);
        Assert.That(typeof(Entity).GetMethod(nameof(Entity.OnTriggerStay)), Is.Not.Null);
        Assert.That(typeof(Entity).GetMethod(nameof(Entity.OnTriggerExit)), Is.Not.Null);
        Assert.That(typeof(Entity).GetMethod(nameof(Entity.OnTargetSpotted)), Is.Not.Null);
        Assert.That(typeof(Entity).GetMethod(nameof(Entity.OnTargetLost)), Is.Not.Null);
        Assert.That(typeof(Entity).GetMethod(nameof(Entity.OnSoundHeard)), Is.Not.Null);
        Assert.That(typeof(Collision).GetProperty(nameof(Collision.ContactPoint)), Is.Not.Null);
        Assert.That(typeof(Collision).GetProperty(nameof(Collision.ContactNormal)), Is.Not.Null);
        Assert.That(typeof(Physics).GetMethod(nameof(Physics.RaycastAll)), Is.Not.Null);
        Assert.That(typeof(Physics).GetMethod(nameof(Physics.SphereCast)), Is.Not.Null);
        Assert.That(typeof(Physics).GetMethod(nameof(Physics.OverlapSphere)), Is.Not.Null);
        Assert.That(typeof(Physics).GetMethod(nameof(Physics.OverlapBox)), Is.Not.Null);
        Assert.That(typeof(RigidbodyComponent).GetProperty(nameof(RigidbodyComponent.IsSensor)), Is.Not.Null);
        Assert.That(typeof(CharacterControllerComponent).GetProperty(nameof(CharacterControllerComponent.GroundVelocity)), Is.Not.Null);
        Assert.That(typeof(CharacterControllerComponent).GetProperty(nameof(CharacterControllerComponent.Layer)), Is.Not.Null);
        Assert.That(typeof(CharacterControllerComponent).GetProperty(nameof(CharacterControllerComponent.StickToFloorStepDown)), Is.Not.Null);
        Assert.That(typeof(Timer).GetMethod(nameof(Timer.After)), Is.Not.Null);
        Assert.That(typeof(Timer).GetMethod(nameof(Timer.Every)), Is.Not.Null);
        Assert.That(typeof(Prefab).GetMethods(BindingFlags.Public | BindingFlags.Static).Length, Is.GreaterThanOrEqualTo(2));
        Assert.That(typeof(NavMesh).GetMethod(nameof(NavMesh.FindPath)), Is.Not.Null);
        Assert.That(typeof(NavMesh).GetMethod(nameof(NavMesh.EmitNoiseStimulus)), Is.Not.Null);
        Assert.That(typeof(BT).GetMethod(nameof(BT.ReactiveSelector)), Is.Not.Null);
        Assert.That(typeof(BT).GetMethod(nameof(BT.Cooldown)), Is.Not.Null);
        Assert.That(typeof(Scene).GetProperty(nameof(Scene.TimeScale)), Is.Not.Null);
        Assert.That(typeof(Debug).GetMethod(nameof(Debug.DrawWireSphere)), Is.Not.Null);

        // M1 API surface
        Assert.That(typeof(AnimatorComponent).GetMethod(nameof(AnimatorComponent.SetTrigger)), Is.Not.Null);
        Assert.That(typeof(AnimatorComponent).GetMethod(nameof(AnimatorComponent.ResetTrigger)), Is.Not.Null);
        Assert.That(typeof(Entity).GetMethod(nameof(Entity.OnAnimNotify)), Is.Not.Null);
        Assert.That(typeof(Entity).GetMethod(nameof(Entity.OnAnimNotifyBegin)), Is.Not.Null);
        Assert.That(typeof(Entity).GetMethod(nameof(Entity.OnAnimNotifyTick)), Is.Not.Null);
        Assert.That(typeof(Entity).GetMethod(nameof(Entity.OnAnimNotifyEnd)), Is.Not.Null);
        Assert.That(typeof(CharacterControllerComponent).GetMethod(nameof(CharacterControllerComponent.RequestJump)), Is.Not.Null);
        Assert.That(typeof(CharacterControllerComponent).GetProperty(nameof(CharacterControllerComponent.CoyoteTime)), Is.Not.Null);
        Assert.That(typeof(CharacterControllerComponent).GetProperty(nameof(CharacterControllerComponent.RootMotionMode)), Is.Not.Null);
        Assert.That(typeof(EnhancedInput).GetMethod(nameof(EnhancedInput.PushContext)), Is.Not.Null);
        Assert.That(typeof(EnhancedInput).GetMethod(nameof(EnhancedInput.BindAction)), Is.Not.Null);
        Assert.That(typeof(Input).GetMethod(nameof(Input.WasKeyPressedThisFrame)), Is.Not.Null);

        // M2 API surface
        Assert.That(typeof(CameraManager).GetMethod(nameof(CameraManager.AddTrauma)), Is.Not.Null);
        Assert.That(typeof(CameraManager).GetMethod(nameof(CameraManager.AddImpulse)), Is.Not.Null);
        Assert.That(typeof(CameraManager).GetMethod(nameof(CameraManager.GetActiveVirtualCamera)), Is.Not.Null);
        Assert.That(typeof(Time).GetMethod(nameof(Time.TriggerHitStop)), Is.Not.Null);
        Assert.That(typeof(Time).GetProperty(nameof(Time.UnscaledDeltaTime)), Is.Not.Null);
        Assert.That(typeof(Time).GetProperty(nameof(Time.IsHitStopActive)), Is.Not.Null);
        Assert.That(typeof(VirtualCameraComponent).GetProperty(nameof(VirtualCameraComponent.BlendCurve)), Is.Not.Null);
        Assert.That(typeof(SpringArmComponent).GetProperty(nameof(SpringArmComponent.MinDitherDistance)), Is.Not.Null);
        Assert.That(typeof(TimeDilationComponent).GetProperty(nameof(TimeDilationComponent.Group)), Is.Not.Null);
        Assert.That(typeof(GameplayTagComponent).GetMethod(nameof(GameplayTagComponent.HasTag)), Is.Not.Null);
    }

    [Test]
    public void M2GameplayKitContractsWorkStandalone()
    {
        var tags = new GameplayTagContainer();
        tags.AddTag("State.Combat.Attacking");
        tags.AddTag("Faction.Player");
        Assert.That(tags.HasTag("State"), Is.True);
        Assert.That(tags.HasTag("State.Combat"), Is.True);
        Assert.That(tags.HasTag("State.Comb"), Is.False);
        Assert.That(tags.HasAll("State.Combat", "Faction"), Is.True);
        Assert.That(tags.HasAny("Faction.Enemy", "Faction.Player"), Is.True);
        Assert.That(tags.RemoveTag("Faction.Player"), Is.True);
        Assert.That(tags.HasTag("Faction"), Is.False);

        var hp = new HealthComponent();
        hp.Initialize(100.0f);
        bool died = false;
        hp.OnDied += _ => died = true;
        Assert.That(hp.ApplyDamage(new DamageInfo(35.0f, damageTag: "Damage.Melee")), Is.True);
        Assert.That(hp.CurrentHealth, Is.EqualTo(65.0f).Within(0.001f));
        Assert.That(hp.Heal(20.0f), Is.EqualTo(20.0f).Within(0.001f));
        Assert.That(hp.ApplyDamage(new DamageInfo(999.0f)), Is.True);
        Assert.That(hp.IsAlive, Is.False);
        Assert.That(died, Is.True);
        Assert.That(hp.ApplyDamage(new DamageInfo(10.0f)), Is.False);

        int created = 0;
        var pool = new PrefabPool<object>(() => new object(), prewarmCount: 2, onRent: _ => created++);
        Assert.That(pool.AvailableCount, Is.EqualTo(2));
        var a = pool.Rent();
        var b = pool.Rent();
        var c = pool.Rent();
        Assert.That(pool.ActiveCount, Is.EqualTo(3));
        Assert.That(created, Is.EqualTo(3));
        Assert.That(pool.Return(a), Is.True);
        Assert.That(pool.AvailableCount, Is.EqualTo(1));
        pool.ReturnAll();
        Assert.That(pool.ActiveCount, Is.EqualTo(0));
        Assert.That(pool.AvailableCount, Is.EqualTo(3));
        Assert.That(b, Is.Not.Null);
        Assert.That(c, Is.Not.Null);
    }

    [Test]
    public void M3UISpringTweenAndApiContractsWorkStandalone()
    {
        float lastVal = 0.0f;
        bool done = false;
        UITween.Clear();
        UITween.To(0.0f, 100.0f, 0.2f, UIEase.EaseOutCubic, v => lastVal = v, () => done = true);
        UITween.Update(0.1f);
        Assert.That(lastVal, Is.GreaterThan(50.0f).And.LessThan(100.0f));
        Assert.That(done, Is.False);
        UITween.Update(0.15f);
        Assert.That(lastVal, Is.EqualTo(100.0f).Within(0.001f));
        Assert.That(done, Is.True);
        Assert.That(UITween.ActiveCount, Is.EqualTo(0));

        var spring = new UISpring(100.0f, stiffness: 180.0f, damping: 24.0f);
        for (int i = 0; i < 60; i++)
            spring.Step(50.0f, 1.0f / 60.0f);
        Assert.That(spring.Value, Is.EqualTo(50.0f).Within(0.5f));

        var tilt = UISpring.ParallaxTilt2D(new Mathf.Vector2(1.0f, -1.0f), 8.0f);
        Assert.That(tilt.X, Is.EqualTo(8.0f).Within(0.001f));
        Assert.That(tilt.Y, Is.EqualTo(8.0f).Within(0.001f));

        Assert.That(typeof(UIDataModel).GetMethod(nameof(UIDataModel.Create)), Is.Not.Null);
        Assert.That(typeof(UIDataModel).GetMethod(nameof(UIDataModel.OnEvent)), Is.Not.Null);
        Assert.That(typeof(UI).GetMethod(nameof(UI.WorldToScreenEx)), Is.Not.Null);
        Assert.That(typeof(UI).GetMethod(nameof(UI.ProcessGamepadNav)), Is.Not.Null);
        Assert.That(typeof(Camera).GetMethod(nameof(Camera.WorldToScreenEx)), Is.Not.Null);
    }

    [Test]
    public void M4VfxTrailDecalAndAudioMixerContractsExist()
    {
        Assert.That(typeof(VfxEffectComponent).GetMethod(nameof(VfxEffectComponent.Play)), Is.Not.Null);
        Assert.That(typeof(VfxEffectComponent).GetMethod(nameof(VfxEffectComponent.Stop)), Is.Not.Null);
        Assert.That(typeof(VfxEffectComponent).GetMethod(nameof(VfxEffectComponent.SetDynamicInput)), Is.Not.Null);
        Assert.That(typeof(TrailRendererComponent).GetProperty(nameof(TrailRendererComponent.Emitting)), Is.Not.Null);
        Assert.That(typeof(TrailRendererComponent).GetMethod(nameof(TrailRendererComponent.Clear)), Is.Not.Null);
        Assert.That(typeof(DecalComponent).GetProperty(nameof(DecalComponent.Lifetime)), Is.Not.Null);
        Assert.That(typeof(DecalComponent).GetProperty(nameof(DecalComponent.FadeOutDuration)), Is.Not.Null);
        Assert.That(typeof(AudioReverbZoneComponent).GetProperty(nameof(AudioReverbZoneComponent.DecayTime)), Is.Not.Null);
        Assert.That(typeof(AudioMixer).GetMethod(nameof(AudioMixer.TransitionToSnapshot)), Is.Not.Null);
        Assert.That(typeof(AudioMixer).GetMethod(nameof(AudioMixer.SetBusLowPass)), Is.Not.Null);
        Assert.That(typeof(Vfx).GetMethod(nameof(Vfx.Play)), Is.Not.Null);
        Assert.That(typeof(Decal).GetMethod(nameof(Decal.Spawn)), Is.Not.Null);
    }

    [Test]
    public void M5SaveGameGameInstanceAndSceneLoaderContractsExist()
    {
        Assert.That(typeof(SaveGame).GetMethod(nameof(SaveGame.SaveSlot)), Is.Not.Null);
        Assert.That(typeof(SaveGame).GetMethod(nameof(SaveGame.LoadSlot)), Is.Not.Null);
        Assert.That(typeof(SaveGame).GetMethod(nameof(SaveGame.ListSlotsJson)), Is.Not.Null);
        Assert.That(typeof(ISaveable).GetMethod(nameof(ISaveable.CaptureState)), Is.Not.Null);
        Assert.That(typeof(ISaveable).GetMethod(nameof(ISaveable.RestoreState)), Is.Not.Null);
        Assert.That(typeof(PersistentStore).GetMethod(nameof(PersistentStore.SetString)), Is.Not.Null);
        Assert.That(typeof(PersistentStore).GetMethod(nameof(PersistentStore.GetInt)), Is.Not.Null);
        Assert.That(typeof(GameInstance).GetMethod(nameof(GameInstance.OnAfterSceneLoad)), Is.Not.Null);
        Assert.That(typeof(SceneLoader).GetMethod(nameof(SceneLoader.LoadAsync)), Is.Not.Null);
        Assert.That(typeof(SceneLoader).GetProperty(nameof(SceneLoader.Progress)), Is.Not.Null);
    }
}

