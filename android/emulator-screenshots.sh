#!/bin/bash
# Installs the APK in the running emulator and takes screenshots at tablet and phone sizes.
APK="$1"; OUT="$2"
mkdir -p "$OUT"
adb install -r -g "$APK" || exit 0
shot() {   # name width height density
  adb shell wm size "$2x$3"; adb shell wm density "$4"
  adb shell am force-stop com.rezalica.sampler
  adb shell am start -n com.rezalica.sampler/com.rmsl.juce.JuceActivity
  sleep 25
  adb exec-out screencap -p > "$OUT/$1.png"
  adb logcat -d -t 400 > "$OUT/$1-log.txt"
}
shot tablet-8.7in 1340 800 213
shot phone 2400 1080 420
adb shell wm size reset; adb shell wm density reset
ls -la "$OUT"
