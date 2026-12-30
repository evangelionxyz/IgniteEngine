// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core;

namespace Ignite;

public enum TransitionStage
{
    Idle = 0,
    FadeOut = 1,
    LoadingAssets = 2,
    Swapping = 3,
    FadeIn = 4
}

public static class SceneLoader
{
    public static bool LoadAsync(
        ulong sceneHandle,
        string loadingDocumentPath = "",
        float fadeOutSec = 0.25f,
        float fadeInSec = 0.25f,
        float minDisplaySec = 0.0f)
        => CoreInternalCalls.Scene_LoadAsync(sceneHandle, loadingDocumentPath, fadeOutSec, fadeInSec, minDisplaySec);

    public static float Progress => CoreInternalCalls.Scene_GetTransitionProgress();
    public static TransitionStage Stage => (TransitionStage)CoreInternalCalls.Scene_GetTransitionStage();
    public static bool IsLoading => Stage != TransitionStage.Idle;
}
