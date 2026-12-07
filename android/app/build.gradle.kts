import java.util.Properties

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

// Read-only game data from the repository's lib/, packaged as assets/lib; NarSil-Q's overlay (lib-silq/) as
// assets/lib-silq, copied over lib at install (GameLauncher.kt).
val narsilLib = rootProject.file("../lib")
val silqOverlay = rootProject.file("../lib-silq")
val generatedAssets = layout.buildDirectory.dir("generated/narsilAssets")
val syncGameData by tasks.registering(Sync::class) {
    from(narsilLib) {
        include("gamedata/**", "customize/**", "help/**", "screens/**", "tiles/list.txt", "tiles/microchasm/**", "tiles/iron-and-ash/**", "tiles/elven-manuscript/**", "tiles/painted-legend/**", "tiles/spirit-haunted/**")
        exclude("**/Makefile")
    }
    into(generatedAssets.map { it.dir("lib") })
}
val syncSilqData by tasks.registering(Sync::class) {
    from(silqOverlay) { include("gamedata/**", "tiles/**") }
    into(generatedAssets.map { it.dir("lib-silq") })
}

android {
    namespace = "org.narsil.android"
    compileSdk = 35
    ndkVersion = "26.1.10909125"

    defaultConfig {
        applicationId = "org.narsil.android"
        minSdk = 24
        targetSdk = 35
        versionCode = 5
        versionName = "0.5"
        ndk {
            abiFilters += listOf("arm64-v8a", "x86_64")
        }
    }

    /* Release signing from keystore.properties (not in git: storeFile, storePassword, keyAlias, keyPassword);
       without it a release build is signed with the debug key, so it still installs for testing. */
    val keystore = rootProject.file("keystore.properties").takeIf { it.isFile }
        ?.let { f -> Properties().apply { f.inputStream().use { load(it) } } }
    signingConfigs {
        if (keystore != null) create("release") {
            storeFile = rootProject.file(keystore.getProperty("storeFile"))
            storePassword = keystore.getProperty("storePassword")
            keyAlias = keystore.getProperty("keyAlias")
            keyPassword = keystore.getProperty("keyPassword")
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            signingConfig = signingConfigs.findByName("release") ?: signingConfigs.getByName("debug")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    kotlinOptions {
        jvmTarget = "17"
    }

    buildFeatures {
        compose = true
    }

    composeOptions {
        kotlinCompilerExtensionVersion = "1.5.4"
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }

    sourceSets {
        getByName("main") {
            assets.srcDir(generatedAssets)
        }
    }
}

// Drift guard: narsil_bridge.h and NarSilNative.kt carry the same constants, written by hand.
val checkBridgeConstants by tasks.registering(Exec::class) {
    commandLine("python3", rootProject.file("check-bridge-constants.py").path)
    inputs.files(rootProject.file("../bridge/narsil_bridge.h"), file("src/main/kotlin/org/narsil/android/NarSilNative.kt"))
    outputs.upToDateWhen { false }
}
tasks.named("preBuild") { dependsOn(syncGameData, syncSilqData, checkBridgeConstants) }

dependencies {
    val composeBom = platform("androidx.compose:compose-bom:2023.10.01")
    testImplementation("junit:junit:4.13.2")
    implementation(composeBom)
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.foundation:foundation")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.activity:activity-compose:1.8.2")
    implementation("androidx.core:core-ktx:1.12.0")
    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-android:1.7.3")
}
