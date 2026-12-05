# GT-N8020 changelog

## LineageOS 23.2 · 2026-12-05

- Include the compact Ex4 splash, MediaCodec input-dequeue reply fix, ext4 repair retry, and ARM VFP hotplug fix.
- Build `1796464948` passed TWRP installation over the existing LOS23.2 build, full Enforcing boot, Wi-Fi internet validation, and installed splash verification. The existing PARAM marker retained the previous active splash.
- The modem reached Ready and reported baseband `N8020XXUDNJ1`. The test ran without SIM, so LTE registration, mobile data, calls, and SMS remain untested on this build.

[ROM and SHA-256 checksum](https://github.com/html6405/android_device_samsung_n8020/releases/tag/lineage-23.2-20261205)

## LineageOS 23.2 · local test build 1795730125

- Use the shared N80xx vendor service for the dock keyboard. The external keyboard was recognized under SELinux Enforcing and the user confirmed it worked.
- Point the Updater's Report issues action to the GT-N8020 GitHub issue tracker. The user verified the link on the device.
- The SIM and LTE registered automatically after an initial delay. HTTPS over LTE passed over IPv4 and IPv6. Bluetooth call quality was unchanged in the user's test.

## LineageOS 23.2 · 2026-11-26

- Bring up MDM9x15 and the Samsung RIL under SELinux Enforcing, with compatible EFS staging, legacy radio HAL, IPv6 procfs formatting and scoped alarm/audio policy.
- Restore automatic LTE data setup with the device-encrypted APN paths and IPv4/IPv6 RMNET routing. Build 1795726442 reported baseband N8020XXUDNJ1 and SIM LOADED. With Wi-Fi off, IPv4 and IPv6 HTTPS passed after boot and after cycling mobile data. The first IPv6 request immediately after the toggle needed a retry.
- Restore recognition of the ARM32 KernelSU manager by aligning the legacy FIPS configuration with the rest of N80xx.
- Enable double-tap to wake and enlarge the default DeskClock widget to 4×2 on the N80xx 6×5 home screen. The launcher overlay is active. Fresh setup sizing still needs a visual check.
- Calls and SMS were tested on the preceding build. Standard call audio was clear. Bluetooth calls use CVSD at 8 kHz. A crackle when switching to Bluetooth during a call remains open.
- On the published build, the user also confirmed photo capture, video recording and S-Pen input.
