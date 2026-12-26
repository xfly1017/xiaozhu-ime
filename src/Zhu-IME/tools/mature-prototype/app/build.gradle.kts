plugins { id("com.android.application") }
android {
    namespace = "co.heyin.focusime.prototype"
    compileSdk = 36
    defaultConfig {
        applicationId = "co.heyin.focusime.prototype"
        minSdk = 26
        targetSdk = 35
        versionCode = 2
        versionName = "0.2"
        ndk { abiFilters += "arm64-v8a" }
    }
    sourceSets["main"].assets.srcDir("../build/staged/assets")
    sourceSets["main"].jniLibs.srcDir("../build/staged/jniLibs")
    compileOptions { sourceCompatibility = JavaVersion.VERSION_11; targetCompatibility = JavaVersion.VERSION_11 }
    packaging { jniLibs { useLegacyPackaging = true } }
}
dependencies { testImplementation("junit:junit:4.13.2") }
