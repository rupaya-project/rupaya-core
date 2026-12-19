import java.io.File
import java.util.Properties

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}

// The C core needs the Android NDK. Without it (-PnoNative) the Kotlin code and its unit tests
// still build; the app then cannot run, because librupx.so is missing.
val withNative = !project.hasProperty("noNative")

android {
    namespace = "org.rupaya.wallet"
    compileSdk = 35
    ndkVersion = "27.2.12479018"
    buildToolsVersion = "37.0.0" // already installed; AGP accepts a newer one

    defaultConfig {
        applicationId = "org.rupaya.wallet"
        minSdk = 26 // Android 8: the weakest phones the design targets
        targetSdk = 35
        versionCode = 1
        versionName = "0.1.0"
        if (withNative) {
            externalNativeBuild {
                cmake {
                    // The root CMake builds the C core; nothing is copied (design section 4).
                    targets("rupx")
                    arguments("-DANDROID_STL=c++_static", "-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON")
                }
            }
        }
        ndk { abiFilters += listOf("arm64-v8a", "x86_64") }
    }

    if (withNative) {
        externalNativeBuild {
            cmake { path = file("../../CMakeLists.txt") }
        }
    }

    // The direct-download APK is signed with the owner's key, kept outside the repo
    // (~/.rupaya-release/keystore.properties). Without that file release builds stay unsigned,
    // as F-Droid wants: it signs with its own key.
    val signing = File(System.getProperty("user.home"), ".rupaya-release/keystore.properties")
    if (signing.isFile) {
        val p = Properties().apply { signing.inputStream().use { load(it) } }
        signingConfigs {
            create("release") {
                storeFile = file(p.getProperty("storeFile"))
                storePassword = p.getProperty("storePassword")
                keyAlias = p.getProperty("keyAlias")
                keyPassword = p.getProperty("keyPassword")
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            if (signing.isFile) signingConfig = signingConfigs.getByName("release")
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    buildFeatures { compose = true }
    packaging { jniLibs { useLegacyPackaging = false } }
}

kotlin { compilerOptions { jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17) } }

dependencies {
    val bom = platform("androidx.compose:compose-bom:2025.06.01")
    implementation(bom)
    implementation("androidx.activity:activity-compose:1.10.1")
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.ui:ui-tooling-preview")
    debugImplementation("androidx.compose.ui:ui-tooling")
    testImplementation("junit:junit:4.13.2")
    testImplementation("org.json:json:20240303") // org.json is in Android, not in the JVM unit tests
}
