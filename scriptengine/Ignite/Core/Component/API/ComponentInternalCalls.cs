// Copyright (c) 2026 Evangelion Manuhutu

using System;
using System.Runtime.InteropServices;

namespace Ignite.Core.Component;

public static class ComponentInternalCalls
{
    private static bool s_Initialized;
    private static ComponentNativeAPI.Funcs.SceneGetScreenToWorldRayFn? s_SceneGetScreenToWorldRay;
    private static ComponentNativeAPI.Funcs.SceneRaycastFn? s_SceneRaycast;
    private static ComponentNativeAPI.Funcs.SceneGetPrimaryCameraFn? s_SceneGetPrimaryCamera;
    private static ComponentNativeAPI.Funcs.EntityHasComponentFn? s_EntityHasComponent;
    private static ComponentNativeAPI.Funcs.EntityAddComponentFn? s_EntityAddComponent;
    private static ComponentNativeAPI.Funcs.EntityFindEntityByNameFn? s_EntityFindEntityByName;
    private static ComponentNativeAPI.Funcs.EntityFindChildEntityByNameFn? s_EntityFindChildEntityByName;
    private static ComponentNativeAPI.Funcs.EntityIsParentFn? s_EntityIsParent;
    private static ComponentNativeAPI.Funcs.EntityGetParentFn? s_EntityGetParent;
    private static ComponentNativeAPI.Funcs.EntityInstantiateWithNameFn? s_EntityInstantiateWithName;
    private static ComponentNativeAPI.Funcs.EntityInstantiateFn? s_EntityInstantiate;
    private static ComponentNativeAPI.Funcs.EntityDestroyFn? s_EntityDestroy;
    private static ComponentNativeAPI.Funcs.EntitySetVisibilityFn? s_EntitySetVisibility;
    private static ComponentNativeAPI.Funcs.EntityGetVisibilityFn? s_EntityGetVisibility;
    private static ComponentNativeAPI.Funcs.EntityGetNameFn? s_EntityGetName;
    private static ComponentNativeAPI.Funcs.WidgetComponentHasButtonFn? s_WidgetComponentHasButton;
    private static ComponentNativeAPI.Funcs.WidgetComponentButtonEventFn? s_WidgetComponentAddButtonEventCallback;
    private static ComponentNativeAPI.Funcs.WidgetComponentHasNamedItemFn? s_WidgetComponentHasLabel;
    private static ComponentNativeAPI.Funcs.WidgetComponentGetStringByNameFn? s_WidgetComponentGetLabelText;
    private static ComponentNativeAPI.Funcs.WidgetComponentSetStringByNameFn? s_WidgetComponentSetLabelText;
    private static ComponentNativeAPI.Funcs.WidgetComponentGetVec4ByNameFn? s_WidgetComponentGetLabelColor;
    private static ComponentNativeAPI.Funcs.WidgetComponentSetVec4ByNameFn? s_WidgetComponentSetLabelColor;
    private static ComponentNativeAPI.Funcs.WidgetComponentGetFloatByNameFn? s_WidgetComponentGetLabelFontSize;
    private static ComponentNativeAPI.Funcs.WidgetComponentSetFloatByNameFn? s_WidgetComponentSetLabelFontSize;
    private static ComponentNativeAPI.Funcs.WidgetComponentHasNamedItemFn? s_WidgetComponentHasImage;
    private static ComponentNativeAPI.Funcs.WidgetComponentGetU64ByNameFn? s_WidgetComponentGetImageHandle;
    private static ComponentNativeAPI.Funcs.WidgetComponentSetU64ByNameFn? s_WidgetComponentSetImageHandle;
    private static ComponentNativeAPI.Funcs.WidgetComponentButtonEventFn? s_WidgetComponentRemoveButtonEventCallback;
    private static ComponentNativeAPI.Funcs.AudioSourceHasAudioFn? s_AudioSourceHasAudio;
    private static ComponentNativeAPI.Funcs.AudioSourceActionFn? s_AudioSourcePlay;
    private static ComponentNativeAPI.Funcs.AudioSourceActionFn? s_AudioSourceStop;
    private static ComponentNativeAPI.Funcs.AudioSourceActionFn? s_AudioSourcePause;
    private static ComponentNativeAPI.Funcs.AudioSourceActionFn? s_AudioSourceResume;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_AudioSourceGetVolume;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_AudioSourceSetVolume;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_AudioSourceGetPitch;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_AudioSourceSetPitch;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_AudioSourceGetPan;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_AudioSourceSetPan;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_AudioSourceGetPlayOnStart;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_AudioSourceSetPlayOnStart;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_AudioSourceGetLoop;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_AudioSourceSetLoop;
    private static ComponentNativeAPI.Funcs.AudioSourceAddReverbDspFn? s_AudioSourceAddReverbDsp;
    private static ComponentNativeAPI.Funcs.AudioSourceAddDistortionDspFn? s_AudioSourceAddDistortionDsp;
    private static ComponentNativeAPI.Funcs.AudioSourceAddChorusDspFn? s_AudioSourceAddChorusDsp;
    private static ComponentNativeAPI.Funcs.AudioSourceAddCompressorDspFn? s_AudioSourceAddCompressorDsp;
    private static ComponentNativeAPI.Funcs.AudioSourceAddDelayDspFn? s_AudioSourceAddDelayDsp;
    private static ComponentNativeAPI.Funcs.AudioSourceActionFn? s_AudioSourceClearDsps;
    private static CoreNativeAPI.Funcs.GetVector3Fn? s_TransformGetForward;
    private static CoreNativeAPI.Funcs.SetVector3Fn? s_TransformSetForward;
    private static CoreNativeAPI.Funcs.GetVector3Fn? s_TransformGetRight;
    private static CoreNativeAPI.Funcs.SetVector3Fn? s_TransformSetRight;
    private static CoreNativeAPI.Funcs.GetVector3Fn? s_TransformGetUp;
    private static CoreNativeAPI.Funcs.SetVector3Fn? s_TransformSetUp;
    private static CoreNativeAPI.Funcs.GetVector3Fn? s_TransformGetTranslation;
    private static CoreNativeAPI.Funcs.SetVector3Fn? s_TransformSetTranslation;
    private static CoreNativeAPI.Funcs.GetQuaternionFn? s_TransformGetRotation;
    private static CoreNativeAPI.Funcs.SetQuaternionFn? s_TransformSetRotation;
    private static CoreNativeAPI.Funcs.GetVector3Fn? s_TransformGetEulerAngles;
    private static CoreNativeAPI.Funcs.SetVector3Fn? s_TransformSetEulerAngles;
    private static CoreNativeAPI.Funcs.GetVector3Fn? s_TransformGetScale;
    private static CoreNativeAPI.Funcs.SetVector3Fn? s_TransformSetScale;

    private static CoreNativeAPI.Funcs.SetVector4Fn? s_Sprite2DSetColor;
    private static CoreNativeAPI.Funcs.GetVector4Fn? s_Sprite2DGetColor;
    private static CoreNativeAPI.Funcs.SetVector2Fn? s_Sprite2DSetTilingFactor;
    private static CoreNativeAPI.Funcs.GetVector2Fn? s_Sprite2DGetTilingFactor;

    private static CoreNativeAPI.Funcs.SetVector4Fn? s_Circle2DSetColor;
    private static CoreNativeAPI.Funcs.GetVector4Fn? s_Circle2DGetColor;

    private static CoreNativeAPI.Funcs.GetIntFn? s_Rigidbody2DGetType;
    private static CoreNativeAPI.Funcs.SetIntFn? s_Rigidbody2DSetType;
    private static CoreNativeAPI.Funcs.GetVector2Fn? s_Rigidbody2DGetLinearVelocity;
    private static CoreNativeAPI.Funcs.SetVector2Fn? s_Rigidbody2DSetLinearVelocity;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_Rigidbody2DGetAngularVelocity;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_Rigidbody2DSetAngularVelocity;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_Rigidbody2DGetGravityScale;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_Rigidbody2DSetGravityScale;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_Rigidbody2DGetLinearDamping;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_Rigidbody2DSetLinearDamping;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_Rigidbody2DGetAngularDamping;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_Rigidbody2DSetAngularDamping;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_Rigidbody2DGetIsAwake;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_Rigidbody2DSetIsAwake;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_Rigidbody2DGetIsEnabled;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_Rigidbody2DSetIsEnabled;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_Rigidbody2DGetIsSleepingEnabled;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_Rigidbody2DSetIsSleepingEnabled;
    private static ComponentNativeAPI.Funcs.Rigidbody2DApplyForceFn? s_Rigidbody2DApplyForce;
    private static ComponentNativeAPI.Funcs.Rigidbody2DApplyForceToCenterFn? s_Rigidbody2DApplyForceToCenter;
    private static ComponentNativeAPI.Funcs.Rigidbody2DApplyLinearImpulseFn? s_Rigidbody2DApplyLinearImpulse;
    private static ComponentNativeAPI.Funcs.Rigidbody2DApplyLinearImpulseToCenterFn? s_Rigidbody2DApplyLinearImpulseToCenter;
    private static ComponentNativeAPI.Funcs.Rigidbody2DApplyAngularImpulseFn? s_Rigidbody2DApplyAngularImpulse;
    private static ComponentNativeAPI.Funcs.Rigidbody2DApplyTorqueFn? s_Rigidbody2DApplyTorque;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_Rigidbody2DGetMass;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_Rigidbody2DGetIsBullet;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_Rigidbody2DSetIsBullet;
    private static CoreNativeAPI.Funcs.GetVector2Fn? s_BoxCollider2DGetSize;
    private static CoreNativeAPI.Funcs.SetVector2Fn? s_BoxCollider2DSetSize;
    private static CoreNativeAPI.Funcs.GetVector2Fn? s_BoxCollider2DGetOffset;
    private static CoreNativeAPI.Funcs.SetVector2Fn? s_BoxCollider2DSetOffset;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_BoxCollider2DGetRestitution;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_BoxCollider2DSetRestitution;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_BoxCollider2DGetFriction;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_BoxCollider2DSetFriction;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_BoxCollider2DGetDensity;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_BoxCollider2DSetDensity;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_BoxCollider2DGetIsSensor;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_BoxCollider2DSetIsSensor;

    private static CoreNativeAPI.Funcs.GetVector2Fn? s_CircleCollider2DGetCenter;
    private static CoreNativeAPI.Funcs.SetVector2Fn? s_CircleCollider2DSetCenter;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CircleCollider2DGetRadius;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CircleCollider2DSetRadius;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CircleCollider2DGetRestitution;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CircleCollider2DSetRestitution;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CircleCollider2DGetFriction;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CircleCollider2DSetFriction;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CircleCollider2DGetDensity;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CircleCollider2DSetDensity;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_CircleCollider2DGetIsSensor;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_CircleCollider2DSetIsSensor;

    private static CoreNativeAPI.Funcs.SetStringFn? s_TextComponentSetText;
    private static CoreNativeAPI.Funcs.GetStringFn? s_TextComponentGetText;
    private static CoreNativeAPI.Funcs.SetVector4Fn? s_TextComponentSetColor;
    private static CoreNativeAPI.Funcs.GetVector4Fn? s_TextComponentGetColor;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_TextComponentSetKerning;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_TextComponentGetKerning;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_TextComponentSetLineSpacing;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_TextComponentGetLineSpacing;

    // RigidbodyComponent (3D)
    private static CoreNativeAPI.Funcs.GetIntFn? s_RigidbodyGetType;
    private static CoreNativeAPI.Funcs.SetIntFn? s_RigidbodySetType;
    private static CoreNativeAPI.Funcs.GetIntFn? s_RigidbodyGetMotionQuality;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_RigidbodyGetUseGravity;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_RigidbodySetUseGravity;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_RigidbodyGetMass;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_RigidbodyGetGravityFactor;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_RigidbodySetGravityFactor;
    private static ComponentNativeAPI.Funcs.GetVector3VoidFn? s_RigidbodyGetLinearVelocity;
    private static ComponentNativeAPI.Funcs.SetVector3VoidFn? s_RigidbodySetLinearVelocity;
    private static ComponentNativeAPI.Funcs.GetVector3VoidFn? s_RigidbodyGetAngularVelocity;
    private static ComponentNativeAPI.Funcs.GetVector3VoidFn? s_RigidbodyGetPosition;
    private static ComponentNativeAPI.Funcs.SetVector3VoidFn? s_RigidbodySetPosition;
    private static ComponentNativeAPI.Funcs.GetQuaternionVoidFn? s_RigidbodyGetRotation;
    private static ComponentNativeAPI.Funcs.SetQuaternionVoidFn? s_RigidbodySetRotation;
    private static ComponentNativeAPI.Funcs.GetVector3VoidFn? s_RigidbodyGetCenterOfMass;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_RigidbodyIsActive;
    private static ComponentNativeAPI.Funcs.RigidbodyApplyForceFn? s_RigidbodyApplyForce;
    private static ComponentNativeAPI.Funcs.RigidbodyApplyForceToCenterFn? s_RigidbodyApplyForceToCenter;
    private static ComponentNativeAPI.Funcs.RigidbodyApplyTorqueFn? s_RigidbodyApplyTorque;
    private static ComponentNativeAPI.Funcs.RigidbodyApplyLinearImpulseFn? s_RigidbodyApplyLinearImpulse;
    private static ComponentNativeAPI.Funcs.RigidbodyApplyLinearImpulseToCenterFn? s_RigidbodyApplyLinearImpulseToCenter;
    private static ComponentNativeAPI.Funcs.RigidbodyApplyAngularImpulseFn? s_RigidbodyApplyAngularImpulse;
    private static ComponentNativeAPI.Funcs.RigidbodyActionFn? s_RigidbodyActivate;
    private static ComponentNativeAPI.Funcs.RigidbodyActionFn? s_RigidbodyDeactivate;
    private static ComponentNativeAPI.Funcs.RigidbodyMoveKinematicFn? s_RigidbodyMoveKinematic;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_RigidbodySetMass;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_RigidbodyGetLinearDamping;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_RigidbodySetLinearDamping;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_RigidbodyGetAngularDamping;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_RigidbodySetAngularDamping;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_RigidbodyGetFriction;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_RigidbodySetFriction;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_RigidbodyGetRestitution;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_RigidbodySetRestitution;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_RigidbodyGetMaxLinearVelocity;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_RigidbodySetMaxLinearVelocity;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_RigidbodyGetMaxAngularVelocity;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_RigidbodySetMaxAngularVelocity;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_RigidbodyGetApplyGyroscopicForce;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_RigidbodySetApplyGyroscopicForce;
    private static ComponentNativeAPI.Funcs.SetVector3VoidFn? s_RigidbodySetAngularVelocity;
    private static CoreNativeAPI.Funcs.GetUInt32Fn? s_RigidbodyGetLayer;
    private static CoreNativeAPI.Funcs.SetUInt32Fn? s_RigidbodySetLayer;

    // BoxColliderComponent
    private static ComponentNativeAPI.Funcs.GetVector3VoidFn? s_BoxColliderGetCenter;
    private static ComponentNativeAPI.Funcs.SetVector3VoidFn? s_BoxColliderSetCenter;
    private static ComponentNativeAPI.Funcs.GetVector3VoidFn? s_BoxColliderGetScale;
    private static ComponentNativeAPI.Funcs.SetVector3VoidFn? s_BoxColliderSetScale;

    // SphereColliderComponent
    private static ComponentNativeAPI.Funcs.GetVector3VoidFn? s_SphereColliderGetCenter;
    private static ComponentNativeAPI.Funcs.SetVector3VoidFn? s_SphereColliderSetCenter;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_SphereColliderGetRadius;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_SphereColliderSetRadius;

    // CapsuleColliderComponent
    private static ComponentNativeAPI.Funcs.GetVector3VoidFn? s_CapsuleColliderGetCenter;
    private static ComponentNativeAPI.Funcs.SetVector3VoidFn? s_CapsuleColliderSetCenter;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CapsuleColliderGetRadius;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CapsuleColliderSetRadius;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CapsuleColliderGetHeight;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CapsuleColliderSetHeight;

    // CharacterControllerComponent
    private static ComponentNativeAPI.Funcs.GetVector3VoidFn? s_CharacterControllerGetCenter;
    private static ComponentNativeAPI.Funcs.SetVector3VoidFn? s_CharacterControllerSetCenter;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CharacterControllerGetRadius;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CharacterControllerSetRadius;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CharacterControllerGetHeight;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CharacterControllerSetHeight;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CharacterControllerGetMaxStepHeight;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CharacterControllerSetMaxStepHeight;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CharacterControllerGetMaxSlopeAngle;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CharacterControllerSetMaxSlopeAngle;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CharacterControllerGetMass;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CharacterControllerSetMass;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CharacterControllerGetFriction;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CharacterControllerSetFriction;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CharacterControllerGetGravityFactor;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CharacterControllerSetGravityFactor;
    private static ComponentNativeAPI.Funcs.GetVector3VoidFn? s_CharacterControllerGetUp;
    private static ComponentNativeAPI.Funcs.SetVector3VoidFn? s_CharacterControllerSetUp;
    private static ComponentNativeAPI.Funcs.GetVector3VoidFn? s_CharacterControllerGetLinearVelocity;
    private static ComponentNativeAPI.Funcs.SetVector3VoidFn? s_CharacterControllerSetLinearVelocity;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_CharacterControllerIsOnGround;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_CharacterControllerIsSupported;
    private static ComponentNativeAPI.Funcs.GetVector3VoidFn? s_CharacterControllerGetGroundNormal;
    private static ComponentNativeAPI.Funcs.CharacterControllerMoveFn? s_CharacterControllerMove;
    private static ComponentNativeAPI.Funcs.GetVector3VoidFn? s_CharacterControllerGetPosition;
    private static ComponentNativeAPI.Funcs.SetVector3VoidFn? s_CharacterControllerSetPosition;
    private static ComponentNativeAPI.Funcs.GetQuaternionVoidFn? s_CharacterControllerGetRotation;
    private static ComponentNativeAPI.Funcs.SetQuaternionVoidFn? s_CharacterControllerSetRotation;

    // AnimatorComponent
    private static ComponentNativeAPI.Funcs.AnimatorSetFloatFn? s_AnimatorSetFloat;
    private static ComponentNativeAPI.Funcs.AnimatorGetFloatFn? s_AnimatorGetFloat;
    private static ComponentNativeAPI.Funcs.AnimatorSetIntFn? s_AnimatorSetInt;
    private static ComponentNativeAPI.Funcs.AnimatorGetIntFn? s_AnimatorGetInt;
    private static ComponentNativeAPI.Funcs.AnimatorSetBoolFn? s_AnimatorSetBool;
    private static ComponentNativeAPI.Funcs.AnimatorGetBoolFn? s_AnimatorGetBool;
    private static ComponentNativeAPI.Funcs.AnimatorSetStringFn? s_AnimatorSetString;
    private static ComponentNativeAPI.Funcs.AnimatorGetStringFn? s_AnimatorGetString;
    private static ComponentNativeAPI.Funcs.AnimatorSetStateFn? s_AnimatorSetState;
    private static ComponentNativeAPI.Funcs.AnimatorGetCurrentStateNameFn? s_AnimatorGetCurrentStateName;

    private static ComponentNativeAPI.Funcs.EntityAddComponentFn? s_EntityRemoveComponent;

    // RenderingComponent
    private static CoreNativeAPI.Funcs.GetBoolFn? s_RenderingGetVisible;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_RenderingSetVisible;

    // CameraComponent
    private static CoreNativeAPI.Funcs.GetBoolFn? s_CameraGetPrimary;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_CameraSetPrimary;
    private static CoreNativeAPI.Funcs.GetIntFn? s_CameraGetProjectionType;
    private static CoreNativeAPI.Funcs.SetIntFn? s_CameraSetProjectionType;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CameraGetFov;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CameraSetFov;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CameraGetOrthoSize;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CameraSetOrthoSize;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CameraGetNearClip;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CameraSetNearClip;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CameraGetFarClip;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CameraSetFarClip;
    private static CoreNativeAPI.Funcs.GetIntFn? s_CameraGetAspectRatioPreset;
    private static CoreNativeAPI.Funcs.SetIntFn? s_CameraSetAspectRatioPreset;

    // DirectionalLightComponent
    private static CoreNativeAPI.Funcs.GetVector4Fn? s_DirLightGetColor;
    private static CoreNativeAPI.Funcs.SetVector4Fn? s_DirLightSetColor;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_DirLightGetIntensity;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_DirLightSetIntensity;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_DirLightGetAngularRadius;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_DirLightSetAngularRadius;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_DirLightGetShadowStrength;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_DirLightSetShadowStrength;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_DirLightGetShadowDistance;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_DirLightSetShadowDistance;
    private static CoreNativeAPI.Funcs.GetIntFn? s_DirLightGetShadowResolution;
    private static CoreNativeAPI.Funcs.SetIntFn? s_DirLightSetShadowResolution;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_DirLightGetCascadeShadow;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_DirLightSetCascadeShadow;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_DirLightGetSoftShadows;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_DirLightSetSoftShadows;

    // PointLightComponent
    private static CoreNativeAPI.Funcs.GetVector4Fn? s_PointLightGetColor;
    private static CoreNativeAPI.Funcs.SetVector4Fn? s_PointLightSetColor;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_PointLightGetIntensity;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_PointLightSetIntensity;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_PointLightGetRange;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_PointLightSetRange;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_PointLightGetEnabled;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_PointLightSetEnabled;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_PointLightGetConstantAttenuation;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_PointLightSetConstantAttenuation;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_PointLightGetLinearAttenuation;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_PointLightSetLinearAttenuation;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_PointLightGetQuadraticAttenuation;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_PointLightSetQuadraticAttenuation;

    // SpotLightComponent
    private static CoreNativeAPI.Funcs.GetVector4Fn? s_SpotLightGetColor;
    private static CoreNativeAPI.Funcs.SetVector4Fn? s_SpotLightSetColor;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_SpotLightGetIntensity;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_SpotLightSetIntensity;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_SpotLightGetRange;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_SpotLightSetRange;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_SpotLightGetEnabled;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_SpotLightSetEnabled;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_SpotLightGetInnerConeAngle;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_SpotLightSetInnerConeAngle;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_SpotLightGetOuterConeAngle;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_SpotLightSetOuterConeAngle;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_SpotLightGetConstantAttenuation;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_SpotLightSetConstantAttenuation;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_SpotLightGetLinearAttenuation;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_SpotLightSetLinearAttenuation;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_SpotLightGetQuadraticAttenuation;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_SpotLightSetQuadraticAttenuation;

    // PointLight2DComponent
    private static CoreNativeAPI.Funcs.GetVector4Fn? s_PointLight2DGetColor;
    private static CoreNativeAPI.Funcs.SetVector4Fn? s_PointLight2DSetColor;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_PointLight2DGetRadius;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_PointLight2DSetRadius;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_PointLight2DGetIntensity;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_PointLight2DSetIntensity;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_PointLight2DGetEnabled;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_PointLight2DSetEnabled;

    // StaticMeshComponent
    private static ComponentNativeAPI.Funcs.GetUInt64Fn? s_StaticMeshGetMeshHandle;
    private static ComponentNativeAPI.Funcs.SetUInt64Fn? s_StaticMeshSetMeshHandle;
    private static ComponentNativeAPI.Funcs.StaticMeshSetOverrideMaterialFn? s_StaticMeshSetOverrideMaterial;
    private static ComponentNativeAPI.Funcs.StaticMeshGetOverrideMaterialFn? s_StaticMeshGetOverrideMaterial;

    // WorldEnvironmentComponent
    private static CoreNativeAPI.Funcs.GetFloatFn? s_WorldEnvGetExposure;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_WorldEnvSetExposure;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_WorldEnvGetGamma;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_WorldEnvSetGamma;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_WorldEnvGetAmbient;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_WorldEnvSetAmbient;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_WorldEnvGetEnableIBL;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_WorldEnvSetEnableIBL;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_WorldEnvGetFogDensity;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_WorldEnvSetFogDensity;
    private static CoreNativeAPI.Funcs.GetVector4Fn? s_WorldEnvGetFogColor;
    private static CoreNativeAPI.Funcs.SetVector4Fn? s_WorldEnvSetFogColor;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_WorldEnvGetFogStart;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_WorldEnvSetFogStart;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_WorldEnvGetFogEnd;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_WorldEnvSetFogEnd;
    private static ComponentNativeAPI.Funcs.RigidbodyActionFn? s_WorldEnvMarkDirty;

    // ParticleSystemComponent
    private static CoreNativeAPI.Funcs.GetBoolFn? s_ParticleGetIsPlaying;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_ParticleSetIsPlaying;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_ParticleGetEmissionRate;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_ParticleSetEmissionRate;
    private static CoreNativeAPI.Funcs.GetUInt32Fn? s_ParticleGetMaxParticles;
    private static CoreNativeAPI.Funcs.SetUInt32Fn? s_ParticleSetMaxParticles;
    private static CoreNativeAPI.Funcs.GetVector4Fn? s_ParticleGetStartColor;
    private static CoreNativeAPI.Funcs.SetVector4Fn? s_ParticleSetStartColor;
    private static CoreNativeAPI.Funcs.GetVector4Fn? s_ParticleGetEndColor;
    private static CoreNativeAPI.Funcs.SetVector4Fn? s_ParticleSetEndColor;
    private static CoreNativeAPI.Funcs.GetVector2Fn? s_ParticleGetStartSize;
    private static CoreNativeAPI.Funcs.SetVector2Fn? s_ParticleSetStartSize;
    private static CoreNativeAPI.Funcs.GetVector2Fn? s_ParticleGetEndSize;
    private static CoreNativeAPI.Funcs.SetVector2Fn? s_ParticleSetEndSize;
    private static ComponentNativeAPI.Funcs.RigidbodyActionFn? s_ParticlePlay;
    private static ComponentNativeAPI.Funcs.RigidbodyActionFn? s_ParticleStop;
    private static ComponentNativeAPI.Funcs.RigidbodyActionFn? s_ParticleRestart;
    private static CoreNativeAPI.Funcs.SetIntFn? s_ParticleSetPreset;

    // NetworkIdentityComponent
    private static ComponentNativeAPI.Funcs.GetUInt64Fn? s_NetIdGetNetId;
    private static CoreNativeAPI.Funcs.GetUInt32Fn? s_NetIdGetOwnerClient;
    private static CoreNativeAPI.Funcs.SetUInt32Fn? s_NetIdSetOwnerClient;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_NetIdGetIsLocalPlayer;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_NetIdSetIsLocalPlayer;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_NetIdGetReplicate;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_NetIdSetReplicate;
    private static CoreNativeAPI.Funcs.GetStringFn? s_NetIdGetPrefab;
    private static CoreNativeAPI.Funcs.SetStringFn? s_NetIdSetPrefab;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_NetIdGetReplicatedMovementSpeed;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_NetIdSetReplicatedMovementSpeed;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_NetIdGetReplicatedIsGrounded;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_NetIdSetReplicatedIsGrounded;
    private static CoreNativeAPI.Funcs.GetUInt32Fn? s_NetIdGetSyncComponentsMask;
    private static CoreNativeAPI.Funcs.SetUInt32Fn? s_NetIdSetSyncComponentsMask;
    private static CoreNativeAPI.Funcs.SetUInt32Fn? s_NetIdMarkDirty;

    // PlaneColliderComponent
    private static ComponentNativeAPI.Funcs.GetVector3VoidFn? s_PlaneColliderGetCenter;
    private static ComponentNativeAPI.Funcs.SetVector3VoidFn? s_PlaneColliderSetCenter;
    private static ComponentNativeAPI.Funcs.GetVector3VoidFn? s_PlaneColliderGetScale;
    private static ComponentNativeAPI.Funcs.SetVector3VoidFn? s_PlaneColliderSetScale;

    // TextComponent extensions
    private static CoreNativeAPI.Funcs.GetFloatFn? s_TextComponentGetFontSize;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_TextComponentSetFontSize;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_TextComponentGetScreenSpace;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_TextComponentSetScreenSpace;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_TextComponentGetBillboard;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_TextComponentSetBillboard;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_TextComponentGetCenterAlign;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_TextComponentSetCenterAlign;

    // WidgetComponent extensions
    private static CoreNativeAPI.Funcs.GetBoolFn? s_WidgetGetCanvasEnabled;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_WidgetSetCanvasEnabled;
    private static ComponentNativeAPI.Funcs.WidgetComponentHasNamedItemFn? s_WidgetHasItem;
    private static ComponentNativeAPI.Funcs.WidgetComponentGetBoolByNameFn? s_WidgetGetItemVisible;
    private static ComponentNativeAPI.Funcs.WidgetComponentSetBoolByNameFn? s_WidgetSetItemVisible;
    private static ComponentNativeAPI.Funcs.WidgetComponentGetVec4ByNameFn? s_WidgetGetItemBgColor;
    private static ComponentNativeAPI.Funcs.WidgetComponentSetVec4ByNameFn? s_WidgetSetItemBgColor;
    private static ComponentNativeAPI.Funcs.WidgetComponentGetVec4ByNameFn? s_WidgetGetItemBorderColor;
    private static ComponentNativeAPI.Funcs.WidgetComponentSetVec4ByNameFn? s_WidgetSetItemBorderColor;
    private static ComponentNativeAPI.Funcs.WidgetComponentGetFloatByNameFn? s_WidgetGetItemOpacity;
    private static ComponentNativeAPI.Funcs.WidgetComponentSetFloatByNameFn? s_WidgetSetItemOpacity;
    private static ComponentNativeAPI.Funcs.WidgetComponentGetVec2ByNameFn? s_WidgetGetItemSize;
    private static ComponentNativeAPI.Funcs.WidgetComponentSetVec2ByNameFn? s_WidgetSetItemSize;
    private static ComponentNativeAPI.Funcs.WidgetComponentGetVec2ByNameFn? s_WidgetGetItemPosition;
    private static ComponentNativeAPI.Funcs.WidgetComponentSetVec2ByNameFn? s_WidgetSetItemPosition;
    private static ComponentNativeAPI.Funcs.WidgetComponentGetStringByNameFn? s_WidgetGetButtonText;
    private static ComponentNativeAPI.Funcs.WidgetComponentSetStringByNameFn? s_WidgetSetButtonText;
    private static ComponentNativeAPI.Funcs.WidgetComponentGetBoolByNameFn? s_WidgetGetButtonInteractable;
    private static ComponentNativeAPI.Funcs.WidgetComponentSetBoolByNameFn? s_WidgetSetButtonInteractable;
    private static ComponentNativeAPI.Funcs.WidgetComponentGetBoolByNameFn? s_WidgetIsButtonHovered;
    private static ComponentNativeAPI.Funcs.WidgetComponentSetButtonColorsFn? s_WidgetSetButtonColors;

    // AudioListenerComponent & AudioSourceComponent 3D extensions
    private static CoreNativeAPI.Funcs.GetBoolFn? s_AudioListenerGetEnabled;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_AudioListenerSetEnabled;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_AudioListenerGetPrimary;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_AudioListenerSetPrimary;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_AudioListenerGetDopplerScale;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_AudioListenerSetDopplerScale;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_AudioListenerGetDistanceFactor;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_AudioListenerSetDistanceFactor;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_AudioListenerGetRolloffScale;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_AudioListenerSetRolloffScale;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_AudioSourceGetSpatial;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_AudioSourceSetSpatial;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_AudioSourceGetMinDistance;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_AudioSourceSetMinDistance;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_AudioSourceGetMaxDistance;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_AudioSourceSetMaxDistance;

