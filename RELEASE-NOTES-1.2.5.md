# 1.2.5 BackgroundFix
- Move monitoring, alert decisions, delayed tests and player callbacks to a dedicated HandlerThread. Network I/O remains on its existing executor.
- Register battery receiver with worker handler; retain foreground service and wake locks. Refresh sticky battery reading after detected scheduling delay.
- Record monitor delayMs and test lateMs using elapsedRealtime. Preserve debug logs across process restarts with two rotating private files (approximately 512 KiB each).
- Add user-controlled system battery optimization settings entry. No automatic exemption, no exact alarm permission or AlarmManager fallback in this build. Whole-process freezing remains possible.
- Windows and protocol unchanged. Android versionCode 10206. APK build and device validation required.
