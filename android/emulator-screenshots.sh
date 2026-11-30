#!/bin/bash
# Installs the APK in the running emulator and takes screenshots at tablet and phone sizes.
# The screenshots (small, as base64) and the app's log lines are also printed into the job log.
APK="$1"; OUT="$2"
mkdir -p "$OUT"
adb install -r -g "$APK" || exit 0
shot() {   # name width height density
  adb shell wm size "$2x$3"; adb shell wm density "$4"
  adb shell am force-stop com.rezalica.sampler
  adb logcat -c
  adb shell am start -n com.rezalica.sampler/com.rmsl.juce.JuceActivity
  sleep 50
  adb exec-out screencap -p > "$OUT/$1.png"
  adb logcat -d > "$OUT/$1-log.txt"
  echo "=== $1: app log ==="
  adb shell dumpsys window | grep -E "mCurrentFocus|mFocusedApp" | head -3
  echo "--- pid: $(adb shell pidof com.rezalica.sampler)"
  echo "--- crash buffer:"
  adb logcat -b crash -d | tail -120
  echo "--- JUCE lines:"
  grep -E " JUCE|Rezalica:" "$OUT/$1-log.txt" | tail -60
  echo "--- app lines:"
  grep -v "Access denied" "$OUT/$1-log.txt" | grep -i -E "rezalica|juce|libjuce_jni|F DEBUG|E AndroidRuntime" | tail -120
  if command -v convert > /dev/null; then convert "$OUT/$1.png" -resize 1000x1000 -quality 80 "$OUT/$1-small.jpg"; else cp "$OUT/$1.png" "$OUT/$1-small.jpg"; fi
  echo "=== $1: screenshot base64 begin ==="
  base64 -w 0 "$OUT/$1-small.jpg"; echo
  echo "=== $1: screenshot base64 end ==="
}
shot tablet-8.7in 1340 800 213
shot phone 2400 1080 420
adb shell wm size reset; adb shell wm density reset
ls -la "$OUT"