    // M0.2 / M0.3 Parity Fields
    private static ComponentNativeAPI.Funcs.SceneRaycastAllFn? s_SceneRaycastAll;
    private static ComponentNativeAPI.Funcs.SceneSphereCastFn? s_SceneSphereCast;
    private static ComponentNativeAPI.Funcs.SceneOverlapSphereFn? s_SceneOverlapSphere;
    private static ComponentNativeAPI.Funcs.SceneOverlapBoxFn? s_SceneOverlapBox;
    private static ComponentNativeAPI.Funcs.InstantiatePrefabByHandleFn? s_InstantiatePrefabByHandle;
    private static ComponentNativeAPI.Funcs.InstantiatePrefabByPathFn? s_InstantiatePrefabByPath;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_RigidbodyGetIsSensor;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_RigidbodySetIsSensor;
    private static CoreNativeAPI.Funcs.GetVector3Fn? s_CCGetGroundVelocity;
    private static CoreNativeAPI.Funcs.GetUInt32Fn? s_CCGetLayer;
    private static CoreNativeAPI.Funcs.SetUInt32Fn? s_CCSetLayer;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CCGetStickToFloor;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CCSetStickToFloor;
    private static CoreNativeAPI.Funcs.SetVector3Fn? s_NavAgentSetTarget;
    private static ComponentNativeAPI.Funcs.ActionEntityFn? s_NavAgentClearTarget;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_NavAgentGetMaxSpeed;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_NavAgentSetMaxSpeed;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_NavAgentGetRemainingDistance;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_NavAgentGetHasTarget;
    private static CoreNativeAPI.Funcs.GetVector3Fn? s_NavAgentGetVelocity;
    private static CoreNativeAPI.Funcs.GetVector3Fn? s_NavAgentGetDesiredVelocity;
    private static CoreNativeAPI.Funcs.GetIntFn? s_NavAgentGetFacingMode;
    private static CoreNativeAPI.Funcs.SetIntFn? s_NavAgentSetFacingMode;
    private static CoreNativeAPI.Funcs.GetVector3Fn? s_NavAgentGetFaceTarget;
    private static CoreNativeAPI.Funcs.SetVector3Fn? s_NavAgentSetFaceTarget;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_NavAgentGetWasStuck;
    private static CoreNativeAPI.Funcs.GetStringFn? s_BTGetTreeName;
    private static CoreNativeAPI.Funcs.SetStringFn? s_BTSetTreeName;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_BTGetEnabled;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_BTSetEnabled;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_BTGetTickInterval;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_BTSetTickInterval;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_BTGetSightRange;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_BTSetSightRange;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_BTGetSightHalfAngle;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_BTSetSightHalfAngle;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_BTGetHearingRange;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_BTSetHearingRange;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_BTGetCanSeeTarget;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_BTGetHasAlert;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_BTGetHasHeardSound;
    private static CoreNativeAPI.Funcs.GetVector3Fn? s_BTGetLastKnownTargetPos;
    private static CoreNativeAPI.Funcs.GetVector3Fn? s_BTGetLastHeardPos;
    private static ComponentNativeAPI.Funcs.GetUInt64Fn? s_BTGetPerceivedTargetUUID;
    private static ComponentNativeAPI.Funcs.EntitySetVec3FloatFn? s_BTNotifySound;
    private static ComponentNativeAPI.Funcs.EntitySetKeyBoolFn? s_BTSetBBBool;
    private static ComponentNativeAPI.Funcs.EntityGetKeyBoolFn? s_BTGetBBBool;
    private static ComponentNativeAPI.Funcs.EntitySetKeyIntFn? s_BTSetBBInt;
    private static ComponentNativeAPI.Funcs.EntityGetKeyIntFn? s_BTGetBBInt;
    private static ComponentNativeAPI.Funcs.EntitySetKeyFloatFn? s_BTSetBBFloat;
    private static ComponentNativeAPI.Funcs.EntityGetKeyFloatFn? s_BTGetBBFloat;
    private static ComponentNativeAPI.Funcs.EntitySetKeyVec3Fn? s_BTSetBBVec3;
    private static ComponentNativeAPI.Funcs.EntityGetKeyVec3Fn? s_BTGetBBVec3;
    private static ComponentNativeAPI.Funcs.EntitySetKeyStringFn? s_BTSetBBString;
    private static ComponentNativeAPI.Funcs.EntityGetKeyStringFn? s_BTGetBBString;
    private static ComponentNativeAPI.Funcs.EntitySetKeyU64Fn? s_BTSetBBUInt64;
    private static ComponentNativeAPI.Funcs.EntityGetKeyU64Fn? s_BTGetBBUInt64;
    private static ComponentNativeAPI.Funcs.ActionEntityFn? s_BTReset;
    private static ComponentNativeAPI.Funcs.SetUInt64Fn? s_BTSetRootNode;
    private static ComponentNativeAPI.Funcs.BTSetManagedNodeCallbackFn? s_BTSetManagedNodeCallback;
    private static ComponentNativeAPI.Funcs.BTCreateCompositeNodeFn? s_BTCreateCompositeNode;
    private static ComponentNativeAPI.Funcs.BTCreateDecoratorNodeFn? s_BTCreateDecoratorNode;
    private static ComponentNativeAPI.Funcs.BTCreateWaitNodeFn? s_BTCreateWaitNode;
    private static ComponentNativeAPI.Funcs.BTCreateLeafNodeFn? s_BTCreateLeafNode;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_RagdollGetActive;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_RagdollSetActive;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_RagdollGetBlendWeight;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_RagdollSetBlendWeight;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_RagdollGetTotalMass;
    private static ComponentNativeAPI.Funcs.RagdollAddImpulseFn? s_RagdollAddImpulse;
    private static ComponentNativeAPI.Funcs.RagdollAddImpulseAtPosFn? s_RagdollAddImpulseAtPosition;
    private static CoreNativeAPI.Funcs.GetVector3Fn? s_RagdollGetHipsPosition;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_RagdollGetAverageSpeed;
    private static ComponentNativeAPI.Funcs.RagdollIsSettledFn? s_RagdollIsSettled;
    private static ComponentNativeAPI.Funcs.EntityBoolQueryFn? s_RagdollIsFaceUp;
    private static ComponentNativeAPI.Funcs.PlayMontageFn? s_SkelPlayMontage;
    private static ComponentNativeAPI.Funcs.StopMontageFn? s_SkelStopMontage;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_SkelGetFootIKEnabled;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_SkelSetFootIKEnabled;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_SkelGetFootIKWeight;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_SkelSetFootIKWeight;
    private static CoreNativeAPI.Funcs.GetBoolFn? s_SkelGetLookAtEnabled;
    private static CoreNativeAPI.Funcs.SetBoolFn? s_SkelSetLookAtEnabled;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_SkelGetLookAtWeight;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_SkelSetLookAtWeight;
    private static CoreNativeAPI.Funcs.GetVector3Fn? s_SkelGetLookAtTarget;
    private static CoreNativeAPI.Funcs.SetVector3Fn? s_SkelSetLookAtTarget;
    private static ComponentNativeAPI.Funcs.EntityBoolQueryFn? s_SkelGetHasRootMotion;
    private static CoreNativeAPI.Funcs.GetVector3Fn? s_SkelGetRootMotionDelta;
    private static ComponentNativeAPI.Funcs.GetSocketWorldTransformFn? s_SkelGetSocketWorldTransform;

    // M1.1 Animator Trigger & M1.3 CharacterController Action Feel
    private static ComponentNativeAPI.Funcs.AnimatorSetTriggerFn? s_AnimSetTrigger;
    private static ComponentNativeAPI.Funcs.AnimatorResetTriggerFn? s_AnimResetTrigger;
    private static ComponentNativeAPI.Funcs.EntityReturnIntFn? s_CCGetGroundState;
    private static ComponentNativeAPI.Funcs.EntityPassFloatFn? s_CCRequestJump;
    private static ComponentNativeAPI.Funcs.EntityBoolQueryFn? s_CCCanJump;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CCGetCoyoteTime;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CCSetCoyoteTime;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CCGetJumpBufferTime;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CCSetJumpBufferTime;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CCGetAirControlFactor;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CCSetAirControlFactor;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_CCGetSlopeSlideSpeed;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_CCSetSlopeSlideSpeed;
    private static ComponentNativeAPI.Funcs.EntityReturnIntFn? s_CCGetRootMotionMode;
    private static ComponentNativeAPI.Funcs.EntitySetIntFn? s_CCSetRootMotionMode;

    // M2 VirtualCamera, SpringArm, TimeDilation, GameplayTag
    private static ComponentNativeAPI.Funcs.EntityReturnIntFn? s_VCamGetPriority;
    private static ComponentNativeAPI.Funcs.EntitySetIntFn? s_VCamSetPriority;
    private static ComponentNativeAPI.Funcs.EntityBoolQueryFn? s_VCamGetActive;
    private static ComponentNativeAPI.Funcs.EntitySetBoolFn? s_VCamSetActive;
    private static ComponentNativeAPI.Funcs.EntityReturnIntFn? s_VCamGetMode;
    private static ComponentNativeAPI.Funcs.EntitySetIntFn? s_VCamSetMode;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_VCamGetFov;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_VCamSetFov;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_VCamGetDynamicFovOffset;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_VCamSetDynamicFovOffset;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_VCamGetBlendDuration;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_VCamSetBlendDuration;
    private static ComponentNativeAPI.Funcs.EntityReturnIntFn? s_VCamGetBlendCurve;
    private static ComponentNativeAPI.Funcs.EntitySetIntFn? s_VCamSetBlendCurve;
    private static ComponentNativeAPI.Funcs.EntityReturnU64Fn? s_VCamGetFollowTarget;
    private static ComponentNativeAPI.Funcs.EntitySetU64Fn? s_VCamSetFollowTarget;
    private static ComponentNativeAPI.Funcs.EntityReturnU64Fn? s_VCamGetLookAtTarget;
    private static ComponentNativeAPI.Funcs.EntitySetU64Fn? s_VCamSetLookAtTarget;
    private static CoreNativeAPI.Funcs.GetVector3Fn? s_VCamGetFollowOffset;
    private static CoreNativeAPI.Funcs.SetVector3Fn? s_VCamSetFollowOffset;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_VCamGetYaw;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_VCamSetYaw;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_VCamGetPitch;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_VCamSetPitch;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_VCamGetDamping;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_VCamSetDamping;

    private static CoreNativeAPI.Funcs.GetFloatFn? s_SpringGetTargetLen;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_SpringSetTargetLen;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_SpringGetCurrentLen;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_SpringGetProbeRadius;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_SpringSetProbeRadius;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_SpringGetPullInSpeed;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_SpringSetPullInSpeed;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_SpringGetEaseOutSpeed;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_SpringSetEaseOutSpeed;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_SpringGetMinDitherDist;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_SpringSetMinDitherDist;
    private static CoreNativeAPI.Funcs.GetVector3Fn? s_SpringGetSocketOffset;
    private static CoreNativeAPI.Funcs.SetVector3Fn? s_SpringSetSocketOffset;

    private static CoreNativeAPI.Funcs.GetFloatFn? s_TDGetScale;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_TDSetScale;
    private static ComponentNativeAPI.Funcs.EntityReturnIntFn? s_TDGetGroup;
    private static ComponentNativeAPI.Funcs.EntitySetIntFn? s_TDSetGroup;

    private static ComponentNativeAPI.Funcs.EntityStrFn? s_TagAdd;
    private static ComponentNativeAPI.Funcs.EntityStrFn? s_TagRemove;
    private static ComponentNativeAPI.Funcs.EntityVoidFn? s_TagClear;
    private static ComponentNativeAPI.Funcs.EntityStrBoolFn? s_TagHas;
    private static CoreNativeAPI.Funcs.GetStringFn? s_TagGetCsv;
    private static ComponentNativeAPI.Funcs.EntityReturnU64Fn? s_VfxGetHandle;
    private static ComponentNativeAPI.Funcs.EntitySetU64Fn? s_VfxSetHandle;
    private static ComponentNativeAPI.Funcs.EntityVoidFn? s_VfxPlay;
    private static ComponentNativeAPI.Funcs.EntityVoidFn? s_VfxStop;
    private static ComponentNativeAPI.Funcs.EntityBoolQueryFn? s_VfxIsPlaying;
    private static ComponentNativeAPI.Funcs.EntityBoolQueryFn? s_VfxGetLoop;
    private static ComponentNativeAPI.Funcs.EntitySetBoolFn? s_VfxSetLoop;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_VfxGetSpeed;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_VfxSetSpeed;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_VfxGetScale;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_VfxSetScale;
    private static ComponentNativeAPI.Funcs.EntityIntFloatFn? s_VfxSetDynInput;

    private static ComponentNativeAPI.Funcs.EntityBoolQueryFn? s_TrailGetEmitting;
    private static ComponentNativeAPI.Funcs.EntitySetBoolFn? s_TrailSetEmitting;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_TrailGetLifetime;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_TrailSetLifetime;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_TrailGetStartWidth;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_TrailSetStartWidth;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_TrailGetEndWidth;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_TrailSetEndWidth;
    private static ComponentNativeAPI.Funcs.EntityVoidFn? s_TrailClear;

    private static CoreNativeAPI.Funcs.GetFloatFn? s_DecalGetOpacity;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_DecalSetOpacity;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_DecalGetLifetime;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_DecalSetLifetime;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_DecalGetFadeOut;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_DecalSetFadeOut;

    private static ComponentNativeAPI.Funcs.EntityBoolQueryFn? s_RevGetEnabled;
    private static ComponentNativeAPI.Funcs.EntitySetBoolFn? s_RevSetEnabled;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_RevGetMinDist;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_RevSetMinDist;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_RevGetMaxDist;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_RevSetMaxDist;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_RevGetDecay;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_RevSetDecay;
    private static CoreNativeAPI.Funcs.GetFloatFn? s_RevGetWet;
    private static CoreNativeAPI.Funcs.SetFloatFn? s_RevSetWet;

