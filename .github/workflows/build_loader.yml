name: Build BlackBox Frida Loader (Non-Root)

on:
  workflow_dispatch:
  push:
    branches: [ main, master ]

jobs:
  build:
    runs-on: ubuntu-latest
    steps:
      - name: Checkout repo
        uses: actions/checkout@v4

      - name: Set up JDK 21
        uses: actions/setup-java@v4
        with:
          distribution: 'temurin'
          java-version: '21'
          cache: 'gradle'

      - name: Accept Android SDK licenses
        run: yes | $ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager --licenses || true

      - name: Download Frida Gadget (ARM64)
        run: |
          mkdir -p app/src/main/jniLibs/arm64-v8a
          curl -L "https://github.com/frida/frida/releases/download/16.7.19/frida-gadget-16.7.19-android-arm64.so.xz" -o gadget.so.xz
          unxz -f gadget.so.xz
          mv gadget.so app/src/main/jniLibs/arm64-v8a/libloader_rt.so
          printf '{\n  "interaction": {\n    "type": "script",\n    "path": "/data/user/0/top.niunaijun.blackbox/files/active_loader.js",\n    "on_change": "reload"\n  }\n}\n' > app/src/main/jniLibs/arm64-v8a/libloader_rt.config.so

      - name: Download microG APKs (GmsCore, GsfProxy, FakeStore)
        run: |
          mkdir -p app/src/main/assets/microg
          curl -fL "https://github.com/microg/GmsCore/releases/download/v0.3.18.252432/com.google.android.gms-252432036.apk" -o app/src/main/assets/microg/GmsCore.apk
          curl -fL "https://github.com/microg/GmsCore/releases/download/v0.3.18.252432/com.android.vending-84022636.apk" -o app/src/main/assets/microg/FakeStore.apk
          curl -fL "https://github.com/microg/GsfProxy/releases/download/v0.1.0/GsfProxy.apk" -o app/src/main/assets/microg/GsfProxy.apk

      - name: Grant gradlew execute permission
        run: chmod +x ./gradlew

      - name: Build Debug APK
        run: ./gradlew :app:assembleDebug --no-daemon

      - name: Upload APK Artifact
        uses: actions/upload-artifact@v4
        with:
          name: BlackBox-Frida-Loader-APK
          path: app/build/outputs/apk/debug/*.apk
