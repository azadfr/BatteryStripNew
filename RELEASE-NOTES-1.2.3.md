# 1.2.3 Background (Android)
Based on 1.2.2 Debug. Windows and wire protocol unchanged.
- Declare connectedDevice and mediaPlayback foreground service types and permissions; start from visible activity as before.
- Request transient audio focus, release on completion/failure, hold player wake lock, timeout after 30 seconds and retain existing retry logic.
- Keep service when task is removed (subject to OS policy). Log screen, idle, wake lock, battery exemption and audio focus status.
- Start sync before leaving the app. On HyperOS allow unrestricted battery usage and background autostart; do not force stop. Doze or vendor process termination can still prevent timely monitoring. Debug logs are in-memory only.
- Test with a threshold below current battery, then let battery cross it while Home screen is visible and separately while locked. Verify self and remote alerts, notification, playback completion, retry and explicit stop. No full Android SDK build or device test performed in this environment.
