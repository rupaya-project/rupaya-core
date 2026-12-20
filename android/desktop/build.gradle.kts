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

// librupx (src/rupx-mobile, -DRUPX_DESKTOP_JNI=ON), built by desktop-demo.sh into build-desktop/.
val nativeDir = (findProperty("rupx.native") as String?) ?: rootDir.resolve("../build-desktop/src/rupx-mobile").canonicalPath

compose.desktop {
    application {
        mainClass = "org.rupaya.wallet.desktop.MainKt"
        jvmArgs += "-Djava.library.path=$nativeDir"
        nativeDistributions {
            targetFormats(TargetFormat.Dmg, TargetFormat.Deb, TargetFormat.Msi)
            packageName = "Rupaya"
            packageVersion = "1.0.0"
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
