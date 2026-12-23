plugins {
    alias(libs.plugins.android.application)
}
android {
    namespace = "com.example.kumoriremote"
    compileSdk { version = release(37) }
    defaultConfig {
        applicationId = "com.example.kumoriremote"
        minSdk = 31
        targetSdk = 37
        versionCode = 2
        versionName = "2.0"
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_11
        targetCompatibility = JavaVersion.VERSION_11
    }
    buildFeatures { buildConfig = true }
}
dependencies {
    testImplementation(libs.junit)
    androidTestImplementation(libs.androidx.junit)
    androidTestImplementation(libs.test.runner)
}



