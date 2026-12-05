> [!NOTE]
> **Transparency Notice — Vibecoded Project:**  
> This Android port of **SickoMenu** was fully **vibecoded** (built with AI-assisted coding and rapid iteration). While everything is actively tested on real Android devices and bugs are fixed as they come up, some parts of the Android backend/UI code may be experimental, unconventional, or have occasional quirks. If you run into any crashes or issues, please report them on our [Discord](https://discord.gg/QkpCY3nY8N) or open an issue/MR on GitLab!

<p align="center">
   <img src="SickoBanner.jpg">
</p>

<h1 align="center">👺 SickoMenu Android</h1>

<p align="center">
  <img src="https://img.shields.io/badge/Version-v1.0.1-brightgreen?style=flat-square" alt="Version">
  <img src="https://img.shields.io/badge/Platform-Android%20(arm64--v8a)-3DDC84?style=flat-square" alt="Android">
  <a href="https://discord.gg/QkpCY3nY8N"><img src="https://img.shields.io/badge/Discord-Join%20Server-5865F2?style=flat-square&logoColor=white&color=mediumslateblue" alt="Discord"></a>
</p>

Android port of **SickoMenu** for Among Us, maintained by **sxzwx**!
A powerful utility for Among Us designed to enrich your game experience with custom features, touch controls, floating HUD buttons, pinch-to-zoom, and more.

**Intended for educational and experimental use only.**
---

## 📋 Table of Contents
- [⚠️ Disclaimer](#%EF%B8%8F-disclaimer)
- [⁉️ Frequently Asked Questions](#%EF%B8%8F-frequently-asked-questions)
- [🛑 Ethical Use Protocol](#-ethical-use-protocol)
- [⚙️ Features](#%EF%B8%8F-features)
- [👌 Supported Versions](#-supported-versions)
- [⬇️ Download & Install](#%EF%B8%8F-download--install)
- [📱 Touch Controls & HUD Buttons](#-touch-controls--hud-buttons)
- [⚒️ Building / Compilation](#%EF%B8%8F-building--compilation)
- [💁 Contributing](#-contributing)
- [✨ Inspiration](#-inspiration)
- [🙏 Special Thanks](#-special-thanks)

## ⚠️ Disclaimer
The original **SickoMenu** is created and maintained by **g0aty**, with contributions from other developers. This **Android port** is maintained by **sxzwx**.  
It is intended **solely for educational and non-commercial research purposes**, such as exploring game mechanics and studying anti-cheat systems.

This project is **not affiliated with, endorsed, or supported by Innersloth LLC** in any capacity.

By downloading, installing, or using this software, you acknowledge and agree that:

- You are solely responsible for how you use it.
- You will not use it to violate Innersloth’s [Terms of Service](https://www.innersloth.com/terms-of-use-for-the-games/) or disrupt public gameplay.
- The developers, including **g0aty**, **sxzwx**, and all contributors, **assume no responsibility or liability** for:
  - Any direct or indirect consequences of misuse,
  - Violations of third-party rules or terms,
  - Game bans, data loss, or damage caused by use of this utility.

---

**Legal Notice:**
Portions of the game referenced or interacted with may be intellectual property of Innersloth LLC. © Innersloth LLC.  
This project is designed to comply with their [Modding Policy](https://www.innersloth.com/among-us-mod-policy/) for private and non-malicious experimentation.

> ⚠️ Use responsibly. This software is provided "as is", **without any warranties** or guarantees of safety, support, or fitness for purpose.

---

## ⁉️ Frequently Asked Questions
Click [here](FAQ.md) to read the list of FAQs!

## 🛑 Ethical Use Protocol
**By using SickoMenu Android, you agree to:**
1. **Use exclusively in private lobbies** with consenting players.
2. **Never exploit features in public matches** or to harass others.
3. **Respect Innersloth's Terms of Service** and the integrity of the game.
4. **Immediately disable the mod** (using the **Panic Mode** HUD button or menu toggle) if joining public lobbies accidentally.

> 🚫 Misuse may result in punitive actions on your Among Us account, including permanent bans. **We do not condone cheating.**  
> Report unethical usage in our [Discord](https://discord.gg/QkpCY3nY8N).

---

## ⚙️ Features
Includes the full SickoMenu feature set plus Android-specific additions:
- **Floating Mod Logo** (draggable, customizable size, opacity & lock)
- **18 Floating HUD Buttons** (NoClip, Zoom, Freecam, Radar, Console, Replay, Tasks, Fix Sabotage, Panic Mode, etc.)
- **Pinch-to-Zoom**, **Double-Tap to Teleport**, **Joystick Freecam & Control Pet**, and **Long-Press Multi-Select**
- **Radar & ESP** (thread-safe, touch-interactive Radar for teleporting & closing doors)
- **Menu DPI (Sharpness)** & **Game Resolution Scaling** (up to **4K** while keeping menu size constant)
- **Auto Protect Everyone** (Host), **Attempt to Ban Killer** (Self), **Config Import/Export** via clipboard
- NoClip, Ghost Visibility, Confuser, Reveal Roles, Custom Names, SickoChat (`/sc [message]`), and more!

**Full Feature List:** [FEATURES.md](FEATURES.md)

## 👌 Supported Versions
- ✅ **Android 8.0 – Android 16** (`arm64-v8a`, including Android 15/16 **16 KB page-size** devices)
- ❌ 32-bit Android (`armeabi-v7a`) (Not Supported)
- ❌ iOS / iPadOS / Switch / Xbox / PlayStation (Not Supported)
- ℹ️ For **Windows / Linux / macOS**, use the original [SickoMenu by g0aty](https://github.com/g0aty/SickoMenu).

## ⬇️ Download & Install
### For Android (No Root Required)

1. **Download the APK**: Get the latest `SickoMenu-AmongUs-AIO.apk` from the [GitLab Releases](https://gitlab.com/rdaironyt/sickomenuandroid/-/releases) page or our [Discord server](https://discord.gg/QkpCY3nY8N).
2. **Uninstall the Play Store version**: If you already have the official Among Us installed, uninstall it first (Android does not allow installing a re-signed APK over the Play Store version).
3. **Allow unknown sources**: When tapping the downloaded `.apk`, allow your browser or file manager to **Install unknown apps** if prompted.
4. **Install `SickoMenu-AmongUs-AIO.apk`** and open **Among Us**.
5. **Sign in to unlock the menu**:
   - On first launch, the **Settings → Account** tab will open automatically.
   - Paste your **Itch.io token** into the `Token` box (masked as `*****`) and tap **Save Token & Restart Game**.
   - The game will restart and automatically sign you into your account with full online play and Free Chat.
6. **Using the Menu**:
   - Tap the **floating SickoMenu circle** to open or hide the menu (drag it anywhere on screen; customize its size, opacity, or lock its position in **Settings → Customization → GUI**).
   - Enable quick-access circular buttons in **Settings → HUD Buttons**.
   - Use **2-finger pinch** to zoom, **double-tap** to teleport, and **long-press** in the **Players** tab to multi-select players.

#### Optional: Install via ADB (from PC)
```bash
adb install -r SickoMenu-AmongUs-AIO.apk
```
---
## 📱 Touch Controls & HUD Buttons

| Action | Touch Control |
|--------|---------------|
| Open / Hide Menu | Tap the **floating SickoMenu circle** (drag to move) |
| Zoom In / Out | **2-finger pinch** on screen (when Zoom is enabled) |
| Teleport | **Double-tap** on the map (works while holding joystick) |
| Freecam / Control Pet | Move using the **in-game joystick** |
| Multi-Select Players | Tap to select; **long-press (~0.35s)** to add/remove players |
| Radar Teleport / Doors | Tap directly on the **Radar** map |
| Quick Actions (NoClip, Radar, Panic, etc.) | Enable circular shortcuts under **Settings → HUD Buttons** |

## ⚒️ Building / Compilation
### Prerequisites (Android `arm64-v8a`)
- **Android NDK** (r27+ / r29 recommended, with 16 KB page alignment support)
- **Android SDK Build-Tools** (35+ / 36.1.0 for `zipalign -P 16` and `apksigner`)
- **CMake** (3.22+) and **Ninja**
- **Java (JDK 17+)** (for `apksigner` / `apktool`)

### 1. Build `libSickoMenu.so`
Using the included PowerShell script on Windows:
```powershell
.\build_android.ps1
```
Or manually with CMake + Ninja:
```bash
cmake -S . -B build-android/arm64-v8a -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-26 \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-android/arm64-v8a --parallel
```
The compiled library will be at `build-android/arm64-v8a/libSickoMenu.so` (linked with `-Wl,-z,max-page-size=16384` for Android 15/16 compatibility).

### 2. Strip, Package, Align (16 KB) & Sign
1. Strip debug symbols:
   ```bash
   llvm-strip build-android/arm64-v8a/libSickoMenu.so
   ```
2. Add `libSickoMenu.so` **uncompressed (`STORED`)** into `lib/arm64-v8a/libSickoMenu.so` inside the Among Us APK (with `System.loadLibrary("SickoMenu")` and `SickoBridge` hooked in smali — see [ANDROID.md](ANDROID.md) for details).
3. Align the APK for **16 KB page-size** devices (Android 15/16):
   ```bash
   zipalign -P 16 -f 4 unsigned.apk aligned.apk
   ```
4. Sign with APK Signature Scheme v2/v3:
   ```bash
   apksigner sign --ks your-keystore.jks --out SickoMenu-AmongUs-AIO.apk aligned.apk
   ```

## 💁 Contributing

Contributions are welcome and appreciated!

1. Fork the repository on [GitLab](https://gitlab.com/rdaironyt/sickomenuandroid/-/forks/new)
2. Create your feature branch:  
   `git checkout -b feature/your-feature-name`
3. Commit your changes:  
   `git commit -am 'Add some feature'`
4. Push to the branch:  
   `git push origin feature/your-feature-name`
5. Open a **Merge Request**

> [!TIP]
> - Keep your changes focused and well-described  
> - Documentation and README improvements are welcome as long as they have effort put in to them
> - For larger features or big changes, consider discussing them in our [Discord](https://discord.gg/QkpCY3nY8N) first

## ✨ Inspiration
Inspiration from/credit to other mods has been mentioned in the source code. If you think we haven't given you credit for a feature, open an issue for it!

## 🙏 Special Thanks
* **[g0aty](https://github.com/g0aty)** for creating the original [SickoMenu](https://github.com/g0aty/SickoMenu)
* The [BitCrackers](https://github.com/BitCrackers) team for creating [AmongUsMenu](https://github.com/BitCrackers/AmongUsMenu)
* [KulaGGin](https://github.com/KulaGGin) (Helped with some ImGui code for replay system)
* [tomsa000](https://github.com/tomsa000) (Helped with fixing memory leaks and smart pointers)
* [cddjr](https://github.com/cddjr) (Helped in updating to the Fungle map, saved a lot of my time)
* Everyone else who contributed to the code and I couldn't list here. Thank you!
