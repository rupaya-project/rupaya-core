pluginManagement {
    repositories {
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}
dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        google()
        mavenCentral()
    }
}
rootProject.name = "rupaya-wallet"
// -PdesktopOnly: the release workflow builds the desktop wallet on machines without the Android SDK.
if (!providers.gradleProperty("desktopOnly").isPresent) include(":app")
// The desktop wallet (Mac, Linux, Windows): docs/desktop-wallet.md
include(":desktop")
