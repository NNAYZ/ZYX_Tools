plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

android {
    namespace = "com.itzzyann.zyxtools"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.itzzyann.zyxtools"
        minSdk = 26
        targetSdk = 35
        versionCode = 2
        versionName = "1.1.0"

        ndk {
            // Keep the common ABIs; split APKs keep size reasonable.
            abiFilters += listOf("x86", "x86_64", "armeabi-v7a", "arm64-v8a")
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            proguardFiles(
                getDefaultProguardFile("proguard-android-optimize.txt"),
                "proguard-rules.pro"
            )
        }
        debug {
            // debug-signed by default (fine for sideload / first CI build)
        }
    }

    splits {
        abi {
            isEnable = true
            reset()
            include("x86", "x86_64", "armeabi-v7a", "arm64-v8a")
            isUniversalApk = true
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    kotlinOptions {
        jvmTarget = "17"
    }

    packaging {
        jniLibs {
            // Required by youtubedl-android (bundled python/yt-dlp binaries).
            useLegacyPackaging = true
        }
    }
}

// Keep a single source of truth: reuse the repo-root /ui folder.
val syncUiAssets by tasks.registering(Copy::class) {
    from("${rootDir}/../ui")
    into("${projectDir}/src/main/assets/ui")
}

tasks.named("preBuild") {
    dependsOn(syncUiAssets)
}

dependencies {
    implementation("androidx.core:core-ktx:1.13.1")
    implementation("androidx.appcompat:appcompat:1.7.0")
    implementation("androidx.activity:activity-ktx:1.9.2")
    implementation("androidx.lifecycle:lifecycle-runtime-ktx:2.8.6")

    // yt-dlp + ffmpeg binaries for Android (prebuilt AARs).
    implementation("io.github.junkfood02.youtubedl-android:library:0.18.1")
    implementation("io.github.junkfood02.youtubedl-android:ffmpeg:0.18.1")
}