    public static void Initialize(ulong apiPtr)
    {
        if (apiPtr == 0)
            throw new ArgumentException("Invalid internal calls API pointer", nameof(apiPtr));

        ComponentNativeAPI.API api = Marshal.PtrToStructure<ComponentNativeAPI.API>((IntPtr)apiPtr);
        s_SceneGetScreenToWorldRay = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.SceneGetScreenToWorldRayFn>(api.Scene_GetScreenToWorldRay);
        s_SceneRaycast = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.SceneRaycastFn>(api.Scene_Raycast);
        s_SceneGetPrimaryCamera = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.SceneGetPrimaryCameraFn>(api.Scene_GetPrimaryCamera);
        s_EntityHasComponent = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.EntityHasComponentFn>(api.Entity_HasComponent);
        s_EntityAddComponent = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.EntityAddComponentFn>(api.Entity_AddComponent);
        s_EntityFindEntityByName = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.EntityFindEntityByNameFn>(api.Entity_FindEntityByName);
        s_EntityFindChildEntityByName = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.EntityFindChildEntityByNameFn>(api.Entity_FindChildEntityByName);
        s_EntityIsParent = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.EntityIsParentFn>(api.Entity_IsParent);
        s_EntityGetParent = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.EntityGetParentFn>(api.Entity_GetParent);
        s_EntityInstantiateWithName = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.EntityInstantiateWithNameFn>(api.Entity_InstantiateWithName);
        s_EntityInstantiate = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.EntityInstantiateFn>(api.Entity_Instantiate);
        s_EntityDestroy = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.EntityDestroyFn>(api.Entity_Destroy);
        s_EntitySetVisibility = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.EntitySetVisibilityFn>(api.Entity_SetVisibility);
        s_EntityGetVisibility = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.EntityGetVisibilityFn>(api.Entity_GetVisibility);
        s_EntityGetName = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.EntityGetNameFn>(api.Entity_GetName);
        s_WidgetComponentHasButton = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.WidgetComponentHasButtonFn>(api.WidgetComponent_HasButton);
        s_WidgetComponentAddButtonEventCallback = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.WidgetComponentButtonEventFn>(api.WidgetComponent_AddButtonEventCallback);
        s_WidgetComponentHasLabel = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.WidgetComponentHasNamedItemFn>(api.WidgetComponent_HasLabel);
        s_WidgetComponentGetLabelText = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.WidgetComponentGetStringByNameFn>(api.WidgetComponent_GetLabelText);
        s_WidgetComponentSetLabelText = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.WidgetComponentSetStringByNameFn>(api.WidgetComponent_SetLabelText);
        s_WidgetComponentGetLabelColor = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.WidgetComponentGetVec4ByNameFn>(api.WidgetComponent_GetLabelColor);
        s_WidgetComponentSetLabelColor = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.WidgetComponentSetVec4ByNameFn>(api.WidgetComponent_SetLabelColor);
        s_WidgetComponentGetLabelFontSize = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.WidgetComponentGetFloatByNameFn>(api.WidgetComponent_GetLabelFontSize);
        s_WidgetComponentSetLabelFontSize = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.WidgetComponentSetFloatByNameFn>(api.WidgetComponent_SetLabelFontSize);
        s_WidgetComponentHasImage = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.WidgetComponentHasNamedItemFn>(api.WidgetComponent_HasImage);
        s_WidgetComponentGetImageHandle = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.WidgetComponentGetU64ByNameFn>(api.WidgetComponent_GetImageHandle);
        s_WidgetComponentSetImageHandle = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.WidgetComponentSetU64ByNameFn>(api.WidgetComponent_SetImageHandle); s_WidgetComponentRemoveButtonEventCallback = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.WidgetComponentButtonEventFn>(api.WidgetComponent_RemoveButtonEventCallback);
        s_AudioSourceHasAudio = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AudioSourceHasAudioFn>(api.AudioSourceComponent_HasAudio);
        s_AudioSourcePlay = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AudioSourceActionFn>(api.AudioSourceComponent_Play);
        s_AudioSourceStop = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AudioSourceActionFn>(api.AudioSourceComponent_Stop);
        s_AudioSourcePause = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AudioSourceActionFn>(api.AudioSourceComponent_Pause);
        s_AudioSourceResume = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AudioSourceActionFn>(api.AudioSourceComponent_Resume);
        s_AudioSourceGetVolume = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.AudioSourceComponent_GetVolume);
        s_AudioSourceSetVolume = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.AudioSourceComponent_SetVolume);
        s_AudioSourceGetPitch = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.AudioSourceComponent_GetPitch);
        s_AudioSourceSetPitch = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.AudioSourceComponent_SetPitch);
        s_AudioSourceGetPan = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.AudioSourceComponent_GetPan);
        s_AudioSourceSetPan = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.AudioSourceComponent_SetPan);
        s_AudioSourceGetPlayOnStart = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetBoolFn>(api.AudioSourceComponent_GetPlayOnStart);
        s_AudioSourceSetPlayOnStart = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetBoolFn>(api.AudioSourceComponent_SetPlayOnStart);
        s_AudioSourceGetLoop = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetBoolFn>(api.AudioSourceComponent_GetLoop);
        s_AudioSourceSetLoop = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetBoolFn>(api.AudioSourceComponent_SetLoop);
        s_AudioSourceAddReverbDsp = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AudioSourceAddReverbDspFn>(api.AudioSourceComponent_AddReverbDSP);
        s_AudioSourceAddDistortionDsp = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AudioSourceAddDistortionDspFn>(api.AudioSourceComponent_AddDistortionDSP);
        s_AudioSourceAddChorusDsp = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AudioSourceAddChorusDspFn>(api.AudioSourceComponent_AddChorusDSP);
        s_AudioSourceAddCompressorDsp = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AudioSourceAddCompressorDspFn>(api.AudioSourceComponent_AddCompressorDSP);
        s_AudioSourceAddDelayDsp = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AudioSourceAddDelayDspFn>(api.AudioSourceComponent_AddDelayDSP);
        s_AudioSourceClearDsps = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AudioSourceActionFn>(api.AudioSourceComponent_ClearDSPs);

        s_TransformGetForward = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetVector3Fn>(api.TransformComponent_GetForward);
        s_TransformSetForward = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetVector3Fn>(api.TransformComponent_SetForward);
        s_TransformGetRight = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetVector3Fn>(api.TransformComponent_GetRight);
        s_TransformSetRight = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetVector3Fn>(api.TransformComponent_SetRight);
        s_TransformGetUp = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetVector3Fn>(api.TransformComponent_GetUp);
        s_TransformSetUp = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetVector3Fn>(api.TransformComponent_SetUp);
        s_TransformGetTranslation = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetVector3Fn>(api.TransformComponent_GetTranslation);
        s_TransformSetTranslation = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetVector3Fn>(api.TransformComponent_SetTranslation);
        s_TransformGetRotation = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetQuaternionFn>(api.TransformComponent_GetRotation);
        s_TransformSetRotation = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetQuaternionFn>(api.TransformComponent_SetRotation);
        s_TransformGetEulerAngles = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetVector3Fn>(api.TransformComponent_GetEulerAngles);
        s_TransformSetEulerAngles = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetVector3Fn>(api.TransformComponent_SetEulerAngles);
        s_TransformGetScale = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetVector3Fn>(api.TransformComponent_GetScale);
        s_TransformSetScale = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetVector3Fn>(api.TransformComponent_SetScale);

        s_Sprite2DSetColor = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetVector4Fn>(api.Sprite2DComponent_SetColor);
        s_Sprite2DGetColor = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetVector4Fn>(api.Sprite2DComponent_GetColor);
        s_Sprite2DSetTilingFactor = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetVector2Fn>(api.Sprite2DComponent_SetTilingFactor);
        s_Sprite2DGetTilingFactor = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetVector2Fn>(api.Sprite2DComponent_GetTilingFactor);

        s_Circle2DSetColor = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetVector4Fn>(api.Circle2DComponent_SetColor);
        s_Circle2DGetColor = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetVector4Fn>(api.Circle2DComponent_GetColor);

        s_Rigidbody2DGetType = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetIntFn>(api.Rigidbody2DComponent_GetType);
        s_Rigidbody2DSetType = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetIntFn>(api.Rigidbody2DComponent_SetType);
        s_Rigidbody2DGetLinearVelocity = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetVector2Fn>(api.Rigidbody2DComponent_GetLinearVelocity);
        s_Rigidbody2DSetLinearVelocity = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetVector2Fn>(api.Rigidbody2DComponent_SetLinearVelocity);
        s_Rigidbody2DGetAngularVelocity = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.Rigidbody2DComponent_GetAngularVelocity);
        s_Rigidbody2DSetAngularVelocity = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.Rigidbody2DComponent_SetAngularVelocity);
        s_Rigidbody2DGetGravityScale = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.Rigidbody2DComponent_GetGravityScale);
        s_Rigidbody2DSetGravityScale = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.Rigidbody2DComponent_SetGravityScale);
        s_Rigidbody2DGetLinearDamping = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.Rigidbody2DComponent_GetLinearDamping);
        s_Rigidbody2DSetLinearDamping = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.Rigidbody2DComponent_SetLinearDamping);
        s_Rigidbody2DGetAngularDamping = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.Rigidbody2DComponent_GetAngularDamping);
        s_Rigidbody2DSetAngularDamping = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.Rigidbody2DComponent_SetAngularDamping);
        s_Rigidbody2DGetIsAwake = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetBoolFn>(api.Rigidbody2DComponent_GetIsAwake);
        s_Rigidbody2DSetIsAwake = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetBoolFn>(api.Rigidbody2DComponent_SetIsAwake);
        s_Rigidbody2DGetIsEnabled = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetBoolFn>(api.Rigidbody2DComponent_GetIsEnabled);
        s_Rigidbody2DSetIsEnabled = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetBoolFn>(api.Rigidbody2DComponent_SetIsEnabled);
        s_Rigidbody2DGetIsSleepingEnabled = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetBoolFn>(api.Rigidbody2DComponent_GetIsEnableSleep);
        s_Rigidbody2DSetIsSleepingEnabled = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetBoolFn>(api.Rigidbody2DComponent_SetIsEnableSleep);
        s_Rigidbody2DApplyForce = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.Rigidbody2DApplyForceFn>(api.Rigidbody2DComponent_ApplyForce);
        s_Rigidbody2DApplyForceToCenter = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.Rigidbody2DApplyForceToCenterFn>(api.Rigidbody2DComponent_ApplyForceToCenter);
        s_Rigidbody2DApplyLinearImpulse = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.Rigidbody2DApplyLinearImpulseFn>(api.Rigidbody2DComponent_ApplyLinearImpulse);
        s_Rigidbody2DApplyLinearImpulseToCenter = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.Rigidbody2DApplyLinearImpulseToCenterFn>(api.Rigidbody2DComponent_ApplyLinearImpulseToCenter);
        s_Rigidbody2DApplyAngularImpulse = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.Rigidbody2DApplyAngularImpulseFn>(api.Rigidbody2DComponent_ApplyAngularImpulse);
        s_Rigidbody2DApplyTorque = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.Rigidbody2DApplyTorqueFn>(api.Rigidbody2DComponent_ApplyTorque);
        s_Rigidbody2DGetMass = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.Rigidbody2DComponent_GetMass);
        s_Rigidbody2DGetIsBullet = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetBoolFn>(api.Rigidbody2DComponent_GetIsBullet);
        s_Rigidbody2DSetIsBullet = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetBoolFn>(api.Rigidbody2DComponent_SetIsBullet);

        s_BoxCollider2DGetSize = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetVector2Fn>(api.BoxCollider2DComponent_GetSize);
        s_BoxCollider2DSetSize = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetVector2Fn>(api.BoxCollider2DComponent_SetSize);
        s_BoxCollider2DGetOffset = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetVector2Fn>(api.BoxCollider2DComponent_GetOffset);
        s_BoxCollider2DSetOffset = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetVector2Fn>(api.BoxCollider2DComponent_SetOffset);
        s_BoxCollider2DGetRestitution = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.BoxCollider2DComponent_GetRestitution);
        s_BoxCollider2DSetRestitution = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.BoxCollider2DComponent_SetRestitution);
        s_BoxCollider2DGetFriction = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.BoxCollider2DComponent_GetFriction);
        s_BoxCollider2DSetFriction = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.BoxCollider2DComponent_SetFriction);
        s_BoxCollider2DGetDensity = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.BoxCollider2DComponent_GetDensity);
        s_BoxCollider2DSetDensity = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.BoxCollider2DComponent_SetDensity);
        s_BoxCollider2DGetIsSensor = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetBoolFn>(api.BoxCollider2DComponent_GetIsSensor);
        s_BoxCollider2DSetIsSensor = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetBoolFn>(api.BoxCollider2DComponent_SetIsSensor);

        s_CircleCollider2DGetCenter = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetVector2Fn>(api.CircleCollider2DComponent_GetCenter);
        s_CircleCollider2DSetCenter = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetVector2Fn>(api.CircleCollider2DComponent_SetCenter);
        s_CircleCollider2DGetRadius = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.CircleCollider2DComponent_GetRadius);
        s_CircleCollider2DSetRadius = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.CircleCollider2DComponent_SetRadius);
        s_CircleCollider2DGetRestitution = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.CircleCollider2DComponent_GetRestitution);
        s_CircleCollider2DSetRestitution = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.CircleCollider2DComponent_SetRestitution);
        s_CircleCollider2DGetFriction = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.CircleCollider2DComponent_GetFriction);
        s_CircleCollider2DSetFriction = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.CircleCollider2DComponent_SetFriction);
        s_CircleCollider2DGetDensity = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.CircleCollider2DComponent_GetDensity);
        s_CircleCollider2DSetDensity = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.CircleCollider2DComponent_SetDensity);
        s_CircleCollider2DGetIsSensor = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetBoolFn>(api.CircleCollider2DComponent_GetIsSensor);
        s_CircleCollider2DSetIsSensor = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetBoolFn>(api.CircleCollider2DComponent_SetIsSensor);

        s_TextComponentSetText = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetStringFn>(api.TextComponent_SetText);
        s_TextComponentGetText = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetStringFn>(api.TextComponent_GetText);
        s_TextComponentSetColor = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetVector4Fn>(api.TextComponent_SetColor);
        s_TextComponentGetColor = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetVector4Fn>(api.TextComponent_GetColor);
        s_TextComponentSetKerning = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.TextComponent_SetKerning);
        s_TextComponentGetKerning = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.TextComponent_GetKerning);
        s_TextComponentSetLineSpacing = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.TextComponent_SetLineSpacing);
        s_TextComponentGetLineSpacing = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.TextComponent_GetLineSpacing);

        // RigidbodyComponent (3D)
        s_RigidbodyGetType = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetIntFn>(api.RigidbodyComponent_GetType);
        s_RigidbodySetType = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetIntFn>(api.RigidbodyComponent_SetType);
        s_RigidbodyGetMotionQuality = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetIntFn>(api.RigidbodyComponent_GetMotionQuality);
        s_RigidbodyGetUseGravity = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetBoolFn>(api.RigidbodyComponent_GetUseGravity);
        s_RigidbodySetUseGravity = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetBoolFn>(api.RigidbodyComponent_SetUseGravity);
        s_RigidbodyGetMass = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.RigidbodyComponent_GetMass);
        s_RigidbodyGetGravityFactor = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.RigidbodyComponent_GetGravityFactor);
        s_RigidbodySetGravityFactor = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.RigidbodyComponent_SetGravityFactor);
        s_RigidbodyGetLinearVelocity = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.GetVector3VoidFn>(api.RigidbodyComponent_GetLinearVelocity);
        s_RigidbodySetLinearVelocity = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.SetVector3VoidFn>(api.RigidbodyComponent_SetLinearVelocity);
        s_RigidbodyGetAngularVelocity = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.GetVector3VoidFn>(api.RigidbodyComponent_GetAngularVelocity);
        s_RigidbodyGetPosition = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.GetVector3VoidFn>(api.RigidbodyComponent_GetPosition);
        s_RigidbodySetPosition = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.SetVector3VoidFn>(api.RigidbodyComponent_SetPosition);
        s_RigidbodyGetRotation = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.GetQuaternionVoidFn>(api.RigidbodyComponent_GetRotation);
        s_RigidbodySetRotation = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.SetQuaternionVoidFn>(api.RigidbodyComponent_SetRotation);
        s_RigidbodyGetCenterOfMass = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.GetVector3VoidFn>(api.RigidbodyComponent_GetCenterOfMass);
        s_RigidbodyIsActive = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetBoolFn>(api.RigidbodyComponent_IsActive);
        s_RigidbodyApplyForce = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.RigidbodyApplyForceFn>(api.RigidbodyComponent_ApplyForce);
        s_RigidbodyApplyForceToCenter = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.RigidbodyApplyForceToCenterFn>(api.RigidbodyComponent_ApplyForceToCenter);
        s_RigidbodyApplyTorque = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.RigidbodyApplyTorqueFn>(api.RigidbodyComponent_ApplyTorque);
        s_RigidbodyApplyLinearImpulse = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.RigidbodyApplyLinearImpulseFn>(api.RigidbodyComponent_ApplyLinearImpulse);
        s_RigidbodyApplyLinearImpulseToCenter = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.RigidbodyApplyLinearImpulseToCenterFn>(api.RigidbodyComponent_ApplyLinearImpulseToCenter);
        s_RigidbodyApplyAngularImpulse = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.RigidbodyApplyAngularImpulseFn>(api.RigidbodyComponent_ApplyAngularImpulse);
        s_RigidbodyActivate = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.RigidbodyActionFn>(api.RigidbodyComponent_Activate);
        s_RigidbodyDeactivate = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.RigidbodyActionFn>(api.RigidbodyComponent_Deactivate);
        s_RigidbodyMoveKinematic = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.RigidbodyMoveKinematicFn>(api.RigidbodyComponent_MoveKinematic);
        s_RigidbodySetMass = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.RigidbodyComponent_SetMass);
        s_RigidbodyGetLinearDamping = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.RigidbodyComponent_GetLinearDamping);
        s_RigidbodySetLinearDamping = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.RigidbodyComponent_SetLinearDamping);
        s_RigidbodyGetAngularDamping = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.RigidbodyComponent_GetAngularDamping);
        s_RigidbodySetAngularDamping = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.RigidbodyComponent_SetAngularDamping);
        s_RigidbodyGetFriction = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.RigidbodyComponent_GetFriction);
        s_RigidbodySetFriction = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.RigidbodyComponent_SetFriction);
        s_RigidbodyGetRestitution = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.RigidbodyComponent_GetRestitution);
        s_RigidbodySetRestitution = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.RigidbodyComponent_SetRestitution);
        s_RigidbodyGetMaxLinearVelocity = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.RigidbodyComponent_GetMaxLinearVelocity);
        s_RigidbodySetMaxLinearVelocity = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.RigidbodyComponent_SetMaxLinearVelocity);
        s_RigidbodyGetMaxAngularVelocity = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.RigidbodyComponent_GetMaxAngularVelocity);
        s_RigidbodySetMaxAngularVelocity = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.RigidbodyComponent_SetMaxAngularVelocity);
        s_RigidbodyGetApplyGyroscopicForce = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetBoolFn>(api.RigidbodyComponent_GetApplyGyroscopicForce);
        s_RigidbodySetApplyGyroscopicForce = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetBoolFn>(api.RigidbodyComponent_SetApplyGyroscopicForce);
        s_RigidbodySetAngularVelocity = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.SetVector3VoidFn>(api.RigidbodyComponent_SetAngularVelocity);
        s_RigidbodyGetLayer = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetUInt32Fn>(api.RigidbodyComponent_GetLayer);
        s_RigidbodySetLayer = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetUInt32Fn>(api.RigidbodyComponent_SetLayer);

        // BoxColliderComponent
        s_BoxColliderGetCenter = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.GetVector3VoidFn>(api.BoxColliderComponent_GetCenter);
        s_BoxColliderSetCenter = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.SetVector3VoidFn>(api.BoxColliderComponent_SetCenter);
        s_BoxColliderGetScale = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.GetVector3VoidFn>(api.BoxColliderComponent_GetScale);
        s_BoxColliderSetScale = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.SetVector3VoidFn>(api.BoxColliderComponent_SetScale);

        // SphereColliderComponent
        s_SphereColliderGetCenter = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.GetVector3VoidFn>(api.SphereColliderComponent_GetCenter);
        s_SphereColliderSetCenter = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.SetVector3VoidFn>(api.SphereColliderComponent_SetCenter);
        s_SphereColliderGetRadius = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.SphereColliderComponent_GetRadius);
        s_SphereColliderSetRadius = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.SphereColliderComponent_SetRadius);

        // CapsuleColliderComponent
        s_CapsuleColliderGetCenter = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.GetVector3VoidFn>(api.CapsuleColliderComponent_GetCenter);
        s_CapsuleColliderSetCenter = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.SetVector3VoidFn>(api.CapsuleColliderComponent_SetCenter);
        s_CapsuleColliderGetRadius = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.CapsuleColliderComponent_GetRadius);
        s_CapsuleColliderSetRadius = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.CapsuleColliderComponent_SetRadius);
        s_CapsuleColliderGetHeight = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.CapsuleColliderComponent_GetHeight);
        s_CapsuleColliderSetHeight = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.CapsuleColliderComponent_SetHeight);

        // CharacterControllerComponent
        s_CharacterControllerGetCenter = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.GetVector3VoidFn>(api.CharacterControllerComponent_GetCenter);
        s_CharacterControllerSetCenter = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.SetVector3VoidFn>(api.CharacterControllerComponent_SetCenter);
        s_CharacterControllerGetRadius = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.CharacterControllerComponent_GetRadius);
        s_CharacterControllerSetRadius = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.CharacterControllerComponent_SetRadius);
        s_CharacterControllerGetHeight = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.CharacterControllerComponent_GetHeight);
        s_CharacterControllerSetHeight = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.CharacterControllerComponent_SetHeight);
        s_CharacterControllerGetMaxStepHeight = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.CharacterControllerComponent_GetMaxStepHeight);
        s_CharacterControllerSetMaxStepHeight = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.CharacterControllerComponent_SetMaxStepHeight);
        s_CharacterControllerGetMaxSlopeAngle = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.CharacterControllerComponent_GetMaxSlopeAngle);
        s_CharacterControllerSetMaxSlopeAngle = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.CharacterControllerComponent_SetMaxSlopeAngle);
        s_CharacterControllerGetMass = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.CharacterControllerComponent_GetMass);
        s_CharacterControllerSetMass = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.CharacterControllerComponent_SetMass);
        s_CharacterControllerGetFriction = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.CharacterControllerComponent_GetFriction);
        s_CharacterControllerSetFriction = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.CharacterControllerComponent_SetFriction);
        s_CharacterControllerGetGravityFactor = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetFloatFn>(api.CharacterControllerComponent_GetGravityFactor);
        s_CharacterControllerSetGravityFactor = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SetFloatFn>(api.CharacterControllerComponent_SetGravityFactor);
        s_CharacterControllerGetUp = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.GetVector3VoidFn>(api.CharacterControllerComponent_GetUp);
        s_CharacterControllerSetUp = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.SetVector3VoidFn>(api.CharacterControllerComponent_SetUp);
        s_CharacterControllerGetLinearVelocity = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.GetVector3VoidFn>(api.CharacterControllerComponent_GetLinearVelocity);
        s_CharacterControllerSetLinearVelocity = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.SetVector3VoidFn>(api.CharacterControllerComponent_SetLinearVelocity);
        s_CharacterControllerIsOnGround = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetBoolFn>(api.CharacterControllerComponent_IsOnGround);
        s_CharacterControllerIsSupported = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.GetBoolFn>(api.CharacterControllerComponent_IsSupported);
        s_CharacterControllerGetGroundNormal = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.GetVector3VoidFn>(api.CharacterControllerComponent_GetGroundNormal);
        s_CharacterControllerMove = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.CharacterControllerMoveFn>(api.CharacterControllerComponent_Move);
        s_CharacterControllerGetPosition = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.GetVector3VoidFn>(api.CharacterControllerComponent_GetPosition);
        s_CharacterControllerSetPosition = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.SetVector3VoidFn>(api.CharacterControllerComponent_SetPosition);
        s_CharacterControllerGetRotation = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.GetQuaternionVoidFn>(api.CharacterControllerComponent_GetRotation);
        s_CharacterControllerSetRotation = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.SetQuaternionVoidFn>(api.CharacterControllerComponent_SetRotation);

        // AnimatorComponent
        s_AnimatorSetFloat = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AnimatorSetFloatFn>(api.AnimatorComponent_SetFloat);
        s_AnimatorGetFloat = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AnimatorGetFloatFn>(api.AnimatorComponent_GetFloat);
        s_AnimatorSetInt = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AnimatorSetIntFn>(api.AnimatorComponent_SetInt);
        s_AnimatorGetInt = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AnimatorGetIntFn>(api.AnimatorComponent_GetInt);
        s_AnimatorSetBool = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AnimatorSetBoolFn>(api.AnimatorComponent_SetBool);
        s_AnimatorGetBool = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AnimatorGetBoolFn>(api.AnimatorComponent_GetBool);
        s_AnimatorSetString = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AnimatorSetStringFn>(api.AnimatorComponent_SetString);
        s_AnimatorGetString = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AnimatorGetStringFn>(api.AnimatorComponent_GetString);
        s_AnimatorSetState = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AnimatorSetStateFn>(api.AnimatorComponent_SetState);
        s_AnimatorGetCurrentStateName = Marshal.GetDelegateForFunctionPointer<ComponentNativeAPI.Funcs.AnimatorGetCurrentStateNameFn>(api.AnimatorComponent_GetCurrentStateName);

        static TDelegate? BindOpt<TDelegate>(IntPtr ptr) where TDelegate : Delegate
            => ptr != IntPtr.Zero ? Marshal.GetDelegateForFunctionPointer<TDelegate>(ptr) : null;

        s_EntityRemoveComponent = BindOpt<ComponentNativeAPI.Funcs.EntityAddComponentFn>(api.Entity_RemoveComponent);

        s_RenderingGetVisible = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.RenderingComponent_GetVisible);
        s_RenderingSetVisible = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.RenderingComponent_SetVisible);

        s_CameraGetPrimary = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.CameraComponent_GetPrimary);
        s_CameraSetPrimary = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.CameraComponent_SetPrimary);
        s_CameraGetProjectionType = BindOpt<CoreNativeAPI.Funcs.GetIntFn>(api.CameraComponent_GetProjectionType);
        s_CameraSetProjectionType = BindOpt<CoreNativeAPI.Funcs.SetIntFn>(api.CameraComponent_SetProjectionType);
        s_CameraGetFov = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.CameraComponent_GetFov);
        s_CameraSetFov = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.CameraComponent_SetFov);
        s_CameraGetOrthoSize = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.CameraComponent_GetOrthoSize);
        s_CameraSetOrthoSize = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.CameraComponent_SetOrthoSize);
        s_CameraGetNearClip = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.CameraComponent_GetNearClip);
        s_CameraSetNearClip = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.CameraComponent_SetNearClip);
        s_CameraGetFarClip = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.CameraComponent_GetFarClip);
        s_CameraSetFarClip = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.CameraComponent_SetFarClip);
        s_CameraGetAspectRatioPreset = BindOpt<CoreNativeAPI.Funcs.GetIntFn>(api.CameraComponent_GetAspectRatioPreset);
        s_CameraSetAspectRatioPreset = BindOpt<CoreNativeAPI.Funcs.SetIntFn>(api.CameraComponent_SetAspectRatioPreset);

        s_DirLightGetColor = BindOpt<CoreNativeAPI.Funcs.GetVector4Fn>(api.DirectionalLightComponent_GetColor);
        s_DirLightSetColor = BindOpt<CoreNativeAPI.Funcs.SetVector4Fn>(api.DirectionalLightComponent_SetColor);
        s_DirLightGetIntensity = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.DirectionalLightComponent_GetIntensity);
        s_DirLightSetIntensity = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.DirectionalLightComponent_SetIntensity);
        s_DirLightGetAngularRadius = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.DirectionalLightComponent_GetAngularRadius);
        s_DirLightSetAngularRadius = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.DirectionalLightComponent_SetAngularRadius);
        s_DirLightGetShadowStrength = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.DirectionalLightComponent_GetShadowStrength);
        s_DirLightSetShadowStrength = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.DirectionalLightComponent_SetShadowStrength);
        s_DirLightGetShadowDistance = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.DirectionalLightComponent_GetShadowDistance);
        s_DirLightSetShadowDistance = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.DirectionalLightComponent_SetShadowDistance);
        s_DirLightGetShadowResolution = BindOpt<CoreNativeAPI.Funcs.GetIntFn>(api.DirectionalLightComponent_GetShadowResolution);
        s_DirLightSetShadowResolution = BindOpt<CoreNativeAPI.Funcs.SetIntFn>(api.DirectionalLightComponent_SetShadowResolution);
        s_DirLightGetCascadeShadow = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.DirectionalLightComponent_GetCascadeShadow);
        s_DirLightSetCascadeShadow = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.DirectionalLightComponent_SetCascadeShadow);
        s_DirLightGetSoftShadows = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.DirectionalLightComponent_GetSoftShadows);
        s_DirLightSetSoftShadows = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.DirectionalLightComponent_SetSoftShadows);

        s_PointLightGetColor = BindOpt<CoreNativeAPI.Funcs.GetVector4Fn>(api.PointLightComponent_GetColor);
        s_PointLightSetColor = BindOpt<CoreNativeAPI.Funcs.SetVector4Fn>(api.PointLightComponent_SetColor);
        s_PointLightGetIntensity = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.PointLightComponent_GetIntensity);
        s_PointLightSetIntensity = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.PointLightComponent_SetIntensity);
        s_PointLightGetRange = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.PointLightComponent_GetRange);
        s_PointLightSetRange = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.PointLightComponent_SetRange);
        s_PointLightGetEnabled = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.PointLightComponent_GetEnabled);
        s_PointLightSetEnabled = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.PointLightComponent_SetEnabled);
        s_PointLightGetConstantAttenuation = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.PointLightComponent_GetConstantAttenuation);
        s_PointLightSetConstantAttenuation = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.PointLightComponent_SetConstantAttenuation);
        s_PointLightGetLinearAttenuation = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.PointLightComponent_GetLinearAttenuation);
        s_PointLightSetLinearAttenuation = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.PointLightComponent_SetLinearAttenuation);
        s_PointLightGetQuadraticAttenuation = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.PointLightComponent_GetQuadraticAttenuation);
        s_PointLightSetQuadraticAttenuation = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.PointLightComponent_SetQuadraticAttenuation);

        s_SpotLightGetColor = BindOpt<CoreNativeAPI.Funcs.GetVector4Fn>(api.SpotLightComponent_GetColor);
        s_SpotLightSetColor = BindOpt<CoreNativeAPI.Funcs.SetVector4Fn>(api.SpotLightComponent_SetColor);
        s_SpotLightGetIntensity = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.SpotLightComponent_GetIntensity);
        s_SpotLightSetIntensity = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.SpotLightComponent_SetIntensity);
        s_SpotLightGetRange = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.SpotLightComponent_GetRange);
        s_SpotLightSetRange = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.SpotLightComponent_SetRange);
        s_SpotLightGetEnabled = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.SpotLightComponent_GetEnabled);
        s_SpotLightSetEnabled = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.SpotLightComponent_SetEnabled);
        s_SpotLightGetInnerConeAngle = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.SpotLightComponent_GetInnerConeAngle);
        s_SpotLightSetInnerConeAngle = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.SpotLightComponent_SetInnerConeAngle);
        s_SpotLightGetOuterConeAngle = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.SpotLightComponent_GetOuterConeAngle);
        s_SpotLightSetOuterConeAngle = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.SpotLightComponent_SetOuterConeAngle);
        s_SpotLightGetConstantAttenuation = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.SpotLightComponent_GetConstantAttenuation);
        s_SpotLightSetConstantAttenuation = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.SpotLightComponent_SetConstantAttenuation);
        s_SpotLightGetLinearAttenuation = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.SpotLightComponent_GetLinearAttenuation);
        s_SpotLightSetLinearAttenuation = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.SpotLightComponent_SetLinearAttenuation);
        s_SpotLightGetQuadraticAttenuation = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.SpotLightComponent_GetQuadraticAttenuation);
        s_SpotLightSetQuadraticAttenuation = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.SpotLightComponent_SetQuadraticAttenuation);

        s_PointLight2DGetColor = BindOpt<CoreNativeAPI.Funcs.GetVector4Fn>(api.PointLight2DComponent_GetColor);
        s_PointLight2DSetColor = BindOpt<CoreNativeAPI.Funcs.SetVector4Fn>(api.PointLight2DComponent_SetColor);
        s_PointLight2DGetRadius = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.PointLight2DComponent_GetRadius);
        s_PointLight2DSetRadius = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.PointLight2DComponent_SetRadius);
        s_PointLight2DGetIntensity = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.PointLight2DComponent_GetIntensity);
        s_PointLight2DSetIntensity = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.PointLight2DComponent_SetIntensity);
        s_PointLight2DGetEnabled = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.PointLight2DComponent_GetEnabled);
        s_PointLight2DSetEnabled = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.PointLight2DComponent_SetEnabled);

        s_StaticMeshGetMeshHandle = BindOpt<ComponentNativeAPI.Funcs.GetUInt64Fn>(api.StaticMeshComponent_GetMeshHandle);
        s_StaticMeshSetMeshHandle = BindOpt<ComponentNativeAPI.Funcs.SetUInt64Fn>(api.StaticMeshComponent_SetMeshHandle);
        s_StaticMeshSetOverrideMaterial = BindOpt<ComponentNativeAPI.Funcs.StaticMeshSetOverrideMaterialFn>(api.StaticMeshComponent_SetOverrideMaterial);
        s_StaticMeshGetOverrideMaterial = BindOpt<ComponentNativeAPI.Funcs.StaticMeshGetOverrideMaterialFn>(api.StaticMeshComponent_GetOverrideMaterial);

        s_WorldEnvGetExposure = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.WorldEnvironmentComponent_GetExposure);
        s_WorldEnvSetExposure = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.WorldEnvironmentComponent_SetExposure);
        s_WorldEnvGetGamma = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.WorldEnvironmentComponent_GetGamma);
        s_WorldEnvSetGamma = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.WorldEnvironmentComponent_SetGamma);
        s_WorldEnvGetAmbient = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.WorldEnvironmentComponent_GetAmbient);
        s_WorldEnvSetAmbient = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.WorldEnvironmentComponent_SetAmbient);
        s_WorldEnvGetEnableIBL = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.WorldEnvironmentComponent_GetEnableIBL);
        s_WorldEnvSetEnableIBL = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.WorldEnvironmentComponent_SetEnableIBL);
        s_WorldEnvGetFogDensity = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.WorldEnvironmentComponent_GetFogDensity);
        s_WorldEnvSetFogDensity = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.WorldEnvironmentComponent_SetFogDensity);
        s_WorldEnvGetFogColor = BindOpt<CoreNativeAPI.Funcs.GetVector4Fn>(api.WorldEnvironmentComponent_GetFogColor);
        s_WorldEnvSetFogColor = BindOpt<CoreNativeAPI.Funcs.SetVector4Fn>(api.WorldEnvironmentComponent_SetFogColor);
        s_WorldEnvGetFogStart = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.WorldEnvironmentComponent_GetFogStart);
        s_WorldEnvSetFogStart = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.WorldEnvironmentComponent_SetFogStart);
        s_WorldEnvGetFogEnd = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.WorldEnvironmentComponent_GetFogEnd);
        s_WorldEnvSetFogEnd = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.WorldEnvironmentComponent_SetFogEnd);
        s_WorldEnvMarkDirty = BindOpt<ComponentNativeAPI.Funcs.RigidbodyActionFn>(api.WorldEnvironmentComponent_MarkDirty);

        s_ParticleGetIsPlaying = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.ParticleSystemComponent_GetIsPlaying);
        s_ParticleSetIsPlaying = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.ParticleSystemComponent_SetIsPlaying);
        s_ParticleGetEmissionRate = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.ParticleSystemComponent_GetEmissionRate);
        s_ParticleSetEmissionRate = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.ParticleSystemComponent_SetEmissionRate);
        s_ParticleGetMaxParticles = BindOpt<CoreNativeAPI.Funcs.GetUInt32Fn>(api.ParticleSystemComponent_GetMaxParticles);
        s_ParticleSetMaxParticles = BindOpt<CoreNativeAPI.Funcs.SetUInt32Fn>(api.ParticleSystemComponent_SetMaxParticles);
        s_ParticleGetStartColor = BindOpt<CoreNativeAPI.Funcs.GetVector4Fn>(api.ParticleSystemComponent_GetStartColor);
        s_ParticleSetStartColor = BindOpt<CoreNativeAPI.Funcs.SetVector4Fn>(api.ParticleSystemComponent_SetStartColor);
        s_ParticleGetEndColor = BindOpt<CoreNativeAPI.Funcs.GetVector4Fn>(api.ParticleSystemComponent_GetEndColor);
        s_ParticleSetEndColor = BindOpt<CoreNativeAPI.Funcs.SetVector4Fn>(api.ParticleSystemComponent_SetEndColor);
        s_ParticleGetStartSize = BindOpt<CoreNativeAPI.Funcs.GetVector2Fn>(api.ParticleSystemComponent_GetStartSize);
        s_ParticleSetStartSize = BindOpt<CoreNativeAPI.Funcs.SetVector2Fn>(api.ParticleSystemComponent_SetStartSize);
        s_ParticleGetEndSize = BindOpt<CoreNativeAPI.Funcs.GetVector2Fn>(api.ParticleSystemComponent_GetEndSize);
        s_ParticleSetEndSize = BindOpt<CoreNativeAPI.Funcs.SetVector2Fn>(api.ParticleSystemComponent_SetEndSize);
        s_ParticlePlay = BindOpt<ComponentNativeAPI.Funcs.RigidbodyActionFn>(api.ParticleSystemComponent_Play);
        s_ParticleStop = BindOpt<ComponentNativeAPI.Funcs.RigidbodyActionFn>(api.ParticleSystemComponent_Stop);
        s_ParticleRestart = BindOpt<ComponentNativeAPI.Funcs.RigidbodyActionFn>(api.ParticleSystemComponent_Restart);
        s_ParticleSetPreset = BindOpt<CoreNativeAPI.Funcs.SetIntFn>(api.ParticleSystemComponent_SetPreset);

        s_NetIdGetNetId = BindOpt<ComponentNativeAPI.Funcs.GetUInt64Fn>(api.NetworkIdentityComponent_GetNetId);
        s_NetIdGetOwnerClient = BindOpt<CoreNativeAPI.Funcs.GetUInt32Fn>(api.NetworkIdentityComponent_GetOwnerClient);
        s_NetIdSetOwnerClient = BindOpt<CoreNativeAPI.Funcs.SetUInt32Fn>(api.NetworkIdentityComponent_SetOwnerClient);
        s_NetIdGetIsLocalPlayer = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.NetworkIdentityComponent_GetIsLocalPlayer);
        s_NetIdSetIsLocalPlayer = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.NetworkIdentityComponent_SetIsLocalPlayer);
        s_NetIdGetReplicate = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.NetworkIdentityComponent_GetReplicate);
        s_NetIdSetReplicate = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.NetworkIdentityComponent_SetReplicate);
        s_NetIdGetPrefab = BindOpt<CoreNativeAPI.Funcs.GetStringFn>(api.NetworkIdentityComponent_GetPrefab);
        s_NetIdSetPrefab = BindOpt<CoreNativeAPI.Funcs.SetStringFn>(api.NetworkIdentityComponent_SetPrefab);
        s_NetIdGetReplicatedMovementSpeed = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.NetworkIdentityComponent_GetReplicatedMovementSpeed);
        s_NetIdSetReplicatedMovementSpeed = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.NetworkIdentityComponent_SetReplicatedMovementSpeed);
        s_NetIdGetReplicatedIsGrounded = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.NetworkIdentityComponent_GetReplicatedIsGrounded);
        s_NetIdSetReplicatedIsGrounded = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.NetworkIdentityComponent_SetReplicatedIsGrounded);
        s_NetIdGetSyncComponentsMask = BindOpt<CoreNativeAPI.Funcs.GetUInt32Fn>(api.NetworkIdentityComponent_GetSyncComponentsMask);
        s_NetIdSetSyncComponentsMask = BindOpt<CoreNativeAPI.Funcs.SetUInt32Fn>(api.NetworkIdentityComponent_SetSyncComponentsMask);
        s_NetIdMarkDirty = BindOpt<CoreNativeAPI.Funcs.SetUInt32Fn>(api.NetworkIdentityComponent_MarkDirty);

        s_PlaneColliderGetCenter = BindOpt<ComponentNativeAPI.Funcs.GetVector3VoidFn>(api.PlaneColliderComponent_GetCenter);
        s_PlaneColliderSetCenter = BindOpt<ComponentNativeAPI.Funcs.SetVector3VoidFn>(api.PlaneColliderComponent_SetCenter);
        s_PlaneColliderGetScale = BindOpt<ComponentNativeAPI.Funcs.GetVector3VoidFn>(api.PlaneColliderComponent_GetScale);
        s_PlaneColliderSetScale = BindOpt<ComponentNativeAPI.Funcs.SetVector3VoidFn>(api.PlaneColliderComponent_SetScale);

        s_TextComponentGetFontSize = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.TextComponent_GetFontSize);
        s_TextComponentSetFontSize = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.TextComponent_SetFontSize);
        s_TextComponentGetScreenSpace = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.TextComponent_GetScreenSpace);
        s_TextComponentSetScreenSpace = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.TextComponent_SetScreenSpace);
        s_TextComponentGetBillboard = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.TextComponent_GetBillboard);
        s_TextComponentSetBillboard = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.TextComponent_SetBillboard);
        s_TextComponentGetCenterAlign = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.TextComponent_GetCenterAlign);
        s_TextComponentSetCenterAlign = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.TextComponent_SetCenterAlign);

        s_WidgetGetCanvasEnabled = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.WidgetComponent_GetCanvasEnabled);
        s_WidgetSetCanvasEnabled = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.WidgetComponent_SetCanvasEnabled);
        s_WidgetHasItem = BindOpt<ComponentNativeAPI.Funcs.WidgetComponentHasNamedItemFn>(api.WidgetComponent_HasItem);
        s_WidgetGetItemVisible = BindOpt<ComponentNativeAPI.Funcs.WidgetComponentGetBoolByNameFn>(api.WidgetComponent_GetItemVisible);
        s_WidgetSetItemVisible = BindOpt<ComponentNativeAPI.Funcs.WidgetComponentSetBoolByNameFn>(api.WidgetComponent_SetItemVisible);
        s_WidgetGetItemBgColor = BindOpt<ComponentNativeAPI.Funcs.WidgetComponentGetVec4ByNameFn>(api.WidgetComponent_GetItemBackgroundColor);
        s_WidgetSetItemBgColor = BindOpt<ComponentNativeAPI.Funcs.WidgetComponentSetVec4ByNameFn>(api.WidgetComponent_SetItemBackgroundColor);
        s_WidgetGetItemBorderColor = BindOpt<ComponentNativeAPI.Funcs.WidgetComponentGetVec4ByNameFn>(api.WidgetComponent_GetItemBorderColor);
        s_WidgetSetItemBorderColor = BindOpt<ComponentNativeAPI.Funcs.WidgetComponentSetVec4ByNameFn>(api.WidgetComponent_SetItemBorderColor);
        s_WidgetGetItemOpacity = BindOpt<ComponentNativeAPI.Funcs.WidgetComponentGetFloatByNameFn>(api.WidgetComponent_GetItemOpacity);
        s_WidgetSetItemOpacity = BindOpt<ComponentNativeAPI.Funcs.WidgetComponentSetFloatByNameFn>(api.WidgetComponent_SetItemOpacity);
        s_WidgetGetItemSize = BindOpt<ComponentNativeAPI.Funcs.WidgetComponentGetVec2ByNameFn>(api.WidgetComponent_GetItemSize);
        s_WidgetSetItemSize = BindOpt<ComponentNativeAPI.Funcs.WidgetComponentSetVec2ByNameFn>(api.WidgetComponent_SetItemSize);
        s_WidgetGetItemPosition = BindOpt<ComponentNativeAPI.Funcs.WidgetComponentGetVec2ByNameFn>(api.WidgetComponent_GetItemPosition);
        s_WidgetSetItemPosition = BindOpt<ComponentNativeAPI.Funcs.WidgetComponentSetVec2ByNameFn>(api.WidgetComponent_SetItemPosition);
        s_WidgetGetButtonText = BindOpt<ComponentNativeAPI.Funcs.WidgetComponentGetStringByNameFn>(api.WidgetComponent_GetButtonText);
        s_WidgetSetButtonText = BindOpt<ComponentNativeAPI.Funcs.WidgetComponentSetStringByNameFn>(api.WidgetComponent_SetButtonText);
        s_WidgetGetButtonInteractable = BindOpt<ComponentNativeAPI.Funcs.WidgetComponentGetBoolByNameFn>(api.WidgetComponent_GetButtonInteractable);
        s_WidgetSetButtonInteractable = BindOpt<ComponentNativeAPI.Funcs.WidgetComponentSetBoolByNameFn>(api.WidgetComponent_SetButtonInteractable);
        s_WidgetIsButtonHovered = BindOpt<ComponentNativeAPI.Funcs.WidgetComponentGetBoolByNameFn>(api.WidgetComponent_IsButtonHovered);
        s_WidgetSetButtonColors = BindOpt<ComponentNativeAPI.Funcs.WidgetComponentSetButtonColorsFn>(api.WidgetComponent_SetButtonColors);

        s_AudioListenerGetEnabled = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.AudioListenerComponent_GetEnabled);
        s_AudioListenerSetEnabled = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.AudioListenerComponent_SetEnabled);
        s_AudioListenerGetPrimary = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.AudioListenerComponent_GetPrimary);
        s_AudioListenerSetPrimary = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.AudioListenerComponent_SetPrimary);
        s_AudioListenerGetDopplerScale = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.AudioListenerComponent_GetDopplerScale);
        s_AudioListenerSetDopplerScale = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.AudioListenerComponent_SetDopplerScale);
        s_AudioListenerGetDistanceFactor = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.AudioListenerComponent_GetDistanceFactor);
        s_AudioListenerSetDistanceFactor = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.AudioListenerComponent_SetDistanceFactor);
        s_AudioListenerGetRolloffScale = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.AudioListenerComponent_GetRolloffScale);
        s_AudioListenerSetRolloffScale = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.AudioListenerComponent_SetRolloffScale);
        s_AudioSourceGetSpatial = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.AudioSourceComponent_GetSpatial);
        s_AudioSourceSetSpatial = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.AudioSourceComponent_SetSpatial);
        s_AudioSourceGetMinDistance = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.AudioSourceComponent_GetMinDistance);
        s_AudioSourceSetMinDistance = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.AudioSourceComponent_SetMinDistance);
        s_AudioSourceGetMaxDistance = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.AudioSourceComponent_GetMaxDistance);
        s_AudioSourceSetMaxDistance = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.AudioSourceComponent_SetMaxDistance);

        s_SceneRaycastAll = BindOpt<ComponentNativeAPI.Funcs.SceneRaycastAllFn>(api.Scene_RaycastAll);
        s_SceneSphereCast = BindOpt<ComponentNativeAPI.Funcs.SceneSphereCastFn>(api.Scene_SphereCast);
        s_SceneOverlapSphere = BindOpt<ComponentNativeAPI.Funcs.SceneOverlapSphereFn>(api.Scene_OverlapSphere);
        s_SceneOverlapBox = BindOpt<ComponentNativeAPI.Funcs.SceneOverlapBoxFn>(api.Scene_OverlapBox);
        s_InstantiatePrefabByHandle = BindOpt<ComponentNativeAPI.Funcs.InstantiatePrefabByHandleFn>(api.Entity_InstantiatePrefabByHandle);
        s_InstantiatePrefabByPath = BindOpt<ComponentNativeAPI.Funcs.InstantiatePrefabByPathFn>(api.Entity_InstantiatePrefabByPath);
        s_RigidbodyGetIsSensor = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.RigidbodyComponent_GetIsSensor);
        s_RigidbodySetIsSensor = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.RigidbodyComponent_SetIsSensor);
        s_CCGetGroundVelocity = BindOpt<CoreNativeAPI.Funcs.GetVector3Fn>(api.CharacterControllerComponent_GetGroundVelocity);
        s_CCGetLayer = BindOpt<CoreNativeAPI.Funcs.GetUInt32Fn>(api.CharacterControllerComponent_GetLayer);
        s_CCSetLayer = BindOpt<CoreNativeAPI.Funcs.SetUInt32Fn>(api.CharacterControllerComponent_SetLayer);
        s_CCGetStickToFloor = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.CharacterControllerComponent_GetStickToFloorStepDown);
        s_CCSetStickToFloor = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.CharacterControllerComponent_SetStickToFloorStepDown);
        s_NavAgentSetTarget = BindOpt<CoreNativeAPI.Funcs.SetVector3Fn>(api.NavAgentComponent_SetTarget);
        s_NavAgentClearTarget = BindOpt<ComponentNativeAPI.Funcs.ActionEntityFn>(api.NavAgentComponent_ClearTarget);
        s_NavAgentGetMaxSpeed = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.NavAgentComponent_GetMaxSpeed);
        s_NavAgentSetMaxSpeed = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.NavAgentComponent_SetMaxSpeed);
        s_NavAgentGetRemainingDistance = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.NavAgentComponent_GetRemainingDistance);
        s_NavAgentGetHasTarget = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.NavAgentComponent_GetHasTarget);
        s_NavAgentGetVelocity = BindOpt<CoreNativeAPI.Funcs.GetVector3Fn>(api.NavAgentComponent_GetVelocity);
        s_NavAgentGetDesiredVelocity = BindOpt<CoreNativeAPI.Funcs.GetVector3Fn>(api.NavAgentComponent_GetDesiredVelocity);
        s_NavAgentGetFacingMode = BindOpt<CoreNativeAPI.Funcs.GetIntFn>(api.NavAgentComponent_GetFacingMode);
        s_NavAgentSetFacingMode = BindOpt<CoreNativeAPI.Funcs.SetIntFn>(api.NavAgentComponent_SetFacingMode);
        s_NavAgentGetFaceTarget = BindOpt<CoreNativeAPI.Funcs.GetVector3Fn>(api.NavAgentComponent_GetFaceTarget);
        s_NavAgentSetFaceTarget = BindOpt<CoreNativeAPI.Funcs.SetVector3Fn>(api.NavAgentComponent_SetFaceTarget);
        s_NavAgentGetWasStuck = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.NavAgentComponent_GetWasStuck);
        s_BTGetTreeName = BindOpt<CoreNativeAPI.Funcs.GetStringFn>(api.BehaviorTreeComponent_GetTreeName);
        s_BTSetTreeName = BindOpt<CoreNativeAPI.Funcs.SetStringFn>(api.BehaviorTreeComponent_SetTreeName);
        s_BTGetEnabled = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.BehaviorTreeComponent_GetEnabled);
        s_BTSetEnabled = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.BehaviorTreeComponent_SetEnabled);
        s_BTGetTickInterval = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.BehaviorTreeComponent_GetTickInterval);
        s_BTSetTickInterval = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.BehaviorTreeComponent_SetTickInterval);
        s_BTGetSightRange = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.BehaviorTreeComponent_GetSightRange);
        s_BTSetSightRange = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.BehaviorTreeComponent_SetSightRange);
        s_BTGetSightHalfAngle = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.BehaviorTreeComponent_GetSightHalfAngle);
        s_BTSetSightHalfAngle = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.BehaviorTreeComponent_SetSightHalfAngle);
        s_BTGetHearingRange = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.BehaviorTreeComponent_GetHearingRange);
        s_BTSetHearingRange = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.BehaviorTreeComponent_SetHearingRange);
        s_BTGetCanSeeTarget = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.BehaviorTreeComponent_GetCanSeeTarget);
        s_BTGetHasAlert = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.BehaviorTreeComponent_GetHasAlert);
        s_BTGetHasHeardSound = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.BehaviorTreeComponent_GetHasHeardSound);
        s_BTGetLastKnownTargetPos = BindOpt<CoreNativeAPI.Funcs.GetVector3Fn>(api.BehaviorTreeComponent_GetLastKnownTargetPos);
        s_BTGetLastHeardPos = BindOpt<CoreNativeAPI.Funcs.GetVector3Fn>(api.BehaviorTreeComponent_GetLastHeardPos);
        s_BTGetPerceivedTargetUUID = BindOpt<ComponentNativeAPI.Funcs.GetUInt64Fn>(api.BehaviorTreeComponent_GetPerceivedTargetUUID);
        s_BTNotifySound = BindOpt<ComponentNativeAPI.Funcs.EntitySetVec3FloatFn>(api.BehaviorTreeComponent_NotifySound);
        s_BTSetBBBool = BindOpt<ComponentNativeAPI.Funcs.EntitySetKeyBoolFn>(api.BehaviorTreeComponent_SetBBBool);
        s_BTGetBBBool = BindOpt<ComponentNativeAPI.Funcs.EntityGetKeyBoolFn>(api.BehaviorTreeComponent_GetBBBool);
        s_BTSetBBInt = BindOpt<ComponentNativeAPI.Funcs.EntitySetKeyIntFn>(api.BehaviorTreeComponent_SetBBInt);
        s_BTGetBBInt = BindOpt<ComponentNativeAPI.Funcs.EntityGetKeyIntFn>(api.BehaviorTreeComponent_GetBBInt);
        s_BTSetBBFloat = BindOpt<ComponentNativeAPI.Funcs.EntitySetKeyFloatFn>(api.BehaviorTreeComponent_SetBBFloat);
        s_BTGetBBFloat = BindOpt<ComponentNativeAPI.Funcs.EntityGetKeyFloatFn>(api.BehaviorTreeComponent_GetBBFloat);
        s_BTSetBBVec3 = BindOpt<ComponentNativeAPI.Funcs.EntitySetKeyVec3Fn>(api.BehaviorTreeComponent_SetBBVec3);
        s_BTGetBBVec3 = BindOpt<ComponentNativeAPI.Funcs.EntityGetKeyVec3Fn>(api.BehaviorTreeComponent_GetBBVec3);
        s_BTSetBBString = BindOpt<ComponentNativeAPI.Funcs.EntitySetKeyStringFn>(api.BehaviorTreeComponent_SetBBString);
        s_BTGetBBString = BindOpt<ComponentNativeAPI.Funcs.EntityGetKeyStringFn>(api.BehaviorTreeComponent_GetBBString);
        s_BTSetBBUInt64 = BindOpt<ComponentNativeAPI.Funcs.EntitySetKeyU64Fn>(api.BehaviorTreeComponent_SetBBUInt64);
        s_BTGetBBUInt64 = BindOpt<ComponentNativeAPI.Funcs.EntityGetKeyU64Fn>(api.BehaviorTreeComponent_GetBBUInt64);
        s_BTReset = BindOpt<ComponentNativeAPI.Funcs.ActionEntityFn>(api.BehaviorTreeComponent_Reset);
        s_BTSetRootNode = BindOpt<ComponentNativeAPI.Funcs.SetUInt64Fn>(api.BehaviorTreeComponent_SetRootNode);
        s_BTSetManagedNodeCallback = BindOpt<ComponentNativeAPI.Funcs.BTSetManagedNodeCallbackFn>(api.BT_SetManagedNodeCallback);
        s_BTCreateCompositeNode = BindOpt<ComponentNativeAPI.Funcs.BTCreateCompositeNodeFn>(api.BT_CreateCompositeNode);
        s_BTCreateDecoratorNode = BindOpt<ComponentNativeAPI.Funcs.BTCreateDecoratorNodeFn>(api.BT_CreateDecoratorNode);
        s_BTCreateWaitNode = BindOpt<ComponentNativeAPI.Funcs.BTCreateWaitNodeFn>(api.BT_CreateWaitNode);
        s_BTCreateLeafNode = BindOpt<ComponentNativeAPI.Funcs.BTCreateLeafNodeFn>(api.BT_CreateLeafNode);
        s_RagdollGetActive = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.RagdollComponent_GetActive);
        s_RagdollSetActive = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.RagdollComponent_SetActive);
        s_RagdollGetBlendWeight = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.RagdollComponent_GetBlendWeight);
        s_RagdollSetBlendWeight = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.RagdollComponent_SetBlendWeight);
        s_RagdollGetTotalMass = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.RagdollComponent_GetTotalMass);
        s_RagdollAddImpulse = BindOpt<ComponentNativeAPI.Funcs.RagdollAddImpulseFn>(api.RagdollComponent_AddImpulse);
        s_RagdollAddImpulseAtPosition = BindOpt<ComponentNativeAPI.Funcs.RagdollAddImpulseAtPosFn>(api.RagdollComponent_AddImpulseAtPosition);
        s_RagdollGetHipsPosition = BindOpt<CoreNativeAPI.Funcs.GetVector3Fn>(api.RagdollComponent_GetHipsPosition);
        s_RagdollGetAverageSpeed = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.RagdollComponent_GetAverageSpeed);
        s_RagdollIsSettled = BindOpt<ComponentNativeAPI.Funcs.RagdollIsSettledFn>(api.RagdollComponent_IsSettled);
        s_RagdollIsFaceUp = BindOpt<ComponentNativeAPI.Funcs.EntityBoolQueryFn>(api.RagdollComponent_IsFaceUp);
        s_SkelPlayMontage = BindOpt<ComponentNativeAPI.Funcs.PlayMontageFn>(api.SkeletalMeshComponent_PlayMontage);
        s_SkelStopMontage = BindOpt<ComponentNativeAPI.Funcs.StopMontageFn>(api.SkeletalMeshComponent_StopMontage);
        s_SkelGetFootIKEnabled = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.SkeletalMeshComponent_GetFootIKEnabled);
        s_SkelSetFootIKEnabled = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.SkeletalMeshComponent_SetFootIKEnabled);
        s_SkelGetFootIKWeight = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.SkeletalMeshComponent_GetFootIKWeight);
        s_SkelSetFootIKWeight = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.SkeletalMeshComponent_SetFootIKWeight);
        s_SkelGetLookAtEnabled = BindOpt<CoreNativeAPI.Funcs.GetBoolFn>(api.SkeletalMeshComponent_GetLookAtEnabled);
        s_SkelSetLookAtEnabled = BindOpt<CoreNativeAPI.Funcs.SetBoolFn>(api.SkeletalMeshComponent_SetLookAtEnabled);
        s_SkelGetLookAtWeight = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.SkeletalMeshComponent_GetLookAtWeight);
        s_SkelSetLookAtWeight = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.SkeletalMeshComponent_SetLookAtWeight);
        s_SkelGetLookAtTarget = BindOpt<CoreNativeAPI.Funcs.GetVector3Fn>(api.SkeletalMeshComponent_GetLookAtTarget);
        s_SkelSetLookAtTarget = BindOpt<CoreNativeAPI.Funcs.SetVector3Fn>(api.SkeletalMeshComponent_SetLookAtTarget);
        s_SkelGetHasRootMotion = BindOpt<ComponentNativeAPI.Funcs.EntityBoolQueryFn>(api.SkeletalMeshComponent_GetHasRootMotion);
        s_SkelGetRootMotionDelta = BindOpt<CoreNativeAPI.Funcs.GetVector3Fn>(api.SkeletalMeshComponent_GetRootMotionDelta);
        s_SkelGetSocketWorldTransform = BindOpt<ComponentNativeAPI.Funcs.GetSocketWorldTransformFn>(api.SkeletalMeshComponent_GetSocketWorldTransform);

        s_AnimSetTrigger = BindOpt<ComponentNativeAPI.Funcs.AnimatorSetTriggerFn>(api.AnimatorComponent_SetTrigger);
        s_AnimResetTrigger = BindOpt<ComponentNativeAPI.Funcs.AnimatorResetTriggerFn>(api.AnimatorComponent_ResetTrigger);
        s_CCGetGroundState = BindOpt<ComponentNativeAPI.Funcs.EntityReturnIntFn>(api.CharacterControllerComponent_GetGroundState);
        s_CCRequestJump = BindOpt<ComponentNativeAPI.Funcs.EntityPassFloatFn>(api.CharacterControllerComponent_RequestJump);
        s_CCCanJump = BindOpt<ComponentNativeAPI.Funcs.EntityBoolQueryFn>(api.CharacterControllerComponent_CanJump);
        s_CCGetCoyoteTime = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.CharacterControllerComponent_GetCoyoteTime);
        s_CCSetCoyoteTime = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.CharacterControllerComponent_SetCoyoteTime);
        s_CCGetJumpBufferTime = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.CharacterControllerComponent_GetJumpBufferTime);
        s_CCSetJumpBufferTime = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.CharacterControllerComponent_SetJumpBufferTime);
        s_CCGetAirControlFactor = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.CharacterControllerComponent_GetAirControlFactor);
        s_CCSetAirControlFactor = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.CharacterControllerComponent_SetAirControlFactor);
        s_CCGetSlopeSlideSpeed = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.CharacterControllerComponent_GetSlopeSlideSpeed);
        s_CCSetSlopeSlideSpeed = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.CharacterControllerComponent_SetSlopeSlideSpeed);
        s_CCGetRootMotionMode = BindOpt<ComponentNativeAPI.Funcs.EntityReturnIntFn>(api.CharacterControllerComponent_GetRootMotionMode);
        s_CCSetRootMotionMode = BindOpt<ComponentNativeAPI.Funcs.EntitySetIntFn>(api.CharacterControllerComponent_SetRootMotionMode);

        s_VCamGetPriority = BindOpt<ComponentNativeAPI.Funcs.EntityReturnIntFn>(api.VirtualCameraComponent_GetPriority);
        s_VCamSetPriority = BindOpt<ComponentNativeAPI.Funcs.EntitySetIntFn>(api.VirtualCameraComponent_SetPriority);
        s_VCamGetActive = BindOpt<ComponentNativeAPI.Funcs.EntityBoolQueryFn>(api.VirtualCameraComponent_GetActive);
        s_VCamSetActive = BindOpt<ComponentNativeAPI.Funcs.EntitySetBoolFn>(api.VirtualCameraComponent_SetActive);
        s_VCamGetMode = BindOpt<ComponentNativeAPI.Funcs.EntityReturnIntFn>(api.VirtualCameraComponent_GetMode);
        s_VCamSetMode = BindOpt<ComponentNativeAPI.Funcs.EntitySetIntFn>(api.VirtualCameraComponent_SetMode);
        s_VCamGetFov = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.VirtualCameraComponent_GetFov);
        s_VCamSetFov = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.VirtualCameraComponent_SetFov);
        s_VCamGetDynamicFovOffset = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.VirtualCameraComponent_GetDynamicFovOffset);
        s_VCamSetDynamicFovOffset = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.VirtualCameraComponent_SetDynamicFovOffset);
        s_VCamGetBlendDuration = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.VirtualCameraComponent_GetBlendDuration);
        s_VCamSetBlendDuration = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.VirtualCameraComponent_SetBlendDuration);
        s_VCamGetBlendCurve = BindOpt<ComponentNativeAPI.Funcs.EntityReturnIntFn>(api.VirtualCameraComponent_GetBlendCurve);
        s_VCamSetBlendCurve = BindOpt<ComponentNativeAPI.Funcs.EntitySetIntFn>(api.VirtualCameraComponent_SetBlendCurve);
        s_VCamGetFollowTarget = BindOpt<ComponentNativeAPI.Funcs.EntityReturnU64Fn>(api.VirtualCameraComponent_GetFollowTargetUUID);
        s_VCamSetFollowTarget = BindOpt<ComponentNativeAPI.Funcs.EntitySetU64Fn>(api.VirtualCameraComponent_SetFollowTargetUUID);
        s_VCamGetLookAtTarget = BindOpt<ComponentNativeAPI.Funcs.EntityReturnU64Fn>(api.VirtualCameraComponent_GetLookAtTargetUUID);
        s_VCamSetLookAtTarget = BindOpt<ComponentNativeAPI.Funcs.EntitySetU64Fn>(api.VirtualCameraComponent_SetLookAtTargetUUID);
        s_VCamGetFollowOffset = BindOpt<CoreNativeAPI.Funcs.GetVector3Fn>(api.VirtualCameraComponent_GetFollowOffset);
        s_VCamSetFollowOffset = BindOpt<CoreNativeAPI.Funcs.SetVector3Fn>(api.VirtualCameraComponent_SetFollowOffset);
        s_VCamGetYaw = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.VirtualCameraComponent_GetYaw);
        s_VCamSetYaw = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.VirtualCameraComponent_SetYaw);
        s_VCamGetPitch = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.VirtualCameraComponent_GetPitch);
        s_VCamSetPitch = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.VirtualCameraComponent_SetPitch);
        s_VCamGetDamping = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.VirtualCameraComponent_GetDamping);
        s_VCamSetDamping = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.VirtualCameraComponent_SetDamping);

        s_SpringGetTargetLen = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.SpringArmComponent_GetTargetArmLength);
        s_SpringSetTargetLen = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.SpringArmComponent_SetTargetArmLength);
        s_SpringGetCurrentLen = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.SpringArmComponent_GetCurrentArmLength);
        s_SpringGetProbeRadius = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.SpringArmComponent_GetProbeRadius);
        s_SpringSetProbeRadius = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.SpringArmComponent_SetProbeRadius);
        s_SpringGetPullInSpeed = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.SpringArmComponent_GetPullInSpeed);
        s_SpringSetPullInSpeed = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.SpringArmComponent_SetPullInSpeed);
        s_SpringGetEaseOutSpeed = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.SpringArmComponent_GetEaseOutSpeed);
        s_SpringSetEaseOutSpeed = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.SpringArmComponent_SetEaseOutSpeed);
        s_SpringGetMinDitherDist = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.SpringArmComponent_GetMinDitherDistance);
        s_SpringSetMinDitherDist = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.SpringArmComponent_SetMinDitherDistance);
        s_SpringGetSocketOffset = BindOpt<CoreNativeAPI.Funcs.GetVector3Fn>(api.SpringArmComponent_GetSocketOffset);
        s_SpringSetSocketOffset = BindOpt<CoreNativeAPI.Funcs.SetVector3Fn>(api.SpringArmComponent_SetSocketOffset);

        s_TDGetScale = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.TimeDilationComponent_GetLocalTimeScale);
        s_TDSetScale = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.TimeDilationComponent_SetLocalTimeScale);
        s_TDGetGroup = BindOpt<ComponentNativeAPI.Funcs.EntityReturnIntFn>(api.TimeDilationComponent_GetGroup);
        s_TDSetGroup = BindOpt<ComponentNativeAPI.Funcs.EntitySetIntFn>(api.TimeDilationComponent_SetGroup);

        s_TagAdd = BindOpt<ComponentNativeAPI.Funcs.EntityStrFn>(api.GameplayTagComponent_AddTag);
        s_TagRemove = BindOpt<ComponentNativeAPI.Funcs.EntityStrFn>(api.GameplayTagComponent_RemoveTag);
        s_TagClear = BindOpt<ComponentNativeAPI.Funcs.EntityVoidFn>(api.GameplayTagComponent_ClearTags);
        s_TagHas = BindOpt<ComponentNativeAPI.Funcs.EntityStrBoolFn>(api.GameplayTagComponent_HasTag);
        s_TagGetCsv = BindOpt<CoreNativeAPI.Funcs.GetStringFn>(api.GameplayTagComponent_GetTagsCsv);

        s_VfxGetHandle = BindOpt<ComponentNativeAPI.Funcs.EntityReturnU64Fn>(api.VfxEffectComponent_GetEffectHandle);
        s_VfxSetHandle = BindOpt<ComponentNativeAPI.Funcs.EntitySetU64Fn>(api.VfxEffectComponent_SetEffectHandle);
        s_VfxPlay = BindOpt<ComponentNativeAPI.Funcs.EntityVoidFn>(api.VfxEffectComponent_Play);
        s_VfxStop = BindOpt<ComponentNativeAPI.Funcs.EntityVoidFn>(api.VfxEffectComponent_Stop);
        s_VfxIsPlaying = BindOpt<ComponentNativeAPI.Funcs.EntityBoolQueryFn>(api.VfxEffectComponent_IsPlaying);
        s_VfxGetLoop = BindOpt<ComponentNativeAPI.Funcs.EntityBoolQueryFn>(api.VfxEffectComponent_GetLoop);
        s_VfxSetLoop = BindOpt<ComponentNativeAPI.Funcs.EntitySetBoolFn>(api.VfxEffectComponent_SetLoop);
        s_VfxGetSpeed = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.VfxEffectComponent_GetSpeed);
        s_VfxSetSpeed = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.VfxEffectComponent_SetSpeed);
        s_VfxGetScale = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.VfxEffectComponent_GetScale);
        s_VfxSetScale = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.VfxEffectComponent_SetScale);
        s_VfxSetDynInput = BindOpt<ComponentNativeAPI.Funcs.EntityIntFloatFn>(api.VfxEffectComponent_SetDynamicInput);

        s_TrailGetEmitting = BindOpt<ComponentNativeAPI.Funcs.EntityBoolQueryFn>(api.TrailRendererComponent_GetEmitting);
        s_TrailSetEmitting = BindOpt<ComponentNativeAPI.Funcs.EntitySetBoolFn>(api.TrailRendererComponent_SetEmitting);
        s_TrailGetLifetime = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.TrailRendererComponent_GetLifetime);
        s_TrailSetLifetime = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.TrailRendererComponent_SetLifetime);
        s_TrailGetStartWidth = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.TrailRendererComponent_GetStartWidth);
        s_TrailSetStartWidth = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.TrailRendererComponent_SetStartWidth);
        s_TrailGetEndWidth = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.TrailRendererComponent_GetEndWidth);
        s_TrailSetEndWidth = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.TrailRendererComponent_SetEndWidth);
        s_TrailClear = BindOpt<ComponentNativeAPI.Funcs.EntityVoidFn>(api.TrailRendererComponent_Clear);

        s_DecalGetOpacity = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.DecalComponent_GetOpacity);
        s_DecalSetOpacity = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.DecalComponent_SetOpacity);
        s_DecalGetLifetime = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.DecalComponent_GetLifetime);
        s_DecalSetLifetime = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.DecalComponent_SetLifetime);
        s_DecalGetFadeOut = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.DecalComponent_GetFadeOutDuration);
        s_DecalSetFadeOut = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.DecalComponent_SetFadeOutDuration);

        s_RevGetEnabled = BindOpt<ComponentNativeAPI.Funcs.EntityBoolQueryFn>(api.AudioReverbZoneComponent_GetEnabled);
        s_RevSetEnabled = BindOpt<ComponentNativeAPI.Funcs.EntitySetBoolFn>(api.AudioReverbZoneComponent_SetEnabled);
        s_RevGetMinDist = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.AudioReverbZoneComponent_GetMinDistance);
        s_RevSetMinDist = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.AudioReverbZoneComponent_SetMinDistance);
        s_RevGetMaxDist = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.AudioReverbZoneComponent_GetMaxDistance);
        s_RevSetMaxDist = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.AudioReverbZoneComponent_SetMaxDistance);
        s_RevGetDecay = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.AudioReverbZoneComponent_GetDecayTime);
        s_RevSetDecay = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.AudioReverbZoneComponent_SetDecayTime);
        s_RevGetWet = BindOpt<CoreNativeAPI.Funcs.GetFloatFn>(api.AudioReverbZoneComponent_GetWetLevel);
        s_RevSetWet = BindOpt<CoreNativeAPI.Funcs.SetFloatFn>(api.AudioReverbZoneComponent_SetWetLevel);

        s_Initialized = true;
    }

    internal static void AnimatorComponent_SetFloat(ulong entityID, string paramName, float value)
    {
        EnsureInitialized();
        IntPtr paramNamePtr = Marshal.StringToHGlobalAnsi(paramName);
        try { s_AnimatorSetFloat?.Invoke(entityID, paramNamePtr, value); }
        finally { Marshal.FreeHGlobal(paramNamePtr); }
    }

    internal static void AnimatorComponent_GetFloat(ulong entityID, string paramName, out float result)
    {
        EnsureInitialized();
        result = 0.0f;
        IntPtr paramNamePtr = Marshal.StringToHGlobalAnsi(paramName);
        try { s_AnimatorGetFloat?.Invoke(entityID, paramNamePtr, out result); }
        finally { Marshal.FreeHGlobal(paramNamePtr); }
    }

    internal static void AnimatorComponent_SetInt(ulong entityID, string paramName, int value)
    {
        EnsureInitialized();
        IntPtr paramNamePtr = Marshal.StringToHGlobalAnsi(paramName);
        try { s_AnimatorSetInt?.Invoke(entityID, paramNamePtr, value); }
        finally { Marshal.FreeHGlobal(paramNamePtr); }
    }

    internal static void AnimatorComponent_GetInt(ulong entityID, string paramName, out int result)
    {
        EnsureInitialized();
        result = 0;
        IntPtr paramNamePtr = Marshal.StringToHGlobalAnsi(paramName);
        try { s_AnimatorGetInt?.Invoke(entityID, paramNamePtr, out result); }
        finally { Marshal.FreeHGlobal(paramNamePtr); }
    }

    internal static void AnimatorComponent_SetBool(ulong entityID, string paramName, bool value)
    {
        EnsureInitialized();
        IntPtr paramNamePtr = Marshal.StringToHGlobalAnsi(paramName);
        try { s_AnimatorSetBool?.Invoke(entityID, paramNamePtr, value); }
        finally { Marshal.FreeHGlobal(paramNamePtr); }
    }

    internal static void AnimatorComponent_GetBool(ulong entityID, string paramName, out bool result)
    {
        EnsureInitialized();
        result = false;
        IntPtr paramNamePtr = Marshal.StringToHGlobalAnsi(paramName);
        try { s_AnimatorGetBool?.Invoke(entityID, paramNamePtr, out result); }
        finally { Marshal.FreeHGlobal(paramNamePtr); }
    }

    internal static void AnimatorComponent_SetString(ulong entityID, string paramName, string value)
    {
        EnsureInitialized();
        IntPtr paramNamePtr = Marshal.StringToHGlobalAnsi(paramName);
        IntPtr valPtr = Marshal.StringToHGlobalAnsi(value);
        try { s_AnimatorSetString?.Invoke(entityID, paramNamePtr, valPtr); }
        finally { Marshal.FreeHGlobal(paramNamePtr); Marshal.FreeHGlobal(valPtr); }
    }

    internal static string AnimatorComponent_GetString(ulong entityID, string paramName)
    {
        EnsureInitialized();
        IntPtr paramNamePtr = Marshal.StringToHGlobalAnsi(paramName);
        IntPtr resPtr = IntPtr.Zero;
        try
        {
            s_AnimatorGetString?.Invoke(entityID, paramNamePtr, out resPtr);
            return resPtr != IntPtr.Zero ? Marshal.PtrToStringAnsi(resPtr) ?? string.Empty : string.Empty;
        }
        finally { Marshal.FreeHGlobal(paramNamePtr); }
    }

    internal static void AnimatorComponent_SetState(ulong entityID, string stateName)
    {
        EnsureInitialized();
        IntPtr stateNamePtr = Marshal.StringToHGlobalAnsi(stateName);
        try { s_AnimatorSetState?.Invoke(entityID, stateNamePtr); }
        finally { Marshal.FreeHGlobal(stateNamePtr); }
    }

    internal static string AnimatorComponent_GetCurrentStateName(ulong entityID)
    {
        EnsureInitialized();
        IntPtr resPtr = IntPtr.Zero;
        s_AnimatorGetCurrentStateName?.Invoke(entityID, out resPtr);
        return resPtr != IntPtr.Zero ? Marshal.PtrToStringAnsi(resPtr) ?? string.Empty : string.Empty;
    }

    private static void EnsureInitialized()
    {
        if (!s_Initialized)
            throw new InvalidOperationException("InternalCalls bridge is not initialized.");
    }

    internal static void Scene_GetScreenToWorldRay(float x, float y, out Mathf.Vector3 outOrigin, out Mathf.Vector3 outDirection)
    {
        EnsureInitialized();
        s_SceneGetScreenToWorldRay!(x, y, out NativeObject.Vector3 origin, out NativeObject.Vector3 dir);
        outOrigin = NativeObject.ToManaged(origin);
        outDirection = NativeObject.ToManaged(dir);
    }

    internal static unsafe ulong Scene_Raycast(Mathf.Vector3 origin, Mathf.Vector3 direction, float maxDistance, uint layerMask,
                                               out Mathf.Vector3 hitPoint, out Mathf.Vector3 hitNormal)
    {
        EnsureInitialized();
        NativeObject.Vector3 nOrigin = NativeObject.ToNative(origin);
        NativeObject.Vector3 nDirection = NativeObject.ToNative(direction);
        NativeObject.Vector3 nHitPoint  = default;
        NativeObject.Vector3 nHitNormal = default;
        ulong id = s_SceneRaycast!(
            ref nOrigin, ref nDirection,
            maxDistance, layerMask, &nHitPoint, &nHitNormal);
        hitPoint  = NativeObject.ToManaged(nHitPoint);
        hitNormal = NativeObject.ToManaged(nHitNormal);
        return id;
    }

    internal static ulong Scene_GetPrimaryCamera()
    {
        EnsureInitialized();
        return s_SceneGetPrimaryCamera!();
    }

    internal static bool Entity_HasComponent(ulong entityID, Type componentType)
    {
        EnsureInitialized();

        string typeName = componentType?.FullName ?? componentType?.Name ?? string.Empty;
        IntPtr ptr = NativeObject.StringToUtf8(typeName);
        try
        {
            return s_EntityHasComponent!(entityID, ptr);
        }
        finally
        {
            Marshal.FreeCoTaskMem(ptr);
        }
    }

    internal static void Entity_AddComponent(ulong entityID, Type componentType)
    {
        EnsureInitialized();

        string typeName = componentType?.FullName ?? componentType?.Name ?? string.Empty;
        IntPtr ptr = NativeObject.StringToUtf8(typeName);
        try
        {
            s_EntityAddComponent!(entityID, ptr);
        }
        finally
        {
            Marshal.FreeCoTaskMem(ptr);
        }
    }

    internal static ulong Entity_FindEntity(string name)
    {
        EnsureInitialized();

        IntPtr ptr = NativeObject.StringToUtf8(name);
        try
        {
            return s_EntityFindEntityByName!(ptr);
        }
        finally
        {
            Marshal.FreeCoTaskMem(ptr);
        }
    }

    internal static ulong Entity_FindChildEntity(ulong entityID, string childName)
    {
        EnsureInitialized();

        IntPtr ptr = NativeObject.StringToUtf8(childName);
        try
        {
            return s_EntityFindChildEntityByName!(entityID, ptr);
        }
        finally
        {
            Marshal.FreeCoTaskMem(ptr);
        }
    }

    internal static bool Entity_IsParent(ulong entityID, ulong parentEntityID)
    {
        EnsureInitialized();
        return s_EntityIsParent!(entityID, parentEntityID);
    }

    internal static ulong Entity_GetParent(ulong entityID)
    {
        EnsureInitialized();
        return s_EntityGetParent!(entityID);
    }

    internal static ulong Entity_Instantiate(string name, Mathf.Vector3 value)
    {
        EnsureInitialized();
        IntPtr ptr = NativeObject.StringToUtf8(name);
        try
        {
            NativeObject.Vector3 nativeVal = NativeObject.ToNative(value);
            return s_EntityInstantiateWithName!(ptr, ref nativeVal);
        }
        finally
        {
            Marshal.FreeCoTaskMem(ptr);
        }
    }

    internal static ulong Entity_Instantiate(ulong entityID, Mathf.Vector3 value)
    {
        EnsureInitialized();
        NativeObject.Vector3 nativeVal = NativeObject.ToNative(value);
        return s_EntityInstantiate!(entityID, ref nativeVal);
    }

    internal static void Entity_Destroy(ulong entityID)
    {
        EnsureInitialized();
        s_EntityDestroy!(entityID);
    }

    internal static void Entity_SetVisibility(ulong entityID, bool value)
    {
        EnsureInitialized();
        s_EntitySetVisibility!(entityID, value);
    }

    internal static void Entity_GetVisibility(ulong entityID, out bool result)
    {
        EnsureInitialized();
        s_EntityGetVisibility!(entityID, out result);
    }

    internal static string Entity_GetName(ulong entityID)
    {
        EnsureInitialized();
        IntPtr namePtr = s_EntityGetName!(entityID);
        return NativeObject.Utf8ToString(namePtr) ?? string.Empty;
    }

    internal static bool WidgetComponent_HasButton(ulong entityID, string buttonName)
    {
        EnsureInitialized();

        IntPtr buttonNamePtr = NativeObject.StringToUtf8(buttonName);
        try
        {
            return s_WidgetComponentHasButton!(entityID, buttonNamePtr);
        }
        finally
        {
            Marshal.FreeCoTaskMem(buttonNamePtr);
        }
    }

    internal static bool WidgetComponent_AddButtonEventCallback(ulong entityID, string buttonName, int eventType, string methodName)
    {
        EnsureInitialized();

        IntPtr buttonNamePtr = NativeObject.StringToUtf8(buttonName);
        IntPtr methodNamePtr = NativeObject.StringToUtf8(methodName);
        try
        {
            return s_WidgetComponentAddButtonEventCallback!(entityID, buttonNamePtr, eventType, methodNamePtr);
        }
        finally
        {
            Marshal.FreeCoTaskMem(buttonNamePtr);
            Marshal.FreeCoTaskMem(methodNamePtr);
        }
    }

    internal static bool WidgetComponent_RemoveButtonEventCallback(ulong entityID, string buttonName, int eventType, string methodName)
    {
        EnsureInitialized();

        IntPtr buttonNamePtr = NativeObject.StringToUtf8(buttonName);
        IntPtr methodNamePtr = NativeObject.StringToUtf8(methodName);
        try
        {
            return s_WidgetComponentRemoveButtonEventCallback!(entityID, buttonNamePtr, eventType, methodNamePtr);
        }
        finally
        {
            Marshal.FreeCoTaskMem(buttonNamePtr);
            Marshal.FreeCoTaskMem(methodNamePtr);
        }
    }

    internal static bool AudioSourceComponent_HasAudio(ulong entityID)
    {
        EnsureInitialized();
        return s_AudioSourceHasAudio!(entityID);
    }

    internal static void AudioSourceComponent_Play(ulong entityID)
    {
        EnsureInitialized();
        s_AudioSourcePlay!(entityID);
    }

    internal static void AudioSourceComponent_Stop(ulong entityID)
    {
        EnsureInitialized();
        s_AudioSourceStop!(entityID);
    }

    internal static void AudioSourceComponent_Pause(ulong entityID)
    {
        EnsureInitialized();
        s_AudioSourcePause!(entityID);
    }

    internal static void AudioSourceComponent_Resume(ulong entityID)
    {
        EnsureInitialized();
        s_AudioSourceResume!(entityID);
    }

    internal static void AudioSourceComponent_GetVolume(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_AudioSourceGetVolume!(entityID, out result);
    }

    internal static void AudioSourceComponent_SetVolume(ulong entityID, float value)
    {
        EnsureInitialized();
        s_AudioSourceSetVolume!(entityID, value);
    }

    internal static void AudioSourceComponent_GetPitch(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_AudioSourceGetPitch!(entityID, out result);
    }

    internal static void AudioSourceComponent_SetPitch(ulong entityID, float value)
    {
        EnsureInitialized();
        s_AudioSourceSetPitch!(entityID, value);
    }

    internal static void AudioSourceComponent_GetPan(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_AudioSourceGetPan!(entityID, out result);
    }

    internal static void AudioSourceComponent_SetPan(ulong entityID, float value)
    {
        EnsureInitialized();
        s_AudioSourceSetPan!(entityID, value);
    }

    internal static void AudioSourceComponent_GetPlayOnStart(ulong entityID, out bool result)
    {
        EnsureInitialized();
        s_AudioSourceGetPlayOnStart!(entityID, out result);
    }

    internal static void AudioSourceComponent_SetPlayOnStart(ulong entityID, bool value)
    {
        EnsureInitialized();
        s_AudioSourceSetPlayOnStart!(entityID, value);
    }

    internal static void AudioSourceComponent_GetLoop(ulong entityID, out bool result)
    {
        EnsureInitialized();
        s_AudioSourceGetLoop!(entityID, out result);
    }

    internal static void AudioSourceComponent_SetLoop(ulong entityID, bool value)
    {
        EnsureInitialized();
        s_AudioSourceSetLoop!(entityID, value);
    }

    internal static bool AudioSourceComponent_AddReverbDSP(ulong entityID, float decayTime, float earlyDelay, float lateDelay, float highFrequencyReference, float diffusion, float density, float lowShelfGain, float highCut, float dryLevel, float wetLevel)
    {
        EnsureInitialized();
        return s_AudioSourceAddReverbDsp!(entityID, decayTime, earlyDelay, lateDelay, highFrequencyReference, diffusion, density, lowShelfGain, highCut, dryLevel, wetLevel);
    }

    internal static bool AudioSourceComponent_AddDistortionDSP(ulong entityID, float distortionLevel)
    {
        EnsureInitialized();
        return s_AudioSourceAddDistortionDsp!(entityID, distortionLevel);
    }

    internal static bool AudioSourceComponent_AddChorusDSP(ulong entityID, float mix, float rate, float depth)
    {
        EnsureInitialized();
        return s_AudioSourceAddChorusDsp!(entityID, mix, rate, depth);
    }

    internal static bool AudioSourceComponent_AddCompressorDSP(ulong entityID, float threshold, float ratio, float release, float gainMakeup, bool useSidechain)
    {
        EnsureInitialized();
        return s_AudioSourceAddCompressorDsp!(entityID, threshold, ratio, release, gainMakeup, useSidechain);
    }

    internal static bool AudioSourceComponent_AddDelayDSP(ulong entityID, float delayMs, float feedback)
    {
        EnsureInitialized();
        return s_AudioSourceAddDelayDsp!(entityID, delayMs, feedback);
    }

    internal static void AudioSourceComponent_ClearDSPs(ulong entityID)
    {
        EnsureInitialized();
        s_AudioSourceClearDsps!(entityID);
    }

    private static readonly System.Collections.Concurrent.ConcurrentDictionary<ulong, WeakReference<object>> s_ScriptInstances = new();

    internal static void RegisterScriptInstance(ulong entityID, object instance)
    {
        if (entityID == 0 || entityID == ulong.MaxValue || instance == null)
            return;
        if (instance.GetType() == typeof(Ignite.Entity))
            return;
        s_ScriptInstances[entityID] = new WeakReference<object>(instance);
    }

    internal static void UnregisterScriptInstance(ulong entityID, object instance)
    {
        if (entityID == 0)
            return;
        if (s_ScriptInstances.TryGetValue(entityID, out var existing) &&
            (!existing.TryGetTarget(out var target) || ReferenceEquals(target, instance)))
        {
            s_ScriptInstances.TryRemove(entityID, out _);
        }
    }

    internal static object? GetScriptInstance(ulong entityID)
    {
        if (entityID == 0)
            return null;
        if (s_ScriptInstances.TryGetValue(entityID, out var weakRef) && weakRef.TryGetTarget(out var inst))
            return inst;
        return null;
    }

    internal static void TransformComponent_GetForward(ulong entityID, out Mathf.Vector3 result)
    {
        EnsureInitialized();
        s_TransformGetForward!(entityID, out NativeObject.Vector3 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void TransformComponent_SetForward(ulong entityID, Mathf.Vector3 result)
    {
        EnsureInitialized();
        NativeObject.Vector3 nativeVal = NativeObject.ToNative(result);
        s_TransformSetForward!(entityID, ref nativeVal);
    }

    internal static void TransformComponent_GetRight(ulong entityID, out Mathf.Vector3 result)
    {
        EnsureInitialized();
        s_TransformGetRight!(entityID, out NativeObject.Vector3 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void TransformComponent_SetRight(ulong entityID, Mathf.Vector3 result)
    {
        EnsureInitialized();
        NativeObject.Vector3 nativeVal = NativeObject.ToNative(result);
        s_TransformSetRight!(entityID, ref nativeVal);
    }

    internal static void TransformComponent_GetUp(ulong entityID, out Mathf.Vector3 result)
    {
        EnsureInitialized();
        s_TransformGetUp!(entityID, out NativeObject.Vector3 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void TransformComponent_SetUp(ulong entityID, Mathf.Vector3 result)
    {
        EnsureInitialized();
        NativeObject.Vector3 nativeVal = NativeObject.ToNative(result);
        s_TransformSetUp!(entityID, ref nativeVal);
    }

    internal static void TransformComponent_GetTranslation(ulong entityID, out Mathf.Vector3 result)
    {
        EnsureInitialized();
        s_TransformGetTranslation!(entityID, out NativeObject.Vector3 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void TransformComponent_SetTranslation(ulong entityID, Mathf.Vector3 value)
    {
        EnsureInitialized();
        NativeObject.Vector3 nativeVal = NativeObject.ToNative(value);
        s_TransformSetTranslation!(entityID, ref nativeVal);
    }

    internal static void TransformComponent_GetRotation(ulong entityID, out Mathf.Quaternion result)
    {
        EnsureInitialized();
        s_TransformGetRotation!(entityID, out NativeObject.Quaternion native);
        result = NativeObject.ToManaged(native);
    }

    internal static void TransformComponent_SetRotation(ulong entityID, Mathf.Quaternion value)
    {
        EnsureInitialized();
        NativeObject.Quaternion nativeVal = NativeObject.ToNative(value);
        s_TransformSetRotation!(entityID, ref nativeVal);
    }

    internal static void TransformComponent_GetEulerAngles(ulong entityID, out Mathf.Vector3 result)
    {
        EnsureInitialized();
        s_TransformGetEulerAngles!(entityID, out NativeObject.Vector3 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void TransformComponent_SetEulerAngles(ulong entityID, Mathf.Vector3 value)
    {
        EnsureInitialized();
        NativeObject.Vector3 nativeVal = NativeObject.ToNative(value);
        s_TransformSetEulerAngles!(entityID, ref nativeVal);
    }

    internal static void TransformComponent_GetScale(ulong entityID, out Mathf.Vector3 result)
    {
        EnsureInitialized();
        s_TransformGetScale!(entityID, out NativeObject.Vector3 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void TransformComponent_SetScale(ulong entityID, Mathf.Vector3 value)
    {
        EnsureInitialized();
        NativeObject.Vector3 nativeVal = NativeObject.ToNative(value);
        s_TransformSetScale!(entityID, ref nativeVal);
    }


    internal static void Sprite2DComponent_SetColor(ulong entityID, Mathf.Vector4 value)
    {
        EnsureInitialized();
        NativeObject.Vector4 nativeVal = NativeObject.ToNative(value);
        s_Sprite2DSetColor!(entityID, ref nativeVal);
    }

    internal static void Sprite2DComponent_GetColor(ulong entityID, out Mathf.Vector4 result)
    {
        EnsureInitialized();
        s_Sprite2DGetColor!(entityID, out NativeObject.Vector4 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void Sprite2DComponent_SetTilingFactor(ulong entityID, Mathf.Vector2 value)
    {
        EnsureInitialized();
        NativeObject.Vector2 nativeVal = NativeObject.ToNative(value);
        s_Sprite2DSetTilingFactor!(entityID, ref nativeVal);
    }

    internal static void Sprite2DComponent_GetTilingFactor(ulong entityID, out Mathf.Vector2 result)
    {
        EnsureInitialized();
        s_Sprite2DGetTilingFactor!(entityID, out NativeObject.Vector2 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void Circle2DComponent_SetColor(ulong entityID, Mathf.Vector4 value)
    {
        EnsureInitialized();
        NativeObject.Vector4 nativeVal = NativeObject.ToNative(value);
        s_Circle2DSetColor!(entityID, ref nativeVal);
    }

    internal static void Circle2DComponent_GetColor(ulong entityID, out Mathf.Vector4 result)
    {
        EnsureInitialized();
        s_Circle2DGetColor!(entityID, out NativeObject.Vector4 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void Rigidbody2DComponent_GetType(ulong entityID, out int result)
    {
        EnsureInitialized();
        s_Rigidbody2DGetType!(entityID, out result);
    }

    internal static void Rigidbody2DComponent_SetType(ulong entityID, int value)
    {
        EnsureInitialized();
        s_Rigidbody2DSetType!(entityID, value);
    }

    internal static void Rigidbody2DComponent_GetLinearVelocity(ulong entityID, out Mathf.Vector2 result)
    {
        EnsureInitialized();
        s_Rigidbody2DGetLinearVelocity!(entityID, out NativeObject.Vector2 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void Rigidbody2DComponent_SetLinearVelocity(ulong entityID, Mathf.Vector2 value)
    {
        EnsureInitialized();
        NativeObject.Vector2 nativeVal = NativeObject.ToNative(value);
        s_Rigidbody2DSetLinearVelocity!(entityID, ref nativeVal);
    }

    internal static void Rigidbody2DComponent_GetAngularVelocity(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_Rigidbody2DGetAngularVelocity!(entityID, out result);
    }

    internal static void Rigidbody2DComponent_SetAngularVelocity(ulong entityID, float value)
    {
        EnsureInitialized();
        s_Rigidbody2DSetAngularVelocity!(entityID, value);
    }

    internal static void Rigidbody2DComponent_GetGravityScale(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_Rigidbody2DGetGravityScale!(entityID, out result);
    }

    internal static void Rigidbody2DComponent_SetGravityScale(ulong entityID, float value)
    {
        EnsureInitialized();
        s_Rigidbody2DSetGravityScale!(entityID, value);
    }

    internal static void Rigidbody2DComponent_GetLinearDamping(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_Rigidbody2DGetLinearDamping!(entityID, out result);
    }

    internal static void Rigidbody2DComponent_SetLinearDamping(ulong entityID, float value)
    {
        EnsureInitialized();
        s_Rigidbody2DSetLinearDamping!(entityID, value);
    }

    internal static void Rigidbody2DComponent_GetAngularDamping(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_Rigidbody2DGetAngularDamping!(entityID, out result);
    }

    internal static void Rigidbody2DComponent_SetAngularDamping(ulong entityID, float value)
    {
        EnsureInitialized();
        s_Rigidbody2DSetAngularDamping!(entityID, value);
    }

    internal static void Rigidbody2DComponent_GetIsAwake(ulong entityID, out bool result)
    {
        EnsureInitialized();
        s_Rigidbody2DGetIsAwake!(entityID, out result);
    }

    internal static void Rigidbody2DComponent_SetIsAwake(ulong entityID, bool value)
    {
        EnsureInitialized();
        s_Rigidbody2DSetIsAwake!(entityID, value);
    }

    internal static void Rigidbody2DComponent_GetIsEnabled(ulong entityID, out bool result)
    {
        EnsureInitialized();
        s_Rigidbody2DGetIsEnabled!(entityID, out result);
    }

    internal static void Rigidbody2DComponent_SetIsEnabled(ulong entityID, bool value)
    {
        EnsureInitialized();
        s_Rigidbody2DSetIsEnabled!(entityID, value);
    }

    internal static void Rigidbody2DComponent_GetIsSleepingEnabled(ulong entityID, out bool result)
    {
        EnsureInitialized();
        s_Rigidbody2DGetIsSleepingEnabled!(entityID, out result);
    }

    internal static void Rigidbody2DComponent_SetIsSleepingEnabled(ulong entityID, bool value)
    {
        EnsureInitialized();
        s_Rigidbody2DSetIsSleepingEnabled!(entityID, value);
    }

    internal static void Rigidbody2DComponent_ApplyForce(ulong entityID, Mathf.Vector2 force, Mathf.Vector2 point, bool wake)
    {
        EnsureInitialized();
        s_Rigidbody2DApplyForce!(entityID, NativeObject.ToNative(force), NativeObject.ToNative(point), wake);
    }

    internal static void Rigidbody2DComponent_ApplyForceToCenter(ulong entityID, Mathf.Vector2 force, bool wake)
    {
        EnsureInitialized();
        s_Rigidbody2DApplyForceToCenter!(entityID, NativeObject.ToNative(force), wake);
    }

    internal static void Rigidbody2DComponent_ApplyLinearImpulse(ulong entityID, Mathf.Vector2 impulse, Mathf.Vector2 point, bool wake)
    {
        EnsureInitialized();
        s_Rigidbody2DApplyLinearImpulse!(entityID, NativeObject.ToNative(impulse), NativeObject.ToNative(point), wake);
    }

    internal static void Rigidbody2DComponent_ApplyLinearImpulseToCenter(ulong entityID, Mathf.Vector2 impulse, bool wake)
    {
        EnsureInitialized();
        s_Rigidbody2DApplyLinearImpulseToCenter!(entityID, NativeObject.ToNative(impulse), wake);
    }

    internal static void Rigidbody2DComponent_ApplyAngularImpulse(ulong entityID, float impulse, bool wake)
    {
        EnsureInitialized();
        s_Rigidbody2DApplyAngularImpulse!(entityID, impulse, wake);
    }

    internal static void Rigidbody2DComponent_ApplyTorque(ulong entityID, float torque, bool wake)
    {
        EnsureInitialized();
        s_Rigidbody2DApplyTorque!(entityID, torque, wake);
    }

    internal static void Rigidbody2DComponent_GetMass(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_Rigidbody2DGetMass!(entityID, out result);
    }

    internal static void Rigidbody2DComponent_GetIsBullet(ulong entityID, out bool result)
    {
        EnsureInitialized();
        s_Rigidbody2DGetIsBullet!(entityID, out result);
    }

    internal static void Rigidbody2DComponent_SetIsBullet(ulong entityID, bool value)
    {
        EnsureInitialized();
        s_Rigidbody2DSetIsBullet!(entityID, value);
    }

    internal static void BoxCollider2DComponent_GetSize(ulong entityID, out Mathf.Vector2 result)
    {
        EnsureInitialized();
        s_BoxCollider2DGetSize!(entityID, out NativeObject.Vector2 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void BoxCollider2DComponent_SetSize(ulong entityID, Mathf.Vector2 value)
    {
        EnsureInitialized();
        var v = NativeObject.ToNative(value);
        s_BoxCollider2DSetSize!(entityID, ref v);
    }

    internal static void BoxCollider2DComponent_GetOffset(ulong entityID, out Mathf.Vector2 result)
    {
        EnsureInitialized();
        s_BoxCollider2DGetOffset!(entityID, out NativeObject.Vector2 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void BoxCollider2DComponent_SetOffset(ulong entityID, Mathf.Vector2 value)
    {
        EnsureInitialized();
        var v = NativeObject.ToNative(value);
        s_BoxCollider2DSetOffset!(entityID, ref v);
    }

    internal static void BoxCollider2DComponent_GetRestitution(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_BoxCollider2DGetRestitution!(entityID, out result);
    }

    internal static void BoxCollider2DComponent_SetRestitution(ulong entityID, float value)
    {
        EnsureInitialized();
        s_BoxCollider2DSetRestitution!(entityID, value);
    }

    internal static void BoxCollider2DComponent_GetFriction(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_BoxCollider2DGetFriction!(entityID, out result);
    }

    internal static void BoxCollider2DComponent_SetFriction(ulong entityID, float value)
    {
        EnsureInitialized();
        s_BoxCollider2DSetFriction!(entityID, value);
    }

    internal static void BoxCollider2DComponent_GetDensity(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_BoxCollider2DGetDensity!(entityID, out result);
    }

    internal static void BoxCollider2DComponent_SetDensity(ulong entityID, float value)
    {
        EnsureInitialized();
        s_BoxCollider2DSetDensity!(entityID, value);
    }

    internal static void BoxCollider2DComponent_GetIsSensor(ulong entityID, out bool result)
    {
        EnsureInitialized();
        s_BoxCollider2DGetIsSensor!(entityID, out result);
    }

    internal static void BoxCollider2DComponent_SetIsSensor(ulong entityID, bool value)
    {
        EnsureInitialized();
        s_BoxCollider2DSetIsSensor!(entityID, value);
    }

    internal static void CircleCollider2DComponent_GetCenter(ulong entityID, out Mathf.Vector2 result)
    {
        EnsureInitialized();
        s_CircleCollider2DGetCenter!(entityID, out NativeObject.Vector2 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void CircleCollider2DComponent_SetCenter(ulong entityID, Mathf.Vector2 value)
    {
        EnsureInitialized();
        var v = NativeObject.ToNative(value);
        s_CircleCollider2DSetCenter!(entityID, ref v);
    }

    internal static void CircleCollider2DComponent_GetRadius(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_CircleCollider2DGetRadius!(entityID, out float native);
        result = native;
    }

    internal static void CircleCollider2DComponent_SetRadius(ulong entityID, float value)
    {
        EnsureInitialized();
        s_CircleCollider2DSetRadius!(entityID, value);
    }

    internal static void CircleCollider2DComponent_GetRestitution(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_CircleCollider2DGetRestitution!(entityID, out result);
    }

    internal static void CircleCollider2DComponent_SetRestitution(ulong entityID, float value)
    {
        EnsureInitialized();
        s_CircleCollider2DSetRestitution!(entityID, value);
    }

    internal static void CircleCollider2DComponent_GetFriction(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_CircleCollider2DGetFriction!(entityID, out result);
    }

    internal static void CircleCollider2DComponent_SetFriction(ulong entityID, float value)
    {
        EnsureInitialized();
        s_CircleCollider2DSetFriction!(entityID, value);
    }

    internal static void CircleCollider2DComponent_GetDensity(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_CircleCollider2DGetDensity!(entityID, out result);
    }

    internal static void CircleCollider2DComponent_SetDensity(ulong entityID, float value)
    {
        EnsureInitialized();
        s_CircleCollider2DSetDensity!(entityID, value);
    }

    internal static void CircleCollider2DComponent_GetIsSensor(ulong entityID, out bool result)
    {
        EnsureInitialized();
        s_CircleCollider2DGetIsSensor!(entityID, out result);
    }

    internal static void CircleCollider2DComponent_SetIsSensor(ulong entityID, bool value)
    {
        EnsureInitialized();
        s_CircleCollider2DSetIsSensor!(entityID, value);
    }

    internal static void TextComponent_SetText(ulong entityID, string value)
    {
        EnsureInitialized();
        IntPtr ptr = NativeObject.StringToUtf8(value);
        try
        {
            s_TextComponentSetText!(entityID, ptr);
        }
        finally
        {
            Marshal.FreeCoTaskMem(ptr);
        }
    }

    internal static void TextComponent_GetText(ulong entityID, out string result)
    {
        EnsureInitialized();
        s_TextComponentGetText!(entityID, out IntPtr ptr);
        try
        {
            result = Marshal.PtrToStringUTF8(ptr) ?? "<invalid>";
        }
        finally
        {
            if (ptr != IntPtr.Zero)
                Marshal.FreeCoTaskMem(ptr);
        }
    }

    internal static void TextComponent_SetColor(ulong entityID, Mathf.Vector4 value)
    {
        EnsureInitialized();
        var v = NativeObject.ToNative(value);
        s_TextComponentSetColor!(entityID, ref v);
    }

    internal static void TextComponent_GetColor(ulong entityID, out Mathf.Vector4 result)
    {
        EnsureInitialized();
        s_TextComponentGetColor!(entityID, out NativeObject.Vector4 outResult);
        result = NativeObject.ToManaged(outResult);
    }

    internal static void TextComponent_SetKerning(ulong entityID, float value)
    {
        EnsureInitialized();
        s_TextComponentSetKerning!(entityID, value);
    }

    internal static void TextComponent_GetKerning(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_TextComponentGetKerning!(entityID, out result);
    }

    internal static void TextComponent_SetLineSpacing(ulong entityID, float value)
    {
        EnsureInitialized();
        s_TextComponentSetLineSpacing!(entityID, value);
    }

    internal static void TextComponent_GetLineSpacing(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_TextComponentGetLineSpacing!(entityID, out result);
    }

    // =========================================================================
    // Widget Label
    // =========================================================================

    internal static bool WidgetComponent_HasLabel(ulong entityID, string labelName)
    {
        EnsureInitialized();
        IntPtr ptr = NativeObject.StringToUtf8(labelName);
        try { return s_WidgetComponentHasLabel!(entityID, ptr); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static string WidgetComponent_GetLabelText(ulong entityID, string labelName)
    {
        EnsureInitialized();
        IntPtr namePtr = NativeObject.StringToUtf8(labelName);
        try
        {
            s_WidgetComponentGetLabelText!(entityID, namePtr, out IntPtr result);
            return NativeObject.Utf8ToString(result)!;
        }
        finally { Marshal.FreeCoTaskMem(namePtr); }
    }

    internal static void WidgetComponent_SetLabelText(ulong entityID, string labelName, string text)
    {
        EnsureInitialized();
        IntPtr namePtr = NativeObject.StringToUtf8(labelName);
        IntPtr textPtr = NativeObject.StringToUtf8(text);
        try { s_WidgetComponentSetLabelText!(entityID, namePtr, textPtr); }
        finally { Marshal.FreeCoTaskMem(namePtr); Marshal.FreeCoTaskMem(textPtr); }
    }

    internal static void WidgetComponent_GetLabelColor(ulong entityID, string labelName, out Mathf.Vector4 result)
    {
        EnsureInitialized();
        IntPtr ptr = NativeObject.StringToUtf8(labelName);
        try { s_WidgetComponentGetLabelColor!(entityID, ptr, out NativeObject.Vector4 native); result = NativeObject.ToManaged(native); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static void WidgetComponent_SetLabelColor(ulong entityID, string labelName, Mathf.Vector4 color)
    {
        EnsureInitialized();
        IntPtr ptr = NativeObject.StringToUtf8(labelName);
        NativeObject.Vector4 native = NativeObject.ToNative(color);
        try { s_WidgetComponentSetLabelColor!(entityID, ptr, ref native); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static void WidgetComponent_GetLabelFontSize(ulong entityID, string labelName, out float result)
    {
        EnsureInitialized();
        IntPtr ptr = NativeObject.StringToUtf8(labelName);
        try { s_WidgetComponentGetLabelFontSize!(entityID, ptr, out result); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static void WidgetComponent_SetLabelFontSize(ulong entityID, string labelName, float size)
    {
        EnsureInitialized();
        IntPtr ptr = NativeObject.StringToUtf8(labelName);
        try { s_WidgetComponentSetLabelFontSize!(entityID, ptr, size); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    // =========================================================================
    // Widget Image
    // =========================================================================

    internal static bool WidgetComponent_HasImage(ulong entityID, string imageName)
    {
        EnsureInitialized();
        IntPtr ptr = NativeObject.StringToUtf8(imageName);
        try { return s_WidgetComponentHasImage!(entityID, ptr); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static ulong WidgetComponent_GetImageHandle(ulong entityID, string imageName)
    {
        EnsureInitialized();
        IntPtr ptr = NativeObject.StringToUtf8(imageName);
        try { s_WidgetComponentGetImageHandle!(entityID, ptr, out ulong result); return result; }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static void WidgetComponent_SetImageHandle(ulong entityID, string imageName, ulong handle)
    {
        EnsureInitialized();
        IntPtr ptr = NativeObject.StringToUtf8(imageName);
        try { s_WidgetComponentSetImageHandle!(entityID, ptr, handle); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    // RigidbodyComponent (3D) wrappers
    internal static void RigidbodyComponent_GetType(ulong entityID, out int result)
    {
        EnsureInitialized();
        s_RigidbodyGetType!(entityID, out result);
    }

    internal static void RigidbodyComponent_GetLayer(ulong entityID, out uint result)
    {
        EnsureInitialized();
        s_RigidbodyGetLayer!(entityID, out result);
    }

    internal static void RigidbodyComponent_SetLayer(ulong entityID, uint value)
    {
        EnsureInitialized();
        s_RigidbodySetLayer!(entityID, value);
    }

    internal static void RigidbodyComponent_SetType(ulong entityID, int value)
    {
        EnsureInitialized();
        s_RigidbodySetType!(entityID, value);
    }

    internal static void RigidbodyComponent_GetMotionQuality(ulong entityID, out int result)
    {
        EnsureInitialized();
        s_RigidbodyGetMotionQuality!(entityID, out result);
    }

    internal static void RigidbodyComponent_GetUseGravity(ulong entityID, out bool result)
    {
        EnsureInitialized();
        s_RigidbodyGetUseGravity!(entityID, out result);
    }

    internal static void RigidbodyComponent_SetUseGravity(ulong entityID, bool value)
    {
        EnsureInitialized();
        s_RigidbodySetUseGravity!(entityID, value);
    }

    internal static void RigidbodyComponent_GetMass(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_RigidbodyGetMass!(entityID, out result);
    }

    internal static void RigidbodyComponent_GetGravityFactor(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_RigidbodyGetGravityFactor!(entityID, out result);
    }

    internal static void RigidbodyComponent_SetGravityFactor(ulong entityID, float value)
    {
        EnsureInitialized();
        s_RigidbodySetGravityFactor!(entityID, value);
    }

    internal static void RigidbodyComponent_GetLinearVelocity(ulong entityID, out Mathf.Vector3 result)
    {
        EnsureInitialized();
        s_RigidbodyGetLinearVelocity!(entityID, out NativeObject.Vector3 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void RigidbodyComponent_SetLinearVelocity(ulong entityID, Mathf.Vector3 value)
    {
        EnsureInitialized();
        NativeObject.Vector3 nativeVal = NativeObject.ToNative(value);
        s_RigidbodySetLinearVelocity!(entityID, ref nativeVal);
    }

    internal static void RigidbodyComponent_GetAngularVelocity(ulong entityID, out Mathf.Vector3 result)
    {
        EnsureInitialized();
        s_RigidbodyGetAngularVelocity!(entityID, out NativeObject.Vector3 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void RigidbodyComponent_GetPosition(ulong entityID, out Mathf.Vector3 result)
    {
        EnsureInitialized();
        s_RigidbodyGetPosition!(entityID, out NativeObject.Vector3 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void RigidbodyComponent_SetPosition(ulong entityID, Mathf.Vector3 value)
    {
        EnsureInitialized();
        NativeObject.Vector3 nativeVal = NativeObject.ToNative(value);
        s_RigidbodySetPosition!(entityID, ref nativeVal);
    }

    internal static void RigidbodyComponent_GetRotation(ulong entityID, out Mathf.Quaternion result)
    {
        EnsureInitialized();
        s_RigidbodyGetRotation!(entityID, out NativeObject.Quaternion native);
        result = NativeObject.ToManaged(native);
    }

    internal static void RigidbodyComponent_SetRotation(ulong entityID, Mathf.Quaternion value)
    {
        EnsureInitialized();
        NativeObject.Quaternion nativeVal = NativeObject.ToNative(value);
        s_RigidbodySetRotation!(entityID, ref nativeVal);
    }

    internal static void RigidbodyComponent_GetCenterOfMass(ulong entityID, out Mathf.Vector3 result)
    {
        EnsureInitialized();
        s_RigidbodyGetCenterOfMass!(entityID, out NativeObject.Vector3 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void RigidbodyComponent_IsActive(ulong entityID, out bool result)
    {
        EnsureInitialized();
        s_RigidbodyIsActive!(entityID, out result);
    }

    internal static void RigidbodyComponent_ApplyForce(ulong entityID, Mathf.Vector3 force, Mathf.Vector3 point)
    {
        EnsureInitialized();
        NativeObject.Vector3 nativeForce = NativeObject.ToNative(force);
        NativeObject.Vector3 nativePoint = NativeObject.ToNative(point);
        s_RigidbodyApplyForce!(entityID, ref nativeForce, ref nativePoint);
    }

    internal static void RigidbodyComponent_ApplyForceToCenter(ulong entityID, Mathf.Vector3 force)
    {
        EnsureInitialized();
        NativeObject.Vector3 nativeVal = NativeObject.ToNative(force);
        s_RigidbodyApplyForceToCenter!(entityID, ref nativeVal);
    }

    internal static void RigidbodyComponent_ApplyTorque(ulong entityID, Mathf.Vector3 torque)
    {
        EnsureInitialized();
        NativeObject.Vector3 nativeVal = NativeObject.ToNative(torque);
        s_RigidbodyApplyTorque!(entityID, ref nativeVal);
    }

    internal static void RigidbodyComponent_ApplyLinearImpulse(ulong entityID, Mathf.Vector3 impulse, Mathf.Vector3 point)
    {
        EnsureInitialized();
        NativeObject.Vector3 nativeImpulse = NativeObject.ToNative(impulse);
        NativeObject.Vector3 nativePoint = NativeObject.ToNative(point);
        s_RigidbodyApplyLinearImpulse!(entityID, ref nativeImpulse, ref nativePoint);
    }

    internal static void RigidbodyComponent_ApplyLinearImpulseToCenter(ulong entityID, Mathf.Vector3 impulse)
    {
        EnsureInitialized();
        NativeObject.Vector3 nativeVal = NativeObject.ToNative(impulse);
        s_RigidbodyApplyLinearImpulseToCenter!(entityID, ref nativeVal);
    }

    internal static void RigidbodyComponent_ApplyAngularImpulse(ulong entityID, Mathf.Vector3 impulse)
    {
        EnsureInitialized();
        NativeObject.Vector3 nativeVal = NativeObject.ToNative(impulse);
        s_RigidbodyApplyAngularImpulse!(entityID, ref nativeVal);
    }

    internal static void RigidbodyComponent_Activate(ulong entityID)
    {
        EnsureInitialized();
        s_RigidbodyActivate!(entityID);
    }

    internal static void RigidbodyComponent_Deactivate(ulong entityID)
    {
        EnsureInitialized();
        s_RigidbodyDeactivate!(entityID);
    }

    internal static void RigidbodyComponent_MoveKinematic(ulong entityID, Mathf.Vector3 targetPosition, Mathf.Vector3 targetRotation, float deltaTime)
    {
        EnsureInitialized();
        NativeObject.Vector3 nativePos = NativeObject.ToNative(targetPosition);
        NativeObject.Vector3 nativeRot = NativeObject.ToNative(targetRotation);
        s_RigidbodyMoveKinematic!(entityID, ref nativePos, ref nativeRot, deltaTime);
    }

    // BoxColliderComponent wrappers
    internal static void BoxColliderComponent_GetCenter(ulong entityID, out Mathf.Vector3 result)
    {
        EnsureInitialized();
        s_BoxColliderGetCenter!(entityID, out NativeObject.Vector3 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void BoxColliderComponent_SetCenter(ulong entityID, Mathf.Vector3 value)
    {
        EnsureInitialized();
        var v = NativeObject.ToNative(value);
        s_BoxColliderSetCenter!(entityID, ref v);
    }

    internal static void BoxColliderComponent_GetScale(ulong entityID, out Mathf.Vector3 result)
    {
        EnsureInitialized();
        s_BoxColliderGetScale!(entityID, out NativeObject.Vector3 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void BoxColliderComponent_SetScale(ulong entityID, Mathf.Vector3 value)
    {
        EnsureInitialized();
        var v = NativeObject.ToNative(value);
        s_BoxColliderSetScale!(entityID, ref v);
    }


    // SphereColliderComponent wrappers
    internal static void SphereColliderComponent_GetCenter(ulong entityID, out Mathf.Vector3 result)
    {
        EnsureInitialized();
        s_SphereColliderGetCenter!(entityID, out NativeObject.Vector3 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void SphereColliderComponent_SetCenter(ulong entityID, Mathf.Vector3 value)
    {
        EnsureInitialized();
        var v = NativeObject.ToNative(value);
        s_SphereColliderSetCenter!(entityID, ref v);
    }

    internal static void SphereColliderComponent_GetRadius(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_SphereColliderGetRadius!(entityID, out result);
    }

    internal static void SphereColliderComponent_SetRadius(ulong entityID, float value)
    {
        EnsureInitialized();
        s_SphereColliderSetRadius!(entityID, value);
    }

    // CapsuleColliderComponent wrappers
    internal static void CapsuleColliderComponent_GetCenter(ulong entityID, out Mathf.Vector3 result)
    {
        EnsureInitialized();
        s_CapsuleColliderGetCenter!(entityID, out NativeObject.Vector3 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void CapsuleColliderComponent_SetCenter(ulong entityID, Mathf.Vector3 value)
    {
        EnsureInitialized();
        var v = NativeObject.ToNative(value);
        s_CapsuleColliderSetCenter!(entityID, ref v);
    }

    internal static void CapsuleColliderComponent_GetRadius(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_CapsuleColliderGetRadius!(entityID, out result);
    }

    internal static void CapsuleColliderComponent_SetRadius(ulong entityID, float value)
    {
        EnsureInitialized();
        s_CapsuleColliderSetRadius!(entityID, value);
    }

    internal static void CapsuleColliderComponent_GetHeight(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_CapsuleColliderGetHeight!(entityID, out result);
    }

    internal static void CapsuleColliderComponent_SetHeight(ulong entityID, float value)
    {
        EnsureInitialized();
        s_CapsuleColliderSetHeight!(entityID, value);
    }

    // CharacterControllerComponent wrappers
    internal static void CharacterControllerComponent_GetCenter(ulong entityID, out Mathf.Vector3 result)
    {
        EnsureInitialized();
        s_CharacterControllerGetCenter!(entityID, out NativeObject.Vector3 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void CharacterControllerComponent_SetCenter(ulong entityID, Mathf.Vector3 value)
    {
        EnsureInitialized();
        var v = NativeObject.ToNative(value);
        s_CharacterControllerSetCenter!(entityID, ref v);
    }

    internal static void CharacterControllerComponent_GetRadius(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_CharacterControllerGetRadius!(entityID, out result);
    }

    internal static void CharacterControllerComponent_SetRadius(ulong entityID, float value)
    {
        EnsureInitialized();
        s_CharacterControllerSetRadius!(entityID, value);
    }

    internal static void CharacterControllerComponent_GetHeight(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_CharacterControllerGetHeight!(entityID, out result);
    }

    internal static void CharacterControllerComponent_SetHeight(ulong entityID, float value)
    {
        EnsureInitialized();
        s_CharacterControllerSetHeight!(entityID, value);
    }

    internal static void CharacterControllerComponent_GetMaxStepHeight(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_CharacterControllerGetMaxStepHeight!(entityID, out result);
    }

    internal static void CharacterControllerComponent_SetMaxStepHeight(ulong entityID, float value)
    {
        EnsureInitialized();
        s_CharacterControllerSetMaxStepHeight!(entityID, value);
    }

    internal static void CharacterControllerComponent_GetMaxSlopeAngle(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_CharacterControllerGetMaxSlopeAngle!(entityID, out result);
    }

    internal static void CharacterControllerComponent_SetMaxSlopeAngle(ulong entityID, float value)
    {
        EnsureInitialized();
        s_CharacterControllerSetMaxSlopeAngle!(entityID, value);
    }

    internal static void CharacterControllerComponent_GetMass(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_CharacterControllerGetMass!(entityID, out result);
    }

    internal static void CharacterControllerComponent_SetMass(ulong entityID, float value)
    {
        EnsureInitialized();
        s_CharacterControllerSetMass!(entityID, value);
    }

    internal static void CharacterControllerComponent_GetFriction(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_CharacterControllerGetFriction!(entityID, out result);
    }

    internal static void CharacterControllerComponent_SetFriction(ulong entityID, float value)
    {
        EnsureInitialized();
        s_CharacterControllerSetFriction!(entityID, value);
    }

    internal static void CharacterControllerComponent_GetGravityFactor(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_CharacterControllerGetGravityFactor!(entityID, out result);
    }

    internal static void CharacterControllerComponent_SetGravityFactor(ulong entityID, float value)
    {
        EnsureInitialized();
        s_CharacterControllerSetGravityFactor!(entityID, value);
    }

    internal static void CharacterControllerComponent_GetUp(ulong entityID, out Mathf.Vector3 result)
    {
        EnsureInitialized();
        s_CharacterControllerGetUp!(entityID, out NativeObject.Vector3 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void CharacterControllerComponent_SetUp(ulong entityID, Mathf.Vector3 value)
    {
        EnsureInitialized();
        var v = NativeObject.ToNative(value);
        s_CharacterControllerSetUp!(entityID, ref v);
    }

    internal static void CharacterControllerComponent_GetLinearVelocity(ulong entityID, out Mathf.Vector3 result)
    {
        EnsureInitialized();
        s_CharacterControllerGetLinearVelocity!(entityID, out NativeObject.Vector3 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void CharacterControllerComponent_SetLinearVelocity(ulong entityID, Mathf.Vector3 value)
    {
        EnsureInitialized();
        var v = NativeObject.ToNative(value);
        s_CharacterControllerSetLinearVelocity!(entityID, ref v);
    }

    internal static void CharacterControllerComponent_IsOnGround(ulong entityID, out bool result)
    {
        EnsureInitialized();
        s_CharacterControllerIsOnGround!(entityID, out result);
    }

    internal static void CharacterControllerComponent_IsSupported(ulong entityID, out bool result)
    {
        EnsureInitialized();
        s_CharacterControllerIsSupported!(entityID, out result);
    }

    internal static void CharacterControllerComponent_GetGroundNormal(ulong entityID, out Mathf.Vector3 result)
    {
        EnsureInitialized();
        s_CharacterControllerGetGroundNormal!(entityID, out NativeObject.Vector3 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void CharacterControllerComponent_Move(ulong entityID, Mathf.Vector3 displacement, float deltaTime)
    {
        EnsureInitialized();
        var d = NativeObject.ToNative(displacement);
        s_CharacterControllerMove!(entityID, ref d, deltaTime);
    }

    internal static void CharacterControllerComponent_GetPosition(ulong entityID, out Mathf.Vector3 result)
    {
        EnsureInitialized();
        s_CharacterControllerGetPosition!(entityID, out NativeObject.Vector3 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void CharacterControllerComponent_SetPosition(ulong entityID, Mathf.Vector3 position)
    {
        EnsureInitialized();
        var p = NativeObject.ToNative(position);
        s_CharacterControllerSetPosition!(entityID, ref p);
    }

    internal static void CharacterControllerComponent_GetRotation(ulong entityID, out Mathf.Quaternion result)
    {
        EnsureInitialized();
        s_CharacterControllerGetRotation!(entityID, out NativeObject.Quaternion native);
        result = NativeObject.ToManaged(native);
    }

    internal static void CharacterControllerComponent_SetRotation(ulong entityID, Mathf.Quaternion rotation)
    {
        EnsureInitialized();
        var r = NativeObject.ToNative(rotation);
        s_CharacterControllerSetRotation!(entityID, ref r);
    }

    internal static void RigidbodyComponent_SetMass(ulong entityID, float value)
    {
        EnsureInitialized();
        s_RigidbodySetMass!(entityID, value);
    }

    internal static void RigidbodyComponent_GetLinearDamping(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_RigidbodyGetLinearDamping!(entityID, out result);
    }

    internal static void RigidbodyComponent_SetLinearDamping(ulong entityID, float value)
    {
        EnsureInitialized();
        s_RigidbodySetLinearDamping!(entityID, value);
    }

    internal static void RigidbodyComponent_GetAngularDamping(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_RigidbodyGetAngularDamping!(entityID, out result);
    }

    internal static void RigidbodyComponent_SetAngularDamping(ulong entityID, float value)
    {
        EnsureInitialized();
        s_RigidbodySetAngularDamping!(entityID, value);
    }

    internal static void RigidbodyComponent_GetFriction(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_RigidbodyGetFriction!(entityID, out result);
    }

    internal static void RigidbodyComponent_SetFriction(ulong entityID, float value)
    {
        EnsureInitialized();
        s_RigidbodySetFriction!(entityID, value);
    }

    internal static void RigidbodyComponent_GetRestitution(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_RigidbodyGetRestitution!(entityID, out result);
    }

    internal static void RigidbodyComponent_SetRestitution(ulong entityID, float value)
    {
        EnsureInitialized();
        s_RigidbodySetRestitution!(entityID, value);
    }

    internal static void RigidbodyComponent_GetMaxLinearVelocity(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_RigidbodyGetMaxLinearVelocity!(entityID, out result);
    }

    internal static void RigidbodyComponent_SetMaxLinearVelocity(ulong entityID, float value)
    {
        EnsureInitialized();
        s_RigidbodySetMaxLinearVelocity!(entityID, value);
    }

    internal static void RigidbodyComponent_GetMaxAngularVelocity(ulong entityID, out float result)
    {
        EnsureInitialized();
        s_RigidbodyGetMaxAngularVelocity!(entityID, out result);
    }

    internal static void RigidbodyComponent_SetMaxAngularVelocity(ulong entityID, float value)
    {
        EnsureInitialized();
        s_RigidbodySetMaxAngularVelocity!(entityID, value);
    }

    internal static void RigidbodyComponent_GetApplyGyroscopicForce(ulong entityID, out bool result)
    {
        EnsureInitialized();
        s_RigidbodyGetApplyGyroscopicForce!(entityID, out result);
    }

    internal static void RigidbodyComponent_SetApplyGyroscopicForce(ulong entityID, bool value)
    {
        EnsureInitialized();
        s_RigidbodySetApplyGyroscopicForce!(entityID, value);
    }

    internal static void RigidbodyComponent_SetAngularVelocity(ulong entityID, Mathf.Vector3 value)
    {
        EnsureInitialized();
        NativeObject.Vector3 nativeVal = NativeObject.ToNative(value);
        s_RigidbodySetAngularVelocity!(entityID, ref nativeVal);
    }

    internal static void Entity_RemoveComponent(ulong entityID, Type componentType)
    {
        EnsureInitialized();
        if (s_EntityRemoveComponent == null) return;
        IntPtr typeNamePtr = NativeObject.StringToUtf8(componentType.FullName ?? componentType.Name);
        try { s_EntityRemoveComponent(entityID, typeNamePtr); }
        finally { Marshal.FreeCoTaskMem(typeNamePtr); }
    }

    internal static bool RenderingComponent_GetVisible(ulong id) { EnsureInitialized(); bool r = true; s_RenderingGetVisible?.Invoke(id, out r); return r; }
    internal static void RenderingComponent_SetVisible(ulong id, bool v) { EnsureInitialized(); s_RenderingSetVisible?.Invoke(id, v); }

    internal static bool CameraComponent_GetPrimary(ulong id) { EnsureInitialized(); bool r = false; s_CameraGetPrimary?.Invoke(id, out r); return r; }
    internal static void CameraComponent_SetPrimary(ulong id, bool v) { EnsureInitialized(); s_CameraSetPrimary?.Invoke(id, v); }
    internal static int CameraComponent_GetProjectionType(ulong id) { EnsureInitialized(); int r = 1; s_CameraGetProjectionType?.Invoke(id, out r); return r; }
    internal static void CameraComponent_SetProjectionType(ulong id, int v) { EnsureInitialized(); s_CameraSetProjectionType?.Invoke(id, v); }
    internal static float CameraComponent_GetFov(ulong id) { EnsureInitialized(); float r = 45f; s_CameraGetFov?.Invoke(id, out r); return r; }
    internal static void CameraComponent_SetFov(ulong id, float v) { EnsureInitialized(); s_CameraSetFov?.Invoke(id, v); }
    internal static float CameraComponent_GetOrthoSize(ulong id) { EnsureInitialized(); float r = 10f; s_CameraGetOrthoSize?.Invoke(id, out r); return r; }
    internal static void CameraComponent_SetOrthoSize(ulong id, float v) { EnsureInitialized(); s_CameraSetOrthoSize?.Invoke(id, v); }
    internal static float CameraComponent_GetNearClip(ulong id) { EnsureInitialized(); float r = 0.1f; s_CameraGetNearClip?.Invoke(id, out r); return r; }
    internal static void CameraComponent_SetNearClip(ulong id, float v) { EnsureInitialized(); s_CameraSetNearClip?.Invoke(id, v); }
    internal static float CameraComponent_GetFarClip(ulong id) { EnsureInitialized(); float r = 500f; s_CameraGetFarClip?.Invoke(id, out r); return r; }
    internal static void CameraComponent_SetFarClip(ulong id, float v) { EnsureInitialized(); s_CameraSetFarClip?.Invoke(id, v); }
    internal static int CameraComponent_GetAspectRatioPreset(ulong id) { EnsureInitialized(); int r = 0; s_CameraGetAspectRatioPreset?.Invoke(id, out r); return r; }
    internal static void CameraComponent_SetAspectRatioPreset(ulong id, int v) { EnsureInitialized(); s_CameraSetAspectRatioPreset?.Invoke(id, v); }

    internal static Mathf.Vector4 DirectionalLightComponent_GetColor(ulong id) { EnsureInitialized(); NativeObject.Vector4 n = default; s_DirLightGetColor?.Invoke(id, out n); return NativeObject.ToManaged(n); }
    internal static void DirectionalLightComponent_SetColor(ulong id, Mathf.Vector4 v) { EnsureInitialized(); var n = NativeObject.ToNative(v); s_DirLightSetColor?.Invoke(id, ref n); }
    internal static float DirectionalLightComponent_GetIntensity(ulong id) { EnsureInitialized(); float r = 0; s_DirLightGetIntensity?.Invoke(id, out r); return r; }
    internal static void DirectionalLightComponent_SetIntensity(ulong id, float v) { EnsureInitialized(); s_DirLightSetIntensity?.Invoke(id, v); }
    internal static float DirectionalLightComponent_GetAngularRadius(ulong id) { EnsureInitialized(); float r = 0; s_DirLightGetAngularRadius?.Invoke(id, out r); return r; }
    internal static void DirectionalLightComponent_SetAngularRadius(ulong id, float v) { EnsureInitialized(); s_DirLightSetAngularRadius?.Invoke(id, v); }
    internal static float DirectionalLightComponent_GetShadowStrength(ulong id) { EnsureInitialized(); float r = 0; s_DirLightGetShadowStrength?.Invoke(id, out r); return r; }
    internal static void DirectionalLightComponent_SetShadowStrength(ulong id, float v) { EnsureInitialized(); s_DirLightSetShadowStrength?.Invoke(id, v); }
    internal static float DirectionalLightComponent_GetShadowDistance(ulong id) { EnsureInitialized(); float r = 0; s_DirLightGetShadowDistance?.Invoke(id, out r); return r; }
    internal static void DirectionalLightComponent_SetShadowDistance(ulong id, float v) { EnsureInitialized(); s_DirLightSetShadowDistance?.Invoke(id, v); }
    internal static int DirectionalLightComponent_GetShadowResolution(ulong id) { EnsureInitialized(); int r = 0; s_DirLightGetShadowResolution?.Invoke(id, out r); return r; }
    internal static void DirectionalLightComponent_SetShadowResolution(ulong id, int v) { EnsureInitialized(); s_DirLightSetShadowResolution?.Invoke(id, v); }
    internal static bool DirectionalLightComponent_GetCascadeShadow(ulong id) { EnsureInitialized(); bool r = false; s_DirLightGetCascadeShadow?.Invoke(id, out r); return r; }
    internal static void DirectionalLightComponent_SetCascadeShadow(ulong id, bool v) { EnsureInitialized(); s_DirLightSetCascadeShadow?.Invoke(id, v); }
    internal static bool DirectionalLightComponent_GetSoftShadows(ulong id) { EnsureInitialized(); bool r = false; s_DirLightGetSoftShadows?.Invoke(id, out r); return r; }
    internal static void DirectionalLightComponent_SetSoftShadows(ulong id, bool v) { EnsureInitialized(); s_DirLightSetSoftShadows?.Invoke(id, v); }

    internal static Mathf.Vector4 PointLightComponent_GetColor(ulong id) { EnsureInitialized(); NativeObject.Vector4 n = default; s_PointLightGetColor?.Invoke(id, out n); return NativeObject.ToManaged(n); }
    internal static void PointLightComponent_SetColor(ulong id, Mathf.Vector4 v) { EnsureInitialized(); var n = NativeObject.ToNative(v); s_PointLightSetColor?.Invoke(id, ref n); }
    internal static float PointLightComponent_GetIntensity(ulong id) { EnsureInitialized(); float r = 0; s_PointLightGetIntensity?.Invoke(id, out r); return r; }
    internal static void PointLightComponent_SetIntensity(ulong id, float v) { EnsureInitialized(); s_PointLightSetIntensity?.Invoke(id, v); }
    internal static float PointLightComponent_GetRange(ulong id) { EnsureInitialized(); float r = 0; s_PointLightGetRange?.Invoke(id, out r); return r; }
    internal static void PointLightComponent_SetRange(ulong id, float v) { EnsureInitialized(); s_PointLightSetRange?.Invoke(id, v); }
    internal static bool PointLightComponent_GetEnabled(ulong id) { EnsureInitialized(); bool r = false; s_PointLightGetEnabled?.Invoke(id, out r); return r; }
    internal static void PointLightComponent_SetEnabled(ulong id, bool v) { EnsureInitialized(); s_PointLightSetEnabled?.Invoke(id, v); }
    internal static float PointLightComponent_GetConstantAttenuation(ulong id) { EnsureInitialized(); float r = 0; s_PointLightGetConstantAttenuation?.Invoke(id, out r); return r; }
    internal static void PointLightComponent_SetConstantAttenuation(ulong id, float v) { EnsureInitialized(); s_PointLightSetConstantAttenuation?.Invoke(id, v); }
    internal static float PointLightComponent_GetLinearAttenuation(ulong id) { EnsureInitialized(); float r = 0; s_PointLightGetLinearAttenuation?.Invoke(id, out r); return r; }
    internal static void PointLightComponent_SetLinearAttenuation(ulong id, float v) { EnsureInitialized(); s_PointLightSetLinearAttenuation?.Invoke(id, v); }
    internal static float PointLightComponent_GetQuadraticAttenuation(ulong id) { EnsureInitialized(); float r = 0; s_PointLightGetQuadraticAttenuation?.Invoke(id, out r); return r; }
    internal static void PointLightComponent_SetQuadraticAttenuation(ulong id, float v) { EnsureInitialized(); s_PointLightSetQuadraticAttenuation?.Invoke(id, v); }

    internal static Mathf.Vector4 SpotLightComponent_GetColor(ulong id) { EnsureInitialized(); NativeObject.Vector4 n = default; s_SpotLightGetColor?.Invoke(id, out n); return NativeObject.ToManaged(n); }
    internal static void SpotLightComponent_SetColor(ulong id, Mathf.Vector4 v) { EnsureInitialized(); var n = NativeObject.ToNative(v); s_SpotLightSetColor?.Invoke(id, ref n); }
    internal static float SpotLightComponent_GetIntensity(ulong id) { EnsureInitialized(); float r = 0; s_SpotLightGetIntensity?.Invoke(id, out r); return r; }
    internal static void SpotLightComponent_SetIntensity(ulong id, float v) { EnsureInitialized(); s_SpotLightSetIntensity?.Invoke(id, v); }
    internal static float SpotLightComponent_GetRange(ulong id) { EnsureInitialized(); float r = 0; s_SpotLightGetRange?.Invoke(id, out r); return r; }
    internal static void SpotLightComponent_SetRange(ulong id, float v) { EnsureInitialized(); s_SpotLightSetRange?.Invoke(id, v); }
    internal static bool SpotLightComponent_GetEnabled(ulong id) { EnsureInitialized(); bool r = false; s_SpotLightGetEnabled?.Invoke(id, out r); return r; }
    internal static void SpotLightComponent_SetEnabled(ulong id, bool v) { EnsureInitialized(); s_SpotLightSetEnabled?.Invoke(id, v); }
    internal static float SpotLightComponent_GetInnerConeAngle(ulong id) { EnsureInitialized(); float r = 0; s_SpotLightGetInnerConeAngle?.Invoke(id, out r); return r; }
    internal static void SpotLightComponent_SetInnerConeAngle(ulong id, float v) { EnsureInitialized(); s_SpotLightSetInnerConeAngle?.Invoke(id, v); }
    internal static float SpotLightComponent_GetOuterConeAngle(ulong id) { EnsureInitialized(); float r = 0; s_SpotLightGetOuterConeAngle?.Invoke(id, out r); return r; }
    internal static void SpotLightComponent_SetOuterConeAngle(ulong id, float v) { EnsureInitialized(); s_SpotLightSetOuterConeAngle?.Invoke(id, v); }
    internal static float SpotLightComponent_GetConstantAttenuation(ulong id) { EnsureInitialized(); float r = 0; s_SpotLightGetConstantAttenuation?.Invoke(id, out r); return r; }
    internal static void SpotLightComponent_SetConstantAttenuation(ulong id, float v) { EnsureInitialized(); s_SpotLightSetConstantAttenuation?.Invoke(id, v); }
    internal static float SpotLightComponent_GetLinearAttenuation(ulong id) { EnsureInitialized(); float r = 0; s_SpotLightGetLinearAttenuation?.Invoke(id, out r); return r; }
    internal static void SpotLightComponent_SetLinearAttenuation(ulong id, float v) { EnsureInitialized(); s_SpotLightSetLinearAttenuation?.Invoke(id, v); }
    internal static float SpotLightComponent_GetQuadraticAttenuation(ulong id) { EnsureInitialized(); float r = 0; s_SpotLightGetQuadraticAttenuation?.Invoke(id, out r); return r; }
    internal static void SpotLightComponent_SetQuadraticAttenuation(ulong id, float v) { EnsureInitialized(); s_SpotLightSetQuadraticAttenuation?.Invoke(id, v); }

    internal static Mathf.Vector4 PointLight2DComponent_GetColor(ulong id) { EnsureInitialized(); NativeObject.Vector4 n = default; s_PointLight2DGetColor?.Invoke(id, out n); return NativeObject.ToManaged(n); }
    internal static void PointLight2DComponent_SetColor(ulong id, Mathf.Vector4 v) { EnsureInitialized(); var n = NativeObject.ToNative(v); s_PointLight2DSetColor?.Invoke(id, ref n); }
    internal static float PointLight2DComponent_GetRadius(ulong id) { EnsureInitialized(); float r = 0; s_PointLight2DGetRadius?.Invoke(id, out r); return r; }
    internal static void PointLight2DComponent_SetRadius(ulong id, float v) { EnsureInitialized(); s_PointLight2DSetRadius?.Invoke(id, v); }
    internal static float PointLight2DComponent_GetIntensity(ulong id) { EnsureInitialized(); float r = 0; s_PointLight2DGetIntensity?.Invoke(id, out r); return r; }
    internal static void PointLight2DComponent_SetIntensity(ulong id, float v) { EnsureInitialized(); s_PointLight2DSetIntensity?.Invoke(id, v); }
    internal static bool PointLight2DComponent_GetEnabled(ulong id) { EnsureInitialized(); bool r = false; s_PointLight2DGetEnabled?.Invoke(id, out r); return r; }
    internal static void PointLight2DComponent_SetEnabled(ulong id, bool v) { EnsureInitialized(); s_PointLight2DSetEnabled?.Invoke(id, v); }

    internal static ulong StaticMeshComponent_GetMeshHandle(ulong id) { EnsureInitialized(); ulong r = 0; s_StaticMeshGetMeshHandle?.Invoke(id, out r); return r; }
    internal static void StaticMeshComponent_SetMeshHandle(ulong id, ulong handle) { EnsureInitialized(); s_StaticMeshSetMeshHandle?.Invoke(id, handle); }
    internal static void StaticMeshComponent_SetOverrideMaterial(ulong id, int slot, ulong matHandle) { EnsureInitialized(); s_StaticMeshSetOverrideMaterial?.Invoke(id, slot, matHandle); }
    internal static ulong StaticMeshComponent_GetOverrideMaterial(ulong id, int slot) { EnsureInitialized(); ulong r = 0; s_StaticMeshGetOverrideMaterial?.Invoke(id, slot, out r); return r; }

    internal static float WorldEnvironmentComponent_GetExposure(ulong id) { EnsureInitialized(); float r = 1f; s_WorldEnvGetExposure?.Invoke(id, out r); return r; }
    internal static void WorldEnvironmentComponent_SetExposure(ulong id, float v) { EnsureInitialized(); s_WorldEnvSetExposure?.Invoke(id, v); }
    internal static float WorldEnvironmentComponent_GetGamma(ulong id) { EnsureInitialized(); float r = 2.2f; s_WorldEnvGetGamma?.Invoke(id, out r); return r; }
    internal static void WorldEnvironmentComponent_SetGamma(ulong id, float v) { EnsureInitialized(); s_WorldEnvSetGamma?.Invoke(id, v); }
    internal static float WorldEnvironmentComponent_GetAmbient(ulong id) { EnsureInitialized(); float r = 0.5f; s_WorldEnvGetAmbient?.Invoke(id, out r); return r; }
    internal static void WorldEnvironmentComponent_SetAmbient(ulong id, float v) { EnsureInitialized(); s_WorldEnvSetAmbient?.Invoke(id, v); }
    internal static bool WorldEnvironmentComponent_GetEnableIBL(ulong id) { EnsureInitialized(); bool r = true; s_WorldEnvGetEnableIBL?.Invoke(id, out r); return r; }
    internal static void WorldEnvironmentComponent_SetEnableIBL(ulong id, bool v) { EnsureInitialized(); s_WorldEnvSetEnableIBL?.Invoke(id, v); }
    internal static float WorldEnvironmentComponent_GetFogDensity(ulong id) { EnsureInitialized(); float r = 0f; s_WorldEnvGetFogDensity?.Invoke(id, out r); return r; }
    internal static void WorldEnvironmentComponent_SetFogDensity(ulong id, float v) { EnsureInitialized(); s_WorldEnvSetFogDensity?.Invoke(id, v); }
    internal static Mathf.Vector4 WorldEnvironmentComponent_GetFogColor(ulong id) { EnsureInitialized(); NativeObject.Vector4 n = default; s_WorldEnvGetFogColor?.Invoke(id, out n); return NativeObject.ToManaged(n); }
    internal static void WorldEnvironmentComponent_SetFogColor(ulong id, Mathf.Vector4 v) { EnsureInitialized(); var n = NativeObject.ToNative(v); s_WorldEnvSetFogColor?.Invoke(id, ref n); }
    internal static float WorldEnvironmentComponent_GetFogStart(ulong id) { EnsureInitialized(); float r = 10f; s_WorldEnvGetFogStart?.Invoke(id, out r); return r; }
    internal static void WorldEnvironmentComponent_SetFogStart(ulong id, float v) { EnsureInitialized(); s_WorldEnvSetFogStart?.Invoke(id, v); }
    internal static float WorldEnvironmentComponent_GetFogEnd(ulong id) { EnsureInitialized(); float r = 100f; s_WorldEnvGetFogEnd?.Invoke(id, out r); return r; }
    internal static void WorldEnvironmentComponent_SetFogEnd(ulong id, float v) { EnsureInitialized(); s_WorldEnvSetFogEnd?.Invoke(id, v); }
    internal static void WorldEnvironmentComponent_MarkDirty(ulong id) { EnsureInitialized(); s_WorldEnvMarkDirty?.Invoke(id); }

    internal static bool ParticleSystemComponent_GetIsPlaying(ulong id) { EnsureInitialized(); bool r = false; s_ParticleGetIsPlaying?.Invoke(id, out r); return r; }
    internal static void ParticleSystemComponent_SetIsPlaying(ulong id, bool v) { EnsureInitialized(); s_ParticleSetIsPlaying?.Invoke(id, v); }
    internal static float ParticleSystemComponent_GetEmissionRate(ulong id) { EnsureInitialized(); float r = 0f; s_ParticleGetEmissionRate?.Invoke(id, out r); return r; }
    internal static void ParticleSystemComponent_SetEmissionRate(ulong id, float v) { EnsureInitialized(); s_ParticleSetEmissionRate?.Invoke(id, v); }
    internal static uint ParticleSystemComponent_GetMaxParticles(ulong id) { EnsureInitialized(); uint r = 0; s_ParticleGetMaxParticles?.Invoke(id, out r); return r; }
    internal static void ParticleSystemComponent_SetMaxParticles(ulong id, uint v) { EnsureInitialized(); s_ParticleSetMaxParticles?.Invoke(id, v); }
    internal static Mathf.Vector4 ParticleSystemComponent_GetStartColor(ulong id) { EnsureInitialized(); NativeObject.Vector4 n = default; s_ParticleGetStartColor?.Invoke(id, out n); return NativeObject.ToManaged(n); }
    internal static void ParticleSystemComponent_SetStartColor(ulong id, Mathf.Vector4 v) { EnsureInitialized(); var n = NativeObject.ToNative(v); s_ParticleSetStartColor?.Invoke(id, ref n); }
    internal static Mathf.Vector4 ParticleSystemComponent_GetEndColor(ulong id) { EnsureInitialized(); NativeObject.Vector4 n = default; s_ParticleGetEndColor?.Invoke(id, out n); return NativeObject.ToManaged(n); }
    internal static void ParticleSystemComponent_SetEndColor(ulong id, Mathf.Vector4 v) { EnsureInitialized(); var n = NativeObject.ToNative(v); s_ParticleSetEndColor?.Invoke(id, ref n); }
    internal static Mathf.Vector2 ParticleSystemComponent_GetStartSize(ulong id) { EnsureInitialized(); NativeObject.Vector2 n = default; s_ParticleGetStartSize?.Invoke(id, out n); return NativeObject.ToManaged(n); }
    internal static void ParticleSystemComponent_SetStartSize(ulong id, Mathf.Vector2 v) { EnsureInitialized(); var n = NativeObject.ToNative(v); s_ParticleSetStartSize?.Invoke(id, ref n); }
    internal static Mathf.Vector2 ParticleSystemComponent_GetEndSize(ulong id) { EnsureInitialized(); NativeObject.Vector2 n = default; s_ParticleGetEndSize?.Invoke(id, out n); return NativeObject.ToManaged(n); }
    internal static void ParticleSystemComponent_SetEndSize(ulong id, Mathf.Vector2 v) { EnsureInitialized(); var n = NativeObject.ToNative(v); s_ParticleSetEndSize?.Invoke(id, ref n); }
    internal static void ParticleSystemComponent_Play(ulong id) { EnsureInitialized(); s_ParticlePlay?.Invoke(id); }
    internal static void ParticleSystemComponent_Stop(ulong id) { EnsureInitialized(); s_ParticleStop?.Invoke(id); }
    internal static void ParticleSystemComponent_Restart(ulong id) { EnsureInitialized(); s_ParticleRestart?.Invoke(id); }
    internal static void ParticleSystemComponent_SetPreset(ulong id, int preset) { EnsureInitialized(); s_ParticleSetPreset?.Invoke(id, preset); }

    internal static ulong NetworkIdentityComponent_GetNetId(ulong id) { EnsureInitialized(); ulong r = 0; s_NetIdGetNetId?.Invoke(id, out r); return r; }
    internal static uint NetworkIdentityComponent_GetOwnerClient(ulong id) { EnsureInitialized(); uint r = 0; s_NetIdGetOwnerClient?.Invoke(id, out r); return r; }
    internal static void NetworkIdentityComponent_SetOwnerClient(ulong id, uint v) { EnsureInitialized(); s_NetIdSetOwnerClient?.Invoke(id, v); }
    internal static bool NetworkIdentityComponent_GetIsLocalPlayer(ulong id) { EnsureInitialized(); bool r = false; s_NetIdGetIsLocalPlayer?.Invoke(id, out r); return r; }
    internal static void NetworkIdentityComponent_SetIsLocalPlayer(ulong id, bool v) { EnsureInitialized(); s_NetIdSetIsLocalPlayer?.Invoke(id, v); }
    internal static bool NetworkIdentityComponent_GetReplicate(ulong id) { EnsureInitialized(); bool r = false; s_NetIdGetReplicate?.Invoke(id, out r); return r; }
    internal static void NetworkIdentityComponent_SetReplicate(ulong id, bool v) { EnsureInitialized(); s_NetIdSetReplicate?.Invoke(id, v); }
    internal static string NetworkIdentityComponent_GetPrefab(ulong id)
    {
        EnsureInitialized();
        if (s_NetIdGetPrefab == null) return string.Empty;
        s_NetIdGetPrefab(id, out IntPtr ptr);
        return NativeObject.Utf8ToString(ptr) ?? string.Empty;
    }
    internal static void NetworkIdentityComponent_SetPrefab(ulong id, string value)
    {
        EnsureInitialized();
        if (s_NetIdSetPrefab == null) return;
        IntPtr ptr = NativeObject.StringToUtf8(value);
        try { s_NetIdSetPrefab(id, ptr); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }
    internal static float NetworkIdentityComponent_GetReplicatedMovementSpeed(ulong id) { EnsureInitialized(); float r = 0f; s_NetIdGetReplicatedMovementSpeed?.Invoke(id, out r); return r; }
    internal static void NetworkIdentityComponent_SetReplicatedMovementSpeed(ulong id, float v) { EnsureInitialized(); s_NetIdSetReplicatedMovementSpeed?.Invoke(id, v); }
    internal static bool NetworkIdentityComponent_GetReplicatedIsGrounded(ulong id) { EnsureInitialized(); bool r = false; s_NetIdGetReplicatedIsGrounded?.Invoke(id, out r); return r; }
    internal static void NetworkIdentityComponent_SetReplicatedIsGrounded(ulong id, bool v) { EnsureInitialized(); s_NetIdSetReplicatedIsGrounded?.Invoke(id, v); }
    internal static uint NetworkIdentityComponent_GetSyncComponentsMask(ulong id) { EnsureInitialized(); uint r = 0; s_NetIdGetSyncComponentsMask?.Invoke(id, out r); return r; }
    internal static void NetworkIdentityComponent_SetSyncComponentsMask(ulong id, uint v) { EnsureInitialized(); s_NetIdSetSyncComponentsMask?.Invoke(id, v); }
    internal static void NetworkIdentityComponent_MarkDirty(ulong id, uint flags) { EnsureInitialized(); s_NetIdMarkDirty?.Invoke(id, flags); }

    internal static void PlaneColliderComponent_GetCenter(ulong id, out Mathf.Vector3 result) { EnsureInitialized(); NativeObject.Vector3 n = default; s_PlaneColliderGetCenter?.Invoke(id, out n); result = NativeObject.ToManaged(n); }
    internal static void PlaneColliderComponent_SetCenter(ulong id, Mathf.Vector3 value) { EnsureInitialized(); var n = NativeObject.ToNative(value); s_PlaneColliderSetCenter?.Invoke(id, ref n); }
    internal static void PlaneColliderComponent_GetScale(ulong id, out Mathf.Vector3 result) { EnsureInitialized(); NativeObject.Vector3 n = default; s_PlaneColliderGetScale?.Invoke(id, out n); result = NativeObject.ToManaged(n); }
    internal static void PlaneColliderComponent_SetScale(ulong id, Mathf.Vector3 value) { EnsureInitialized(); var n = NativeObject.ToNative(value); s_PlaneColliderSetScale?.Invoke(id, ref n); }

    internal static float TextComponent_GetFontSize(ulong id) { EnsureInitialized(); float r = 24f; s_TextComponentGetFontSize?.Invoke(id, out r); return r; }
    internal static void TextComponent_SetFontSize(ulong id, float v) { EnsureInitialized(); s_TextComponentSetFontSize?.Invoke(id, v); }
    internal static bool TextComponent_GetScreenSpace(ulong id) { EnsureInitialized(); bool r = false; s_TextComponentGetScreenSpace?.Invoke(id, out r); return r; }
    internal static void TextComponent_SetScreenSpace(ulong id, bool v) { EnsureInitialized(); s_TextComponentSetScreenSpace?.Invoke(id, v); }
    internal static bool TextComponent_GetBillboard(ulong id) { EnsureInitialized(); bool r = false; s_TextComponentGetBillboard?.Invoke(id, out r); return r; }
    internal static void TextComponent_SetBillboard(ulong id, bool v) { EnsureInitialized(); s_TextComponentSetBillboard?.Invoke(id, v); }
    internal static bool TextComponent_GetCenterAlign(ulong id) { EnsureInitialized(); bool r = false; s_TextComponentGetCenterAlign?.Invoke(id, out r); return r; }
    internal static void TextComponent_SetCenterAlign(ulong id, bool v) { EnsureInitialized(); s_TextComponentSetCenterAlign?.Invoke(id, v); }

    internal static bool WidgetComponent_GetCanvasEnabled(ulong id) { EnsureInitialized(); bool r = true; s_WidgetGetCanvasEnabled?.Invoke(id, out r); return r; }
    internal static void WidgetComponent_SetCanvasEnabled(ulong id, bool enabled) { EnsureInitialized(); s_WidgetSetCanvasEnabled?.Invoke(id, enabled); }

    internal static bool WidgetComponent_HasItem(ulong id, string itemName)
    {
        EnsureInitialized();
        if (s_WidgetHasItem == null) return false;
        IntPtr ptr = NativeObject.StringToUtf8(itemName);
        try { return s_WidgetHasItem(id, ptr); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static bool WidgetComponent_GetItemVisible(ulong id, string itemName)
    {
        EnsureInitialized();
        if (s_WidgetGetItemVisible == null) return false;
        IntPtr ptr = NativeObject.StringToUtf8(itemName);
        try { s_WidgetGetItemVisible(id, ptr, out bool r); return r; }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static void WidgetComponent_SetItemVisible(ulong id, string itemName, bool visible)
    {
        EnsureInitialized();
        if (s_WidgetSetItemVisible == null) return;
        IntPtr ptr = NativeObject.StringToUtf8(itemName);
        try { s_WidgetSetItemVisible(id, ptr, visible); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static Mathf.Vector4 WidgetComponent_GetItemBackgroundColor(ulong id, string itemName)
    {
        EnsureInitialized();
        if (s_WidgetGetItemBgColor == null) return Mathf.Vector4.Zero;
        IntPtr ptr = NativeObject.StringToUtf8(itemName);
        try { s_WidgetGetItemBgColor(id, ptr, out NativeObject.Vector4 r); return NativeObject.ToManaged(r); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static void WidgetComponent_SetItemBackgroundColor(ulong id, string itemName, Mathf.Vector4 color)
    {
        EnsureInitialized();
        if (s_WidgetSetItemBgColor == null) return;
        IntPtr ptr = NativeObject.StringToUtf8(itemName);
        var n = NativeObject.ToNative(color);
        try { s_WidgetSetItemBgColor(id, ptr, ref n); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static Mathf.Vector4 WidgetComponent_GetItemBorderColor(ulong id, string itemName)
    {
        EnsureInitialized();
        if (s_WidgetGetItemBorderColor == null) return Mathf.Vector4.Zero;
        IntPtr ptr = NativeObject.StringToUtf8(itemName);
        try { s_WidgetGetItemBorderColor(id, ptr, out NativeObject.Vector4 r); return NativeObject.ToManaged(r); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static void WidgetComponent_SetItemBorderColor(ulong id, string itemName, Mathf.Vector4 color)
    {
        EnsureInitialized();
        if (s_WidgetSetItemBorderColor == null) return;
        IntPtr ptr = NativeObject.StringToUtf8(itemName);
        var n = NativeObject.ToNative(color);
        try { s_WidgetSetItemBorderColor(id, ptr, ref n); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static float WidgetComponent_GetItemOpacity(ulong id, string itemName)
    {
        EnsureInitialized();
        if (s_WidgetGetItemOpacity == null) return 1.0f;
        IntPtr ptr = NativeObject.StringToUtf8(itemName);
        try { s_WidgetGetItemOpacity(id, ptr, out float r); return r; }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static void WidgetComponent_SetItemOpacity(ulong id, string itemName, float opacity)
    {
        EnsureInitialized();
        if (s_WidgetSetItemOpacity == null) return;
        IntPtr ptr = NativeObject.StringToUtf8(itemName);
        try { s_WidgetSetItemOpacity(id, ptr, opacity); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static Mathf.Vector2 WidgetComponent_GetItemSize(ulong id, string itemName)
    {
        EnsureInitialized();
        if (s_WidgetGetItemSize == null) return Mathf.Vector2.Zero;
        IntPtr ptr = NativeObject.StringToUtf8(itemName);
        try { s_WidgetGetItemSize(id, ptr, out NativeObject.Vector2 r); return NativeObject.ToManaged(r); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static void WidgetComponent_SetItemSize(ulong id, string itemName, Mathf.Vector2 size)
    {
        EnsureInitialized();
        if (s_WidgetSetItemSize == null) return;
        IntPtr ptr = NativeObject.StringToUtf8(itemName);
        var n = NativeObject.ToNative(size);
        try { s_WidgetSetItemSize(id, ptr, ref n); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static Mathf.Vector2 WidgetComponent_GetItemPosition(ulong id, string itemName)
    {
        EnsureInitialized();
        if (s_WidgetGetItemPosition == null) return Mathf.Vector2.Zero;
        IntPtr ptr = NativeObject.StringToUtf8(itemName);
        try { s_WidgetGetItemPosition(id, ptr, out NativeObject.Vector2 r); return NativeObject.ToManaged(r); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static void WidgetComponent_SetItemPosition(ulong id, string itemName, Mathf.Vector2 pos)
    {
        EnsureInitialized();
        if (s_WidgetSetItemPosition == null) return;
        IntPtr ptr = NativeObject.StringToUtf8(itemName);
        var n = NativeObject.ToNative(pos);
        try { s_WidgetSetItemPosition(id, ptr, ref n); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static string WidgetComponent_GetButtonText(ulong id, string buttonName)
    {
        EnsureInitialized();
        if (s_WidgetGetButtonText == null) return string.Empty;
        IntPtr ptr = NativeObject.StringToUtf8(buttonName);
        try { s_WidgetGetButtonText(id, ptr, out IntPtr resPtr); return NativeObject.Utf8ToString(resPtr) ?? string.Empty; }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static void WidgetComponent_SetButtonText(ulong id, string buttonName, string text)
    {
        EnsureInitialized();
        if (s_WidgetSetButtonText == null) return;
        IntPtr namePtr = NativeObject.StringToUtf8(buttonName);
        IntPtr textPtr = NativeObject.StringToUtf8(text);
        try { s_WidgetSetButtonText(id, namePtr, textPtr); }
        finally { Marshal.FreeCoTaskMem(namePtr); Marshal.FreeCoTaskMem(textPtr); }
    }

    internal static bool WidgetComponent_GetButtonInteractable(ulong id, string buttonName)
    {
        EnsureInitialized();
        if (s_WidgetGetButtonInteractable == null) return true;
        IntPtr ptr = NativeObject.StringToUtf8(buttonName);
        try { s_WidgetGetButtonInteractable(id, ptr, out bool r); return r; }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static void WidgetComponent_SetButtonInteractable(ulong id, string buttonName, bool interactable)
    {
        EnsureInitialized();
        if (s_WidgetSetButtonInteractable == null) return;
        IntPtr ptr = NativeObject.StringToUtf8(buttonName);
        try { s_WidgetSetButtonInteractable(id, ptr, interactable); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static bool WidgetComponent_IsButtonHovered(ulong id, string buttonName)
    {
        EnsureInitialized();
        if (s_WidgetIsButtonHovered == null) return false;
        IntPtr ptr = NativeObject.StringToUtf8(buttonName);
        try { s_WidgetIsButtonHovered(id, ptr, out bool r); return r; }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static void WidgetComponent_SetButtonColors(ulong id, string buttonName, Mathf.Vector4 normalColor, Mathf.Vector4 hoverColor, Mathf.Vector4 pressedColor)
    {
        EnsureInitialized();
        if (s_WidgetSetButtonColors == null) return;
        IntPtr ptr = NativeObject.StringToUtf8(buttonName);
        var n = NativeObject.ToNative(normalColor);
        var h = NativeObject.ToNative(hoverColor);
        var p = NativeObject.ToNative(pressedColor);
        try { s_WidgetSetButtonColors(id, ptr, ref n, ref h, ref p); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static void AudioListenerComponent_GetEnabled(ulong id, out bool result) { EnsureInitialized(); result = false; s_AudioListenerGetEnabled?.Invoke(id, out result); }
    internal static void AudioListenerComponent_SetEnabled(ulong id, bool value) { EnsureInitialized(); s_AudioListenerSetEnabled?.Invoke(id, value); }
    internal static void AudioListenerComponent_GetPrimary(ulong id, out bool result) { EnsureInitialized(); result = false; s_AudioListenerGetPrimary?.Invoke(id, out result); }
    internal static void AudioListenerComponent_SetPrimary(ulong id, bool value) { EnsureInitialized(); s_AudioListenerSetPrimary?.Invoke(id, value); }
    internal static void AudioListenerComponent_GetDopplerScale(ulong id, out float result) { EnsureInitialized(); result = 1.0f; s_AudioListenerGetDopplerScale?.Invoke(id, out result); }
    internal static void AudioListenerComponent_SetDopplerScale(ulong id, float value) { EnsureInitialized(); s_AudioListenerSetDopplerScale?.Invoke(id, value); }
    internal static void AudioListenerComponent_GetDistanceFactor(ulong id, out float result) { EnsureInitialized(); result = 1.0f; s_AudioListenerGetDistanceFactor?.Invoke(id, out result); }
    internal static void AudioListenerComponent_SetDistanceFactor(ulong id, float value) { EnsureInitialized(); s_AudioListenerSetDistanceFactor?.Invoke(id, value); }
    internal static void AudioListenerComponent_GetRolloffScale(ulong id, out float result) { EnsureInitialized(); result = 1.0f; s_AudioListenerGetRolloffScale?.Invoke(id, out result); }
    internal static void AudioListenerComponent_SetRolloffScale(ulong id, float value) { EnsureInitialized(); s_AudioListenerSetRolloffScale?.Invoke(id, value); }

    internal static void AudioSourceComponent_GetSpatial(ulong id, out bool result) { EnsureInitialized(); result = false; s_AudioSourceGetSpatial?.Invoke(id, out result); }
    internal static void AudioSourceComponent_SetSpatial(ulong id, bool value) { EnsureInitialized(); s_AudioSourceSetSpatial?.Invoke(id, value); }
    internal static void AudioSourceComponent_GetMinDistance(ulong id, out float result) { EnsureInitialized(); result = 1.0f; s_AudioSourceGetMinDistance?.Invoke(id, out result); }
    internal static void AudioSourceComponent_SetMinDistance(ulong id, float value) { EnsureInitialized(); s_AudioSourceSetMinDistance?.Invoke(id, value); }
    internal static void AudioSourceComponent_GetMaxDistance(ulong id, out float result) { EnsureInitialized(); result = 50.0f; s_AudioSourceGetMaxDistance?.Invoke(id, out result); }
    internal static void AudioSourceComponent_SetMaxDistance(ulong id, float value) { EnsureInitialized(); s_AudioSourceSetMaxDistance?.Invoke(id, value); }

    // M0.2 Spatial Physics Queries
    internal static unsafe RaycastHit[] Scene_RaycastAll(Mathf.Vector3 origin, Mathf.Vector3 direction, float maxDistance, uint layerMask, int maxHits)
    {
        EnsureInitialized();
        if (s_SceneRaycastAll == null || maxHits <= 0) return Array.Empty<RaycastHit>();
        var ids = new ulong[maxHits];
        var pts = new NativeObject.Vector3[maxHits];
        var nrms = new NativeObject.Vector3[maxHits];
        var fracs = new float[maxHits];
        var o = NativeObject.ToNative(origin);
        var d = NativeObject.ToNative(direction);
        uint count;
        fixed (ulong* pIds = ids)
        fixed (NativeObject.Vector3* pPts = pts)
        fixed (NativeObject.Vector3* pNrms = nrms)
        fixed (float* pFracs = fracs)
            count = s_SceneRaycastAll(ref o, ref d, maxDistance, layerMask, (IntPtr)pIds, (IntPtr)pPts, (IntPtr)pNrms, (IntPtr)pFracs, (uint)maxHits);
        var hits = new RaycastHit[count];
        for (int i = 0; i < count; i++)
            hits[i] = new RaycastHit { Entity = ids[i] != 0 ? new Entity(ids[i]) : null, Point = NativeObject.ToManaged(pts[i]), Normal = NativeObject.ToManaged(nrms[i]) };
        return hits;
    }

    internal static ulong Scene_SphereCast(Mathf.Vector3 origin, float radius, Mathf.Vector3 direction, float maxDistance, uint layerMask, out Mathf.Vector3 point, out Mathf.Vector3 normal, out float fraction)
    {
        EnsureInitialized();
        point = Mathf.Vector3.Zero; normal = new Mathf.Vector3(0.0f, 1.0f, 0.0f); fraction = 0f;
        if (s_SceneSphereCast == null) return 0;
        var o = NativeObject.ToNative(origin); var d = NativeObject.ToNative(direction);
        ulong id = s_SceneSphereCast(ref o, radius, ref d, maxDistance, layerMask, out var pt, out var nrm, out fraction);
        if (id != 0) { point = NativeObject.ToManaged(pt); normal = NativeObject.ToManaged(nrm); }
        return id;
    }

    internal static unsafe ulong[] Scene_OverlapSphere(Mathf.Vector3 center, float radius, uint layerMask, int maxHits)
    {
        EnsureInitialized();
        if (s_SceneOverlapSphere == null || maxHits <= 0) return Array.Empty<ulong>();
        var buf = new ulong[maxHits];
        var c = NativeObject.ToNative(center);
        uint count;
        fixed (ulong* p = buf) count = s_SceneOverlapSphere(ref c, radius, layerMask, (IntPtr)p, (uint)maxHits);
        var res = new ulong[count]; Array.Copy(buf, res, count); return res;
    }

    internal static unsafe ulong[] Scene_OverlapBox(Mathf.Vector3 center, Mathf.Vector3 halfExtents, Mathf.Quaternion rotation, uint layerMask, int maxHits)
    {
        EnsureInitialized();
        if (s_SceneOverlapBox == null || maxHits <= 0) return Array.Empty<ulong>();
        var buf = new ulong[maxHits];
        var c = NativeObject.ToNative(center); var he = NativeObject.ToNative(halfExtents); var r = NativeObject.ToNative(rotation);
        uint count;
        fixed (ulong* p = buf) count = s_SceneOverlapBox(ref c, ref he, ref r, layerMask, (IntPtr)p, (uint)maxHits);
        var res = new ulong[count]; Array.Copy(buf, res, count); return res;
    }

    // M0.3 Prefab
    internal static ulong Entity_InstantiatePrefabByHandle(ulong handle, Mathf.Vector3 pos, Mathf.Quaternion rot)
    {
        EnsureInitialized();
        if (s_InstantiatePrefabByHandle == null) return 0;
        var p = NativeObject.ToNative(pos); var r = NativeObject.ToNative(rot);
        return s_InstantiatePrefabByHandle(handle, ref p, ref r);
    }

    internal static ulong Entity_InstantiatePrefabByPath(string path, Mathf.Vector3 pos, Mathf.Quaternion rot)
    {
        EnsureInitialized();
        if (s_InstantiatePrefabByPath == null) return 0;
        var p = NativeObject.ToNative(pos); var r = NativeObject.ToNative(rot);
        IntPtr ptr = NativeObject.StringToUtf8(path);
        try { return s_InstantiatePrefabByPath(ptr, ref p, ref r); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    // M0.2 RB3D Sensor & CC extras
    internal static void RigidbodyComponent_GetIsSensor(ulong id, out bool result) { EnsureInitialized(); result = false; s_RigidbodyGetIsSensor?.Invoke(id, out result); }
    internal static void RigidbodyComponent_SetIsSensor(ulong id, bool value) { EnsureInitialized(); s_RigidbodySetIsSensor?.Invoke(id, value); }
    internal static void CharacterControllerComponent_GetGroundVelocity(ulong id, out Mathf.Vector3 result) { EnsureInitialized(); result = Mathf.Vector3.Zero; if (s_CCGetGroundVelocity != null) { s_CCGetGroundVelocity(id, out var n); result = NativeObject.ToManaged(n); } }
    internal static void CharacterControllerComponent_GetLayer(ulong id, out uint result) { EnsureInitialized(); result = 3; s_CCGetLayer?.Invoke(id, out result); }
    internal static void CharacterControllerComponent_SetLayer(ulong id, uint value) { EnsureInitialized(); s_CCSetLayer?.Invoke(id, value); }
    internal static void CharacterControllerComponent_GetStickToFloorStepDown(ulong id, out float result) { EnsureInitialized(); result = 0.4f; s_CCGetStickToFloor?.Invoke(id, out result); }
    internal static void CharacterControllerComponent_SetStickToFloorStepDown(ulong id, float value) { EnsureInitialized(); s_CCSetStickToFloor?.Invoke(id, value); }

    // M0.3 NavAgentComponent
    internal static void NavAgentComponent_SetTarget(ulong id, Mathf.Vector3 target) { EnsureInitialized(); var v = NativeObject.ToNative(target); s_NavAgentSetTarget?.Invoke(id, ref v); }
    internal static void NavAgentComponent_ClearTarget(ulong id) { EnsureInitialized(); s_NavAgentClearTarget?.Invoke(id); }
    internal static float NavAgentComponent_GetMaxSpeed(ulong id) { EnsureInitialized(); float r = 4f; s_NavAgentGetMaxSpeed?.Invoke(id, out r); return r; }
    internal static void NavAgentComponent_SetMaxSpeed(ulong id, float v) { EnsureInitialized(); s_NavAgentSetMaxSpeed?.Invoke(id, v); }
    internal static float NavAgentComponent_GetRemainingDistance(ulong id) { EnsureInitialized(); float r = 0f; s_NavAgentGetRemainingDistance?.Invoke(id, out r); return r; }
    internal static bool NavAgentComponent_GetHasTarget(ulong id) { EnsureInitialized(); bool r = false; s_NavAgentGetHasTarget?.Invoke(id, out r); return r; }
    internal static Mathf.Vector3 NavAgentComponent_GetVelocity(ulong id) { EnsureInitialized(); if (s_NavAgentGetVelocity == null) return Mathf.Vector3.Zero; s_NavAgentGetVelocity(id, out var n); return NativeObject.ToManaged(n); }
    internal static Mathf.Vector3 NavAgentComponent_GetDesiredVelocity(ulong id) { EnsureInitialized(); if (s_NavAgentGetDesiredVelocity == null) return Mathf.Vector3.Zero; s_NavAgentGetDesiredVelocity(id, out var n); return NativeObject.ToManaged(n); }
    internal static int NavAgentComponent_GetFacingMode(ulong id) { EnsureInitialized(); int r = 0; s_NavAgentGetFacingMode?.Invoke(id, out r); return r; }
    internal static void NavAgentComponent_SetFacingMode(ulong id, int v) { EnsureInitialized(); s_NavAgentSetFacingMode?.Invoke(id, v); }
    internal static Mathf.Vector3 NavAgentComponent_GetFaceTarget(ulong id) { EnsureInitialized(); if (s_NavAgentGetFaceTarget == null) return Mathf.Vector3.Zero; s_NavAgentGetFaceTarget(id, out var n); return NativeObject.ToManaged(n); }
    internal static void NavAgentComponent_SetFaceTarget(ulong id, Mathf.Vector3 target) { EnsureInitialized(); var v = NativeObject.ToNative(target); s_NavAgentSetFaceTarget?.Invoke(id, ref v); }
    internal static bool NavAgentComponent_GetWasStuck(ulong id) { EnsureInitialized(); bool r = false; s_NavAgentGetWasStuck?.Invoke(id, out r); return r; }

    // M0.3 BehaviorTreeComponent & Managed BTNode Builder
    internal static string BehaviorTreeComponent_GetTreeName(ulong id) { EnsureInitialized(); if (s_BTGetTreeName == null) return ""; s_BTGetTreeName(id, out IntPtr p); return NativeObject.Utf8ToString(p) ?? ""; }
    internal static void BehaviorTreeComponent_SetTreeName(ulong id, string v) { EnsureInitialized(); if (s_BTSetTreeName == null) return; IntPtr p = NativeObject.StringToUtf8(v); try { s_BTSetTreeName(id, p); } finally { Marshal.FreeCoTaskMem(p); } }
    internal static bool BehaviorTreeComponent_GetEnabled(ulong id) { EnsureInitialized(); bool r = false; s_BTGetEnabled?.Invoke(id, out r); return r; }
    internal static void BehaviorTreeComponent_SetEnabled(ulong id, bool v) { EnsureInitialized(); s_BTSetEnabled?.Invoke(id, v); }
    internal static float BehaviorTreeComponent_GetTickInterval(ulong id) { EnsureInitialized(); float r = 0f; s_BTGetTickInterval?.Invoke(id, out r); return r; }
    internal static void BehaviorTreeComponent_SetTickInterval(ulong id, float v) { EnsureInitialized(); s_BTSetTickInterval?.Invoke(id, v); }
    internal static float BehaviorTreeComponent_GetSightRange(ulong id) { EnsureInitialized(); float r = 18f; s_BTGetSightRange?.Invoke(id, out r); return r; }
    internal static void BehaviorTreeComponent_SetSightRange(ulong id, float v) { EnsureInitialized(); s_BTSetSightRange?.Invoke(id, v); }
    internal static float BehaviorTreeComponent_GetSightHalfAngle(ulong id) { EnsureInitialized(); float r = 55f; s_BTGetSightHalfAngle?.Invoke(id, out r); return r; }
    internal static void BehaviorTreeComponent_SetSightHalfAngle(ulong id, float v) { EnsureInitialized(); s_BTSetSightHalfAngle?.Invoke(id, v); }
    internal static float BehaviorTreeComponent_GetHearingRange(ulong id) { EnsureInitialized(); float r = 14f; s_BTGetHearingRange?.Invoke(id, out r); return r; }
    internal static void BehaviorTreeComponent_SetHearingRange(ulong id, float v) { EnsureInitialized(); s_BTSetHearingRange?.Invoke(id, v); }
    internal static bool BehaviorTreeComponent_GetCanSeeTarget(ulong id) { EnsureInitialized(); bool r = false; s_BTGetCanSeeTarget?.Invoke(id, out r); return r; }
    internal static bool BehaviorTreeComponent_GetHasAlert(ulong id) { EnsureInitialized(); bool r = false; s_BTGetHasAlert?.Invoke(id, out r); return r; }
    internal static bool BehaviorTreeComponent_GetHasHeardSound(ulong id) { EnsureInitialized(); bool r = false; s_BTGetHasHeardSound?.Invoke(id, out r); return r; }
    internal static Mathf.Vector3 BehaviorTreeComponent_GetLastKnownTargetPos(ulong id) { EnsureInitialized(); if (s_BTGetLastKnownTargetPos == null) return Mathf.Vector3.Zero; s_BTGetLastKnownTargetPos(id, out var n); return NativeObject.ToManaged(n); }
    internal static Mathf.Vector3 BehaviorTreeComponent_GetLastHeardPos(ulong id) { EnsureInitialized(); if (s_BTGetLastHeardPos == null) return Mathf.Vector3.Zero; s_BTGetLastHeardPos(id, out var n); return NativeObject.ToManaged(n); }
    internal static ulong BehaviorTreeComponent_GetPerceivedTargetUUID(ulong id) { EnsureInitialized(); ulong r = 0; s_BTGetPerceivedTargetUUID?.Invoke(id, out r); return r; }
    internal static void BehaviorTreeComponent_NotifySound(ulong id, Mathf.Vector3 pos, float radius) { EnsureInitialized(); var v = NativeObject.ToNative(pos); s_BTNotifySound?.Invoke(id, ref v, radius); }
    internal static void BehaviorTreeComponent_SetBBBool(ulong id, string key, bool v) { EnsureInitialized(); if (s_BTSetBBBool == null) return; IntPtr k = NativeObject.StringToUtf8(key); try { s_BTSetBBBool(id, k, v); } finally { Marshal.FreeCoTaskMem(k); } }
    internal static bool BehaviorTreeComponent_GetBBBool(ulong id, string key, bool def) { EnsureInitialized(); if (s_BTGetBBBool == null) return def; IntPtr k = NativeObject.StringToUtf8(key); try { return s_BTGetBBBool(id, k, def); } finally { Marshal.FreeCoTaskMem(k); } }
    internal static void BehaviorTreeComponent_SetBBInt(ulong id, string key, int v) { EnsureInitialized(); if (s_BTSetBBInt == null) return; IntPtr k = NativeObject.StringToUtf8(key); try { s_BTSetBBInt(id, k, v); } finally { Marshal.FreeCoTaskMem(k); } }
    internal static int BehaviorTreeComponent_GetBBInt(ulong id, string key, int def) { EnsureInitialized(); if (s_BTGetBBInt == null) return def; IntPtr k = NativeObject.StringToUtf8(key); try { return s_BTGetBBInt(id, k, def); } finally { Marshal.FreeCoTaskMem(k); } }
    internal static void BehaviorTreeComponent_SetBBFloat(ulong id, string key, float v) { EnsureInitialized(); if (s_BTSetBBFloat == null) return; IntPtr k = NativeObject.StringToUtf8(key); try { s_BTSetBBFloat(id, k, v); } finally { Marshal.FreeCoTaskMem(k); } }
    internal static float BehaviorTreeComponent_GetBBFloat(ulong id, string key, float def) { EnsureInitialized(); if (s_BTGetBBFloat == null) return def; IntPtr k = NativeObject.StringToUtf8(key); try { return s_BTGetBBFloat(id, k, def); } finally { Marshal.FreeCoTaskMem(k); } }
    internal static void BehaviorTreeComponent_SetBBVec3(ulong id, string key, Mathf.Vector3 v) { EnsureInitialized(); if (s_BTSetBBVec3 == null) return; var nv = NativeObject.ToNative(v); IntPtr k = NativeObject.StringToUtf8(key); try { s_BTSetBBVec3(id, k, ref nv); } finally { Marshal.FreeCoTaskMem(k); } }
    internal static Mathf.Vector3 BehaviorTreeComponent_GetBBVec3(ulong id, string key, Mathf.Vector3 def) { EnsureInitialized(); if (s_BTGetBBVec3 == null) return def; var nd = NativeObject.ToNative(def); IntPtr k = NativeObject.StringToUtf8(key); try { s_BTGetBBVec3(id, k, ref nd, out var o); return NativeObject.ToManaged(o); } finally { Marshal.FreeCoTaskMem(k); } }
    internal static void BehaviorTreeComponent_SetBBString(ulong id, string key, string v) { EnsureInitialized(); if (s_BTSetBBString == null) return; IntPtr k = NativeObject.StringToUtf8(key); IntPtr vp = NativeObject.StringToUtf8(v); try { s_BTSetBBString(id, k, vp); } finally { Marshal.FreeCoTaskMem(k); Marshal.FreeCoTaskMem(vp); } }
    internal static string BehaviorTreeComponent_GetBBString(ulong id, string key) { EnsureInitialized(); if (s_BTGetBBString == null) return ""; IntPtr k = NativeObject.StringToUtf8(key); try { s_BTGetBBString(id, k, out IntPtr p); return NativeObject.Utf8ToString(p) ?? ""; } finally { Marshal.FreeCoTaskMem(k); } }
    internal static void BehaviorTreeComponent_SetBBUInt64(ulong id, string key, ulong v) { EnsureInitialized(); if (s_BTSetBBUInt64 == null) return; IntPtr k = NativeObject.StringToUtf8(key); try { s_BTSetBBUInt64(id, k, v); } finally { Marshal.FreeCoTaskMem(k); } }
    internal static ulong BehaviorTreeComponent_GetBBUInt64(ulong id, string key, ulong def) { EnsureInitialized(); if (s_BTGetBBUInt64 == null) return def; IntPtr k = NativeObject.StringToUtf8(key); try { return s_BTGetBBUInt64(id, k, def); } finally { Marshal.FreeCoTaskMem(k); } }
    internal static void BehaviorTreeComponent_Reset(ulong id) { EnsureInitialized(); s_BTReset?.Invoke(id); }
    internal static void BehaviorTreeComponent_SetRootNode(ulong id, ulong nodeHandle) { EnsureInitialized(); s_BTSetRootNode?.Invoke(id, nodeHandle); }
    internal static void BT_SetManagedNodeCallback(ComponentNativeAPI.Funcs.ManagedBTCallbackFn cb) { EnsureInitialized(); s_BTSetManagedNodeCallback?.Invoke(cb); }
    internal static unsafe ulong BT_CreateCompositeNode(int kind, string name, ulong[] children)
    {
        EnsureInitialized();
        if (s_BTCreateCompositeNode == null) return 0;
        IntPtr np = NativeObject.StringToUtf8(name);
        try
        {
            if (children.Length == 0) return s_BTCreateCompositeNode(kind, np, IntPtr.Zero, 0);
            fixed (ulong* p = children) return s_BTCreateCompositeNode(kind, np, (IntPtr)p, (uint)children.Length);
        }
        finally { Marshal.FreeCoTaskMem(np); }
    }
    internal static ulong BT_CreateDecoratorNode(int kind, string name, ulong child, float param)
    {
        EnsureInitialized();
        if (s_BTCreateDecoratorNode == null) return 0;
        IntPtr np = NativeObject.StringToUtf8(name);
        try { return s_BTCreateDecoratorNode(kind, np, child, param); }
        finally { Marshal.FreeCoTaskMem(np); }
    }
    internal static ulong BT_CreateWaitNode(string name, float duration)
    {
        EnsureInitialized();
        if (s_BTCreateWaitNode == null) return 0;
        IntPtr np = NativeObject.StringToUtf8(name);
        try { return s_BTCreateWaitNode(np, duration); }
        finally { Marshal.FreeCoTaskMem(np); }
    }
    internal static ulong BT_CreateLeafNode(int kind, string name, ulong callbackKey)
    {
        EnsureInitialized();
        if (s_BTCreateLeafNode == null) return 0;
        IntPtr np = NativeObject.StringToUtf8(name);
        try { return s_BTCreateLeafNode(kind, np, callbackKey); }
        finally { Marshal.FreeCoTaskMem(np); }
    }

    // M0.3 RagdollComponent
    internal static bool RagdollComponent_GetActive(ulong id) { EnsureInitialized(); bool r = false; s_RagdollGetActive?.Invoke(id, out r); return r; }
    internal static void RagdollComponent_SetActive(ulong id, bool v) { EnsureInitialized(); s_RagdollSetActive?.Invoke(id, v); }
    internal static float RagdollComponent_GetBlendWeight(ulong id) { EnsureInitialized(); float r = 1f; s_RagdollGetBlendWeight?.Invoke(id, out r); return r; }
    internal static void RagdollComponent_SetBlendWeight(ulong id, float v) { EnsureInitialized(); s_RagdollSetBlendWeight?.Invoke(id, v); }
    internal static float RagdollComponent_GetTotalMass(ulong id) { EnsureInitialized(); float r = 70f; s_RagdollGetTotalMass?.Invoke(id, out r); return r; }
    internal static void RagdollComponent_AddImpulse(ulong id, Mathf.Vector3 imp, int jointIndex) { EnsureInitialized(); var v = NativeObject.ToNative(imp); s_RagdollAddImpulse?.Invoke(id, ref v, jointIndex); }
    internal static bool RagdollComponent_AddImpulseAtPosition(ulong id, Mathf.Vector3 imp, Mathf.Vector3 pos) { EnsureInitialized(); if (s_RagdollAddImpulseAtPosition == null) return false; var vi = NativeObject.ToNative(imp); var vp = NativeObject.ToNative(pos); return s_RagdollAddImpulseAtPosition(id, ref vi, ref vp); }
    internal static Mathf.Vector3 RagdollComponent_GetHipsPosition(ulong id) { EnsureInitialized(); if (s_RagdollGetHipsPosition == null) return Mathf.Vector3.Zero; s_RagdollGetHipsPosition(id, out var n); return NativeObject.ToManaged(n); }
    internal static float RagdollComponent_GetAverageSpeed(ulong id) { EnsureInitialized(); float r = 0f; s_RagdollGetAverageSpeed?.Invoke(id, out r); return r; }
    internal static bool RagdollComponent_IsSettled(ulong id, float speedThreshold, float settledTime) { EnsureInitialized(); return s_RagdollIsSettled != null && s_RagdollIsSettled(id, speedThreshold, settledTime); }
    internal static bool RagdollComponent_IsFaceUp(ulong id) { EnsureInitialized(); return s_RagdollIsFaceUp != null && s_RagdollIsFaceUp(id); }

    // M0.3 SkeletalMeshComponent
    internal static bool SkeletalMeshComponent_PlayMontage(ulong id, string pathOrHandle, float blendIn, float blendOut, float playRate, bool loop)
    {
        EnsureInitialized();
        if (s_SkelPlayMontage == null) return false;
        IntPtr p = NativeObject.StringToUtf8(pathOrHandle);
        try { return s_SkelPlayMontage(id, p, blendIn, blendOut, playRate, loop); }
        finally { Marshal.FreeCoTaskMem(p); }
    }
    internal static void SkeletalMeshComponent_StopMontage(ulong id, float blendOut) { EnsureInitialized(); s_SkelStopMontage?.Invoke(id, blendOut); }
    internal static bool SkeletalMeshComponent_GetFootIKEnabled(ulong id) { EnsureInitialized(); bool r = false; s_SkelGetFootIKEnabled?.Invoke(id, out r); return r; }
    internal static void SkeletalMeshComponent_SetFootIKEnabled(ulong id, bool v) { EnsureInitialized(); s_SkelSetFootIKEnabled?.Invoke(id, v); }
    internal static float SkeletalMeshComponent_GetFootIKWeight(ulong id) { EnsureInitialized(); float r = 0f; s_SkelGetFootIKWeight?.Invoke(id, out r); return r; }
    internal static void SkeletalMeshComponent_SetFootIKWeight(ulong id, float v) { EnsureInitialized(); s_SkelSetFootIKWeight?.Invoke(id, v); }
    internal static bool SkeletalMeshComponent_GetLookAtEnabled(ulong id) { EnsureInitialized(); bool r = false; s_SkelGetLookAtEnabled?.Invoke(id, out r); return r; }
    internal static void SkeletalMeshComponent_SetLookAtEnabled(ulong id, bool v) { EnsureInitialized(); s_SkelSetLookAtEnabled?.Invoke(id, v); }
    internal static float SkeletalMeshComponent_GetLookAtWeight(ulong id) { EnsureInitialized(); float r = 0f; s_SkelGetLookAtWeight?.Invoke(id, out r); return r; }
    internal static void SkeletalMeshComponent_SetLookAtWeight(ulong id, float v) { EnsureInitialized(); s_SkelSetLookAtWeight?.Invoke(id, v); }
    internal static Mathf.Vector3 SkeletalMeshComponent_GetLookAtTarget(ulong id) { EnsureInitialized(); if (s_SkelGetLookAtTarget == null) return Mathf.Vector3.Zero; s_SkelGetLookAtTarget(id, out var n); return NativeObject.ToManaged(n); }
    internal static void SkeletalMeshComponent_SetLookAtTarget(ulong id, Mathf.Vector3 v) { EnsureInitialized(); var nv = NativeObject.ToNative(v); s_SkelSetLookAtTarget?.Invoke(id, ref nv); }
    internal static bool SkeletalMeshComponent_GetHasRootMotion(ulong id) { EnsureInitialized(); return s_SkelGetHasRootMotion != null && s_SkelGetHasRootMotion(id); }
    internal static Mathf.Vector3 SkeletalMeshComponent_GetRootMotionDelta(ulong id) { EnsureInitialized(); if (s_SkelGetRootMotionDelta == null) return Mathf.Vector3.Zero; s_SkelGetRootMotionDelta(id, out var n); return NativeObject.ToManaged(n); }
    internal static bool SkeletalMeshComponent_GetSocketWorldTransform(ulong id, string socketName, out Mathf.Vector3 pos, out Mathf.Quaternion rot)
    {
        EnsureInitialized();
        pos = Mathf.Vector3.Zero; rot = Mathf.Quaternion.Identity;
        if (s_SkelGetSocketWorldTransform == null) return false;
        IntPtr p = NativeObject.StringToUtf8(socketName);
        try
        {
            bool ok = s_SkelGetSocketWorldTransform(id, p, out var np, out var nr);
            if (ok) { pos = NativeObject.ToManaged(np); rot = NativeObject.ToManaged(nr); }
            return ok;
        }
        finally { Marshal.FreeCoTaskMem(p); }
    }

    // M1.1 Animator Trigger & M1.3 CharacterController Action Feel
    internal static void AnimatorComponent_SetTrigger(ulong id, string name, float bufferSeconds)
    {
        EnsureInitialized();
        if (s_AnimSetTrigger == null || string.IsNullOrEmpty(name)) return;
        IntPtr p = NativeObject.StringToUtf8(name);
        try { s_AnimSetTrigger(id, p, bufferSeconds); }
        finally { Marshal.FreeCoTaskMem(p); }
    }
    internal static void AnimatorComponent_ResetTrigger(ulong id, string name)
    {
        EnsureInitialized();
        if (s_AnimResetTrigger == null || string.IsNullOrEmpty(name)) return;
        IntPtr p = NativeObject.StringToUtf8(name);
        try { s_AnimResetTrigger(id, p); }
        finally { Marshal.FreeCoTaskMem(p); }
    }
    internal static int CharacterControllerComponent_GetGroundState(ulong id) { EnsureInitialized(); return s_CCGetGroundState != null ? s_CCGetGroundState(id) : 3; }
    internal static void CharacterControllerComponent_RequestJump(ulong id, float jumpSpeed) { EnsureInitialized(); s_CCRequestJump?.Invoke(id, jumpSpeed); }
    internal static bool CharacterControllerComponent_CanJump(ulong id) { EnsureInitialized(); return s_CCCanJump != null && s_CCCanJump(id); }
    internal static float CharacterControllerComponent_GetCoyoteTime(ulong id) { EnsureInitialized(); float r = 0.12f; s_CCGetCoyoteTime?.Invoke(id, out r); return r; }
    internal static void CharacterControllerComponent_SetCoyoteTime(ulong id, float v) { EnsureInitialized(); s_CCSetCoyoteTime?.Invoke(id, v); }
    internal static float CharacterControllerComponent_GetJumpBufferTime(ulong id) { EnsureInitialized(); float r = 0.12f; s_CCGetJumpBufferTime?.Invoke(id, out r); return r; }
    internal static void CharacterControllerComponent_SetJumpBufferTime(ulong id, float v) { EnsureInitialized(); s_CCSetJumpBufferTime?.Invoke(id, v); }
    internal static float CharacterControllerComponent_GetAirControlFactor(ulong id) { EnsureInitialized(); float r = 0.45f; s_CCGetAirControlFactor?.Invoke(id, out r); return r; }
    internal static void CharacterControllerComponent_SetAirControlFactor(ulong id, float v) { EnsureInitialized(); s_CCSetAirControlFactor?.Invoke(id, v); }
    internal static float CharacterControllerComponent_GetSlopeSlideSpeed(ulong id) { EnsureInitialized(); float r = 3.5f; s_CCGetSlopeSlideSpeed?.Invoke(id, out r); return r; }
    internal static void CharacterControllerComponent_SetSlopeSlideSpeed(ulong id, float v) { EnsureInitialized(); s_CCSetSlopeSlideSpeed?.Invoke(id, v); }
    internal static int CharacterControllerComponent_GetRootMotionMode(ulong id) { EnsureInitialized(); return s_CCGetRootMotionMode != null ? s_CCGetRootMotionMode(id) : 2; }
    internal static void CharacterControllerComponent_SetRootMotionMode(ulong id, int mode) { EnsureInitialized(); s_CCSetRootMotionMode?.Invoke(id, mode); }

    // M2 VirtualCamera, SpringArm, TimeDilation, GameplayTag
    internal static int VirtualCameraComponent_GetPriority(ulong id) { EnsureInitialized(); return s_VCamGetPriority != null ? s_VCamGetPriority(id) : 0; }
    internal static void VirtualCameraComponent_SetPriority(ulong id, int v) { EnsureInitialized(); s_VCamSetPriority?.Invoke(id, v); }
    internal static bool VirtualCameraComponent_GetActive(ulong id) { EnsureInitialized(); return s_VCamGetActive != null && s_VCamGetActive(id); }
    internal static void VirtualCameraComponent_SetActive(ulong id, bool v) { EnsureInitialized(); s_VCamSetActive?.Invoke(id, v); }
    internal static int VirtualCameraComponent_GetMode(ulong id) { EnsureInitialized(); return s_VCamGetMode != null ? s_VCamGetMode(id) : 0; }
    internal static void VirtualCameraComponent_SetMode(ulong id, int v) { EnsureInitialized(); s_VCamSetMode?.Invoke(id, v); }
    internal static float VirtualCameraComponent_GetFov(ulong id) { EnsureInitialized(); float r = 60f; s_VCamGetFov?.Invoke(id, out r); return r; }
    internal static void VirtualCameraComponent_SetFov(ulong id, float v) { EnsureInitialized(); s_VCamSetFov?.Invoke(id, v); }
    internal static float VirtualCameraComponent_GetDynamicFovOffset(ulong id) { EnsureInitialized(); float r = 0f; s_VCamGetDynamicFovOffset?.Invoke(id, out r); return r; }
    internal static void VirtualCameraComponent_SetDynamicFovOffset(ulong id, float v) { EnsureInitialized(); s_VCamSetDynamicFovOffset?.Invoke(id, v); }
    internal static float VirtualCameraComponent_GetBlendDuration(ulong id) { EnsureInitialized(); float r = 0.3f; s_VCamGetBlendDuration?.Invoke(id, out r); return r; }
    internal static void VirtualCameraComponent_SetBlendDuration(ulong id, float v) { EnsureInitialized(); s_VCamSetBlendDuration?.Invoke(id, v); }
    internal static int VirtualCameraComponent_GetBlendCurve(ulong id) { EnsureInitialized(); return s_VCamGetBlendCurve != null ? s_VCamGetBlendCurve(id) : 1; }
    internal static void VirtualCameraComponent_SetBlendCurve(ulong id, int v) { EnsureInitialized(); s_VCamSetBlendCurve?.Invoke(id, v); }
    internal static ulong VirtualCameraComponent_GetFollowTargetUUID(ulong id) { EnsureInitialized(); return s_VCamGetFollowTarget != null ? s_VCamGetFollowTarget(id) : 0UL; }
    internal static void VirtualCameraComponent_SetFollowTargetUUID(ulong id, ulong v) { EnsureInitialized(); s_VCamSetFollowTarget?.Invoke(id, v); }
    internal static ulong VirtualCameraComponent_GetLookAtTargetUUID(ulong id) { EnsureInitialized(); return s_VCamGetLookAtTarget != null ? s_VCamGetLookAtTarget(id) : 0UL; }
    internal static void VirtualCameraComponent_SetLookAtTargetUUID(ulong id, ulong v) { EnsureInitialized(); s_VCamSetLookAtTarget?.Invoke(id, v); }
    internal static Mathf.Vector3 VirtualCameraComponent_GetFollowOffset(ulong id) { EnsureInitialized(); if (s_VCamGetFollowOffset == null) return new Mathf.Vector3(0f, 1.6f, 0f); s_VCamGetFollowOffset(id, out var n); return NativeObject.ToManaged(n); }
    internal static void VirtualCameraComponent_SetFollowOffset(ulong id, Mathf.Vector3 v) { EnsureInitialized(); var nv = NativeObject.ToNative(v); s_VCamSetFollowOffset?.Invoke(id, ref nv); }
    internal static float VirtualCameraComponent_GetYaw(ulong id) { EnsureInitialized(); float r = 0f; s_VCamGetYaw?.Invoke(id, out r); return r; }
    internal static void VirtualCameraComponent_SetYaw(ulong id, float v) { EnsureInitialized(); s_VCamSetYaw?.Invoke(id, v); }
    internal static float VirtualCameraComponent_GetPitch(ulong id) { EnsureInitialized(); float r = -15f; s_VCamGetPitch?.Invoke(id, out r); return r; }
    internal static void VirtualCameraComponent_SetPitch(ulong id, float v) { EnsureInitialized(); s_VCamSetPitch?.Invoke(id, v); }
    internal static float VirtualCameraComponent_GetDamping(ulong id) { EnsureInitialized(); float r = 10f; s_VCamGetDamping?.Invoke(id, out r); return r; }
    internal static void VirtualCameraComponent_SetDamping(ulong id, float v) { EnsureInitialized(); s_VCamSetDamping?.Invoke(id, v); }

    internal static float SpringArmComponent_GetTargetArmLength(ulong id) { EnsureInitialized(); float r = 4f; s_SpringGetTargetLen?.Invoke(id, out r); return r; }
    internal static void SpringArmComponent_SetTargetArmLength(ulong id, float v) { EnsureInitialized(); s_SpringSetTargetLen?.Invoke(id, v); }
    internal static float SpringArmComponent_GetCurrentArmLength(ulong id) { EnsureInitialized(); float r = 4f; s_SpringGetCurrentLen?.Invoke(id, out r); return r; }
    internal static float SpringArmComponent_GetProbeRadius(ulong id) { EnsureInitialized(); float r = 0.22f; s_SpringGetProbeRadius?.Invoke(id, out r); return r; }
    internal static void SpringArmComponent_SetProbeRadius(ulong id, float v) { EnsureInitialized(); s_SpringSetProbeRadius?.Invoke(id, v); }
    internal static float SpringArmComponent_GetPullInSpeed(ulong id) { EnsureInitialized(); float r = 28f; s_SpringGetPullInSpeed?.Invoke(id, out r); return r; }
    internal static void SpringArmComponent_SetPullInSpeed(ulong id, float v) { EnsureInitialized(); s_SpringSetPullInSpeed?.Invoke(id, v); }
    internal static float SpringArmComponent_GetEaseOutSpeed(ulong id) { EnsureInitialized(); float r = 6f; s_SpringGetEaseOutSpeed?.Invoke(id, out r); return r; }
    internal static void SpringArmComponent_SetEaseOutSpeed(ulong id, float v) { EnsureInitialized(); s_SpringSetEaseOutSpeed?.Invoke(id, v); }
    internal static float SpringArmComponent_GetMinDitherDistance(ulong id) { EnsureInitialized(); float r = 1.2f; s_SpringGetMinDitherDist?.Invoke(id, out r); return r; }
    internal static void SpringArmComponent_SetMinDitherDistance(ulong id, float v) { EnsureInitialized(); s_SpringSetMinDitherDist?.Invoke(id, v); }
    internal static Mathf.Vector3 SpringArmComponent_GetSocketOffset(ulong id) { EnsureInitialized(); if (s_SpringGetSocketOffset == null) return new Mathf.Vector3(0f, 0.2f, 0f); s_SpringGetSocketOffset(id, out var n); return NativeObject.ToManaged(n); }
    internal static void SpringArmComponent_SetSocketOffset(ulong id, Mathf.Vector3 v) { EnsureInitialized(); var nv = NativeObject.ToNative(v); s_SpringSetSocketOffset?.Invoke(id, ref nv); }

    internal static float TimeDilationComponent_GetLocalTimeScale(ulong id) { EnsureInitialized(); float r = 1f; s_TDGetScale?.Invoke(id, out r); return r; }
    internal static void TimeDilationComponent_SetLocalTimeScale(ulong id, float v) { EnsureInitialized(); s_TDSetScale?.Invoke(id, v); }
    internal static int TimeDilationComponent_GetGroup(ulong id) { EnsureInitialized(); return s_TDGetGroup != null ? s_TDGetGroup(id) : 0; }
    internal static void TimeDilationComponent_SetGroup(ulong id, int v) { EnsureInitialized(); s_TDSetGroup?.Invoke(id, v); }

    internal static void GameplayTagComponent_AddTag(ulong id, string tag) { EnsureInitialized(); if (s_TagAdd == null || string.IsNullOrEmpty(tag)) return; IntPtr p = NativeObject.StringToUtf8(tag); try { s_TagAdd(id, p); } finally { Marshal.FreeCoTaskMem(p); } }
    internal static void GameplayTagComponent_RemoveTag(ulong id, string tag) { EnsureInitialized(); if (s_TagRemove == null || string.IsNullOrEmpty(tag)) return; IntPtr p = NativeObject.StringToUtf8(tag); try { s_TagRemove(id, p); } finally { Marshal.FreeCoTaskMem(p); } }
    internal static void GameplayTagComponent_ClearTags(ulong id) { EnsureInitialized(); s_TagClear?.Invoke(id); }
    internal static bool GameplayTagComponent_HasTag(ulong id, string tag) { EnsureInitialized(); if (s_TagHas == null || string.IsNullOrEmpty(tag)) return false; IntPtr p = NativeObject.StringToUtf8(tag); try { return s_TagHas(id, p); } finally { Marshal.FreeCoTaskMem(p); } }
    internal static string GameplayTagComponent_GetTagsCsv(ulong id) { EnsureInitialized(); if (s_TagGetCsv == null) return ""; s_TagGetCsv(id, out IntPtr p); return NativeObject.Utf8ToString(p) ?? ""; }

    internal static ulong VfxEffectComponent_GetEffectHandle(ulong id) { EnsureInitialized(); return s_VfxGetHandle != null ? s_VfxGetHandle(id) : 0UL; }
    internal static void VfxEffectComponent_SetEffectHandle(ulong id, ulong h) { EnsureInitialized(); s_VfxSetHandle?.Invoke(id, h); }
    internal static void VfxEffectComponent_Play(ulong id) { EnsureInitialized(); s_VfxPlay?.Invoke(id); }
    internal static void VfxEffectComponent_Stop(ulong id) { EnsureInitialized(); s_VfxStop?.Invoke(id); }
    internal static bool VfxEffectComponent_IsPlaying(ulong id) { EnsureInitialized(); return s_VfxIsPlaying != null && s_VfxIsPlaying(id); }
    internal static bool VfxEffectComponent_GetLoop(ulong id) { EnsureInitialized(); return s_VfxGetLoop != null && s_VfxGetLoop(id); }
    internal static void VfxEffectComponent_SetLoop(ulong id, bool v) { EnsureInitialized(); s_VfxSetLoop?.Invoke(id, v); }
    internal static float VfxEffectComponent_GetSpeed(ulong id) { EnsureInitialized(); float r = 1f; s_VfxGetSpeed?.Invoke(id, out r); return r; }
    internal static void VfxEffectComponent_SetSpeed(ulong id, float v) { EnsureInitialized(); s_VfxSetSpeed?.Invoke(id, v); }
    internal static float VfxEffectComponent_GetScale(ulong id) { EnsureInitialized(); float r = 1f; s_VfxGetScale?.Invoke(id, out r); return r; }
    internal static void VfxEffectComponent_SetScale(ulong id, float v) { EnsureInitialized(); s_VfxSetScale?.Invoke(id, v); }
    internal static void VfxEffectComponent_SetDynamicInput(ulong id, int idx, float v) { EnsureInitialized(); s_VfxSetDynInput?.Invoke(id, idx, v); }

    internal static bool TrailRendererComponent_GetEmitting(ulong id) { EnsureInitialized(); return s_TrailGetEmitting != null && s_TrailGetEmitting(id); }
    internal static void TrailRendererComponent_SetEmitting(ulong id, bool v) { EnsureInitialized(); s_TrailSetEmitting?.Invoke(id, v); }
    internal static float TrailRendererComponent_GetLifetime(ulong id) { EnsureInitialized(); float r = 0.35f; s_TrailGetLifetime?.Invoke(id, out r); return r; }
    internal static void TrailRendererComponent_SetLifetime(ulong id, float v) { EnsureInitialized(); s_TrailSetLifetime?.Invoke(id, v); }
    internal static float TrailRendererComponent_GetStartWidth(ulong id) { EnsureInitialized(); float r = 0.25f; s_TrailGetStartWidth?.Invoke(id, out r); return r; }
    internal static void TrailRendererComponent_SetStartWidth(ulong id, float v) { EnsureInitialized(); s_TrailSetStartWidth?.Invoke(id, v); }
    internal static float TrailRendererComponent_GetEndWidth(ulong id) { EnsureInitialized(); float r = 0.02f; s_TrailGetEndWidth?.Invoke(id, out r); return r; }
    internal static void TrailRendererComponent_SetEndWidth(ulong id, float v) { EnsureInitialized(); s_TrailSetEndWidth?.Invoke(id, v); }
    internal static void TrailRendererComponent_Clear(ulong id) { EnsureInitialized(); s_TrailClear?.Invoke(id); }

    internal static float DecalComponent_GetOpacity(ulong id) { EnsureInitialized(); float r = 1f; s_DecalGetOpacity?.Invoke(id, out r); return r; }
    internal static void DecalComponent_SetOpacity(ulong id, float v) { EnsureInitialized(); s_DecalSetOpacity?.Invoke(id, v); }
    internal static float DecalComponent_GetLifetime(ulong id) { EnsureInitialized(); float r = 0f; s_DecalGetLifetime?.Invoke(id, out r); return r; }
    internal static void DecalComponent_SetLifetime(ulong id, float v) { EnsureInitialized(); s_DecalSetLifetime?.Invoke(id, v); }
    internal static float DecalComponent_GetFadeOutDuration(ulong id) { EnsureInitialized(); float r = 0.5f; s_DecalGetFadeOut?.Invoke(id, out r); return r; }
    internal static void DecalComponent_SetFadeOutDuration(ulong id, float v) { EnsureInitialized(); s_DecalSetFadeOut?.Invoke(id, v); }

    internal static bool AudioReverbZoneComponent_GetEnabled(ulong id) { EnsureInitialized(); return s_RevGetEnabled != null && s_RevGetEnabled(id); }
    internal static void AudioReverbZoneComponent_SetEnabled(ulong id, bool v) { EnsureInitialized(); s_RevSetEnabled?.Invoke(id, v); }
    internal static float AudioReverbZoneComponent_GetMinDistance(ulong id) { EnsureInitialized(); float r = 3f; s_RevGetMinDist?.Invoke(id, out r); return r; }
    internal static void AudioReverbZoneComponent_SetMinDistance(ulong id, float v) { EnsureInitialized(); s_RevSetMinDist?.Invoke(id, v); }
    internal static float AudioReverbZoneComponent_GetMaxDistance(ulong id) { EnsureInitialized(); float r = 15f; s_RevGetMaxDist?.Invoke(id, out r); return r; }
    internal static void AudioReverbZoneComponent_SetMaxDistance(ulong id, float v) { EnsureInitialized(); s_RevSetMaxDist?.Invoke(id, v); }
    internal static float AudioReverbZoneComponent_GetDecayTime(ulong id) { EnsureInitialized(); float r = 1500f; s_RevGetDecay?.Invoke(id, out r); return r; }
    internal static void AudioReverbZoneComponent_SetDecayTime(ulong id, float v) { EnsureInitialized(); s_RevSetDecay?.Invoke(id, v); }
    internal static float AudioReverbZoneComponent_GetWetLevel(ulong id) { EnsureInitialized(); float r = -6f; s_RevGetWet?.Invoke(id, out r); return r; }
    internal static void AudioReverbZoneComponent_SetWetLevel(ulong id, float v) { EnsureInitialized(); s_RevSetWet?.Invoke(id, v); }
}
