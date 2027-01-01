pluginManagement {
    repositories {
        google()
        mavenCentral()
    }
    // The one of the app, if it says it in `gradle.properties`.
    val version = providers.gradleProperty("blinky.android.plugin").getOrElse("9.0.0")
    plugins { id("com.android.library") version version }
}

rootProject.name = "blinky-android"
