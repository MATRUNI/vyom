#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export ANDROID_HOME="${ANDROID_HOME:-$HOME/Android/Sdk}"
export JAVA_HOME="${JAVA_HOME:-$HOME/Android/jdk-21}"
GRADLE_BIN="${GRADLE_BIN:-$HOME/Downloads/gradle-8.11.1-all/gradle-8.11.1/bin/gradle}"
ADB_BIN="${ADB_BIN:-adb}"

export PATH="$JAVA_HOME/bin:$ANDROID_HOME/platform-tools:$(dirname "$GRADLE_BIN"):$PATH"

APK_DEBUG="$ROOT_DIR/src/platform/android/app/build/outputs/apk/debug/app-debug.apk"
APK_RELEASE="$ROOT_DIR/src/platform/android/app/build/outputs/apk/release/app-release.apk"
PKG="com.vyom.app"
ACTIVITY=".VyomActivity"

cd "$ROOT_DIR"

echo "==> Building frontend..."
npm --prefix frontend run build

case "${1:-}" in
    release)
        echo "==> Building compact release APK (arm64-v8a, R8, stripped C11)..."
        "$GRADLE_BIN" -p src/platform/android assembleRelease -Pcompact
        echo "==> Release APK ready: $APK_RELEASE ($(du -h "$APK_RELEASE" | cut -f1))"
        ;;
    release-run)
        echo "==> Building compact release APK (arm64-v8a, R8, stripped C11)..."
        "$GRADLE_BIN" -p src/platform/android assembleRelease -Pcompact
        echo "==> Release APK ready: $APK_RELEASE ($(du -h "$APK_RELEASE" | cut -f1))"
        echo "==> Installing and launching release APK on device..."
        "$ADB_BIN" install -r "$APK_RELEASE"
        "$ADB_BIN" shell am start -n "$PKG/$ACTIVITY"
        ;;
    install)
        "$GRADLE_BIN" -p src/platform/android assembleDebug
        echo "==> Debug APK ready: $APK_DEBUG ($(du -h "$APK_DEBUG" | cut -f1))"
        echo "==> Installing on device..."
        "$ADB_BIN" install -r "$APK_DEBUG"
        ;;
    run)
        "$GRADLE_BIN" -p src/platform/android assembleDebug
        echo "==> Debug APK ready: $APK_DEBUG ($(du -h "$APK_DEBUG" | cut -f1))"
        echo "==> Installing and launching on device..."
        "$ADB_BIN" install -r "$APK_DEBUG"
        "$ADB_BIN" shell am start -n "$PKG/$ACTIVITY"
        ;;
    "")
        "$GRADLE_BIN" -p src/platform/android assembleDebug
        echo "==> Debug APK ready: $APK_DEBUG ($(du -h "$APK_DEBUG" | cut -f1))"
        echo "Tip: run '$0 run' (debug) or '$0 release' / '$0 release-run' (compact release)."
        ;;
    *)
        echo "Usage: $0 [install|run|release|release-run]"
        exit 1
        ;;
esac
