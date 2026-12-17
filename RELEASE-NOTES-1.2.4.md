# 1.2.4 diagnostic candidate
- 20-second service-owned test resets only self completed alert state and reads actual battery; requires debug and running service, and Activity paused at deadline. No fake battery.
- Log explicit decision, Activity visibility, heartbeat and player error codes. Deduplicate unchanged checks, retain 2000 memory lines.
- Preserve normal one-alert-per-band behavior and wire protocol.
- Android full build and device tests not performed. Doze or OEM process termination can delay or prevent test.
