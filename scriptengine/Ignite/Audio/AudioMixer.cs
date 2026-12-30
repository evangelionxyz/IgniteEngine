// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core;

namespace Ignite;

public static class AudioMixer
{
    public static void SetBusVolume(string bus, float volume) => CoreInternalCalls.AudioMixer_SetBusVolume(bus, volume);
    public static float GetBusVolume(string bus) => CoreInternalCalls.AudioMixer_GetBusVolume(bus);
    public static void SetBusLowPass(string bus, float cutoffHz) => CoreInternalCalls.AudioMixer_SetBusLowPass(bus, cutoffHz);
    public static bool TransitionToSnapshot(string snapshotName, float blendDurationSeconds = 0.5f) => CoreInternalCalls.AudioMixer_TransitionToSnapshot(snapshotName, blendDurationSeconds);
    public static string ActiveSnapshot => CoreInternalCalls.AudioMixer_GetActiveSnapshot();
}
