plugins {
    id("com.android.application") version "8.9.3"
    id("org.jetbrains.kotlin.android") version "2.2.20"
    id("org.jetbrains.kotlin.plugin.compose") version "2.2.20"
}

val editorDir = layout.buildDirectory.dir("generated/editor")

android {
    namespace = "com.zhoucut.app"
    compileSdk = 36
    ndkVersion = "27.0.12077973"

    defaultConfig {
        applicationId = "com.zhoucut.app"
        minSdk = 24
        targetSdk = 36
        versionCode = 1
        versionName = "0.1"
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
        ndk { abiFilters += listOf("arm64-v8a", "x86_64") }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    buildFeatures { compose = true }
    if (providers.gradleProperty("m0Media").isPresent) {
        sourceSets["androidTest"].assets.srcDir(layout.buildDirectory.dir("m0-fixture"))
        defaultConfig.testInstrumentationRunnerArguments["m0Media"] = "true"
    }
    sourceSets["main"].apply {
        java.srcDir(editorDir.map { it.dir("kotlin") })
        jniLibs.srcDir(editorDir.map { it.dir("jniLibs") })
    }
}

val buildEditor by tasks.registering(Exec::class) {
    val ndk = androidComponents.sdkComponents.ndkDirectory
    workingDir(rootDir)
    commandLine("bash", "build-editor.sh", ndk.get().asFile, editorDir.get().asFile)
}
tasks.named("preBuild") { dependsOn(buildEditor) }

dependencies {
    implementation("androidx.activity:activity-compose:1.11.0")
    implementation("androidx.compose.material3:material3:1.4.0")
    implementation("net.java.dev.jna:jna:5.17.0@aar")
    androidTestImplementation("androidx.test:runner:1.6.2")
    androidTestImplementation("androidx.test.ext:junit:1.2.1")
}
