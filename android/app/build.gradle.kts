plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.plugin.compose")
}

android {
    namespace = "com.axaption.cloudax"
    compileSdk = 37

    defaultConfig {
        applicationId = "com.axaption.cloudax"
        minSdk = 29
        targetSdk = 36
        versionCode = 1
        versionName = "0.1.0"
    }

    buildTypes {
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            // Signed with the local debug key so it can be installed for testing.
            // Use a real upload key before publishing on Google Play.
            signingConfig = signingConfigs.getByName("debug")
        }
    }

    buildFeatures { compose = true }

    // The panel's files live in "_next/": keep folders that start with "_" (aapt skips them by default).
    androidResources {
        ignoreAssetsPatterns.clear()
        ignoreAssetsPatterns.addAll(listOf("!.svn", "!.git", "!.ds_store", "!*.scc", "!CVS", "!thumbs.db", "!picasa.ini", "!*~"))
    }

    // The web panel (web/out, built with `npm run build`) is served by the phone too, for Chrome on a Chromebox.
    sourceSets["main"].assets.srcDir(layout.buildDirectory.dir("generated/webpanel").get().asFile)

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}

dependencies {
    implementation("androidx.core:core-ktx:1.19.0")
    implementation("androidx.activity:activity-compose:1.13.0")
    implementation("androidx.compose.ui:ui:1.10.4")
    implementation("androidx.compose.foundation:foundation:1.10.4")
    implementation("androidx.compose.material3:material3:1.4.0")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.11.0")
    implementation("androidx.lifecycle:lifecycle-viewmodel-compose:2.11.0")
}

val copyWebPanel by tasks.registering(Copy::class) {
    from(rootProject.file("../web/out"))
    into(layout.buildDirectory.dir("generated/webpanel/web"))
}
tasks.named("preBuild") { dependsOn(copyWebPanel) }
