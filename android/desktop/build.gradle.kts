import org.jetbrains.compose.desktop.application.dsl.TargetFormat

plugins {
    id("org.jetbrains.kotlin.jvm")
    id("org.jetbrains.kotlin.plugin.compose")
    id("org.jetbrains.compose")
}

// The phone's wallet model, compiled in place (no copy): the same commands and JSON over the same bridge.
// shortcut: compiles four files out of :app; move them into a :shared module when a second file is needed.
val phone = "../app/src/main/java/org/rupaya/wallet"
sourceSets {
    main {
        kotlin.srcDir(phone).include("org/rupaya/wallet/desktop/**", "Wallet.kt", "Amount.kt", "Bridge.kt", "Rupx.kt", "SpendRequest.kt", "PairingCode.kt", "ui/Art.kt")
        resources.srcDir("../app/src/main/res/font") // the brand fonts, shared with the phone
    }
}

dependencies {
    implementation(compose.desktop.currentOs)
    implementation(compose.material3)
    implementation("org.json:json:20240303") // Android ships org.json; the desktop JVM does not
    testImplementation("junit:junit:4.13.2") // as :app, already cached
}

kotlin { jvmToolchain(17) }

// librupx (src/rupx-mobile, -DRUPX_DESKTOP_JNI=ON) and the libqrencode it links, built by desktop-demo.sh
// (or the release workflow) into build-desktop/. -Prupx.build=DIR names another CMake build folder.
val nativeBuild = file((findProperty("rupx.build") as String?) ?: rootDir.resolve("../build-desktop").path)
val nativeDir = nativeBuild.resolve("src/rupx-mobile").canonicalPath

val appVersion = "0.2.0" // with CMakeLists.txt and android/app

// The two native libraries go into the app's resources folder, where Rupx.kt loads them from.
val nativeResources = tasks.register<Sync>("nativeResources") {
    from(nativeBuild) {
        include("src/rupx-mobile/librupx.dylib", "src/rupx-mobile/librupx.so", "src/rupx-mobile/rupx.dll")
        include("vendor/qrencode/libqrencode.4.dylib", "vendor/qrencode/libqrencode.so.4", "vendor/qrencode/libqrencode.dll")
        eachFile { path = name }
    }
    includeEmptyDirs = false
    into(layout.buildDirectory.dir("native/common"))
    doLast {
        val names = destinationDir.list().orEmpty()
        check(names.any { "rupx" in it } && names.any { "qrencode" in it }) {
            "librupx or libqrencode missing in $nativeBuild: build it with -DRUPX_DESKTOP_JNI=ON (android/desktop-demo.sh)"
        }
    }
}
tasks.matching { it.name == "prepareAppResources" }.configureEach { dependsOn(nativeResources) }

compose.desktop {
    application {
        mainClass = "org.rupaya.wallet.desktop.MainKt"
        jvmArgs += "-Drupx.version=$appVersion"
        nativeDistributions {
            targetFormats(TargetFormat.Dmg, TargetFormat.Deb, TargetFormat.Msi)
            packageName = "Rupaya"
            packageVersion = appVersion
            description = "Rupaya desktop wallet"
            vendor = "Rupaya"
            appResourcesRootDir.set(layout.buildDirectory.dir("native"))
            // jpackage refuses a macOS version whose first number is 0, so the app bundle says 1.x.y for 0.x.y.
            // Only the bundle's own version field: the file name and the app itself say 0.x.y.
            macOS {
                bundleID = "org.rupaya.wallet.desktop"
                packageVersion = "1." + appVersion.substringAfter('.')
                dmgPackageVersion = packageVersion
            }
            windows {
                menu = true
                shortcut = true
                upgradeUuid = "954dc479-af14-4893-8ac6-8bc6617bf32f" // fixed forever: lets a newer MSI replace an older one
            }
            linux { shortcut = true }
        }
    }
}

tasks.test { systemProperty("java.library.path", nativeDir) }

// Offscreen screenshots of the real app (Shots.kt): the run's evidence and the README pictures.
tasks.register<JavaExec>("shots") {
    mainClass = "org.rupaya.wallet.desktop.ShotsKt"
    classpath = sourceSets["main"].runtimeClasspath
    jvmArgs("-Djava.library.path=$nativeDir", "-Djava.awt.headless=true")
}
