# GT-N8020 changelog

## LineageOS 23.2 · 2026-11-26

- Bring up MDM9x15 and the Samsung RIL under SELinux Enforcing, with compatible EFS staging, legacy radio HAL, IPv6 procfs formatting and scoped alarm/audio policy.
- Restore automatic LTE data setup with the device-encrypted APN paths and IPv4/IPv6 RMNET routing. Build 1795726442 reported baseband N8020XXUDNJ1 and SIM LOADED. With Wi-Fi off, IPv4 and IPv6 HTTPS passed after boot and after cycling mobile data. The first IPv6 request immediately after the toggle needed a retry.
- Restore recognition of the ARM32 KernelSU manager by aligning the legacy FIPS configuration with the rest of N80xx.
- Enable double-tap to wake and enlarge the default DeskClock widget to 4×2 on the N80xx 6×5 home screen. The launcher overlay is active. Fresh setup sizing still needs a visual check.
- Calls and SMS were tested on the preceding build. Standard call audio was clear. Bluetooth calls use CVSD at 8 kHz. A crackle when switching to Bluetooth during a call remains open.
