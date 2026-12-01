// Copyright (c) 2026 Evangelion Manuhutu
package com.ignite.runtime;

import android.os.Bundle;
import android.system.Os;
import org.libsdl.app.SDLActivity;

public class MainActivity extends SDLActivity {
    private boolean mFmodInitialized = false;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        // Expose nativeLibraryDir & CoreCLR Android flags before SDL_main runs
        try {
            Os.setenv("IGNITE_NATIVE_LIB_DIR", getApplicationInfo().nativeLibraryDir, true);
            Os.setenv("DOTNET_EnableWriteXorExecute", "0", true);
            Os.setenv("DOTNET_SYSTEM_GLOBALIZATION_INVARIANT", "1", true);
        } catch (Throwable ignored) {
        }

        super.onCreate(savedInstanceState);

        try {
            Class<?> fmodClass = Class.forName("org.fmod.FMOD");
            fmodClass.getMethod("init", android.content.Context.class).invoke(null, this);
            mFmodInitialized = true;
        } catch (Throwable ignored) {
            // FMOD Java bridge optional if fmod.jar is not bundled
        }
    }

    @Override
    protected void onDestroy() {
        if (mFmodInitialized) {
            try {
                Class<?> fmodClass = Class.forName("org.fmod.FMOD");
                fmodClass.getMethod("close").invoke(null);
            } catch (Throwable ignored) {
            }
            mFmodInitialized = false;
        }
        super.onDestroy();
    }

    @Override
    protected String[] getLibraries() {
        return new String[] {
            "SDL3",
            "fmod",
            "ignite_runtime"
        };
    }
}
