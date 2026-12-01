plugins {
    id("com.android.application")
}

android {
    namespace = "@APPLICATION_ID@"
    compileSdk = @COMPILE_SDK@
@NDK_VERSION_LINE@
    defaultConfig {
        applicationId = "@APPLICATION_ID@"
        minSdk = @MIN_SDK@
        targetSdk = @TARGET_SDK@
        versionCode = @VERSION_CODE@
        versionName = "@VERSION_NAME@"

        ndk {
            abiFilters += listOf(@ABI_FILTERS@)
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            signingConfig = signingConfigs.getByName("debug")
        }
        debug {
            isDebuggable = true
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    sourceSets {
        getByName("main") {
            java.srcDirs("src/main/java", "@SDL3_JAVA_DIR@")
            jniLibs.srcDirs("src/main/jniLibs")
            assets.srcDirs("src/main/assets")
        }
    }

    packaging {
        jniLibs {
            useLegacyPackaging = true
        }
    }

    androidResources {
        noCompress += listOf("ignpak")
    }
}

dependencies {
    val fmodJar = file("@FMOD_JAR_PATH@")
    if (fmodJar.exists()) {
        implementation(files(fmodJar))
    }
}
