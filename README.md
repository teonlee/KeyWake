<p align="center">
  <img src="assets/logo.png" alt="KeyWake logo" width="160">
</p>

<h1 align="center">KeyWake</h1>

<p align="center">
  <b>Unlock a FileVault Mac from your phone.</b><br>
  An ESP32-S3 that plugs into your Mac as a real USB keyboard and types your password when you trigger it from Telegram, or from Bemfa (WeChat / Siri) in mainland China.
</p>

<p align="center">
  <a href="https://teonlee.github.io/KeyWake/"><b>One-click browser installer</b></a> ·
  <a href="README.zh-CN.md">中文说明</a> ·
  <a href="#setup">Setup</a> ·
  <a href="#security">Security</a>
</p>

<p align="center">
  <img alt="License: Apache-2.0" src="https://img.shields.io/badge/license-Apache--2.0-blue">
  <img alt="Board: ESP32-S3" src="https://img.shields.io/badge/board-ESP32--S3-informational">
  <img alt="Arduino-ESP32 4.0" src="https://img.shields.io/badge/arduino--esp32-4.0.0-informational">
</p>

---

## Why KeyWake? (The FileVault problem)

You set up SSH, Tailscale, or Screen Sharing so you can reach your Mac mini from anywhere. Then macOS installs an update, or the power drops, and the Mac restarts.

With **FileVault** on, a restarted Mac stops at the **pre-boot login screen**. The disk is still encrypted and macOS hasn't started, so networking and remote-login services aren't running. SSH, Tailscale, and Screen Sharing can't reach it. Only a keyboard plugged into the Mac gets past that screen.

**KeyWake is that keyboard.** A cheap ESP32-S3 board stays plugged into the Mac's USB port, where macOS sees an ordinary USB keyboard. You control it from Telegram on your phone.

## How it works

```
 Your phone             Telegram            KeyWake (ESP32-S3)            Your Mac
 ───────────            ────────            ──────────────────            ────────
 /unlock <password> ──► your private ──►    polls the bot over   ──USB──► Shift (wake)
 or /unlock <PIN>       bot                 Wi-Fi, checks chat ID         password
                                            (decrypts if PIN mode)        Return
```

1. You send `/unlock <password>` (or `/unlock <PIN>` in PIN mode) to your own Telegram bot.
2. KeyWake long-polls the Telegram Bot API over Wi-Fi. It needs no open port, no port forwarding, and no app on the phone besides Telegram.
3. It only obeys **private** messages whose chat ID **and** sender ID match the chat ID you configured. Messages older than 120 seconds, or sent while the board's clock wasn't synced yet, are ignored.
4. It taps Shift to wake the screen, types the password as a USB keyboard, presses Return, and wipes the password from RAM straight away.

> **KeyWake needs Telegram.** You'll create a free bot in two minutes with @BotFather ([guide below](#create-your-telegram-bot)).

<a id="security"></a>
## Two security modes

| | **Zero storage** (default) | **PIN-encrypted unlock** (optional) |
|---|---|---|
| You send | `/unlock <Mac password>` | `/unlock 4821` (your 4–6 digit PIN) |
| Stored on the board | Nothing about the password | Salt, IV, ciphertext and tag only. No plaintext password, no PIN |
| In your Telegram history | The password, until you delete the message | Only the PIN |
| Crypto | — | PBKDF2-HMAC-SHA256 (100,000 iterations, 16-byte random salt) → AES-256-GCM (12-byte random IV, 128-bit tag) |
| Wrong guesses | — | 5 wrong PINs erase the encrypted password and turn PIN mode off. The counter is saved **before** each attempt, so power-cycling doesn't reset it |

### The honest part

- **A 4–6 digit PIN is short.** There are at most 1,110,000 possible PINs. Someone who physically takes the board and dumps its flash can try them all offline. PBKDF2 slows that down; it doesn't stop it. The 5-failure wipe only protects against **online** guessing through Telegram. **Keep the board somewhere people can't pick it up.** For stronger protection, enable ESP32-S3 flash encryption yourself. It permanently burns eFuses, and the browser installer can't reflash it afterwards.
- **Telegram bot chats are not end-to-end encrypted.** Telegram's servers can read them. In zero-storage mode your Mac password passes through Telegram, so **delete the message after use**. KeyWake reminds you every time.
- **Setup uses an open Wi-Fi network** (`KeyWake-Setup`) over plain HTTP. Do the setup somewhere private; it only takes a minute.
- The bot token lets anyone who has it read messages sent to your bot. Treat it like a password. If it leaks, revoke it in @BotFather (`/revoke`).
- Changing the chat ID in the portal clears a stored PIN unlock, so a new chat can't try PINs against the old password.

## What you need

| | ESP32-S3-Zero (Waveshare) | ATK ESP32-S3-BOX (ALIENTEK) |
|---|---|---|
| Flash | 4 MB | 16 MB |
| Status | RGB LED | 320×240 screen with live dashboard |
| Port to flash | its only USB-C (in download mode) | **UART** port (CH343 USB-serial chip) |
| Port to the Mac | the same USB-C | **USB / USB-SLAVE** port (the ESP32-S3's native USB) |

Plus: a USB data cable, a 2.4 GHz Wi-Fi network near the Mac (the ESP32-S3 has no 5 GHz radio), and either Telegram on your phone or a Bemfa (巴法云) account in mainland China.

> **ATK ESP32-S3-BOX has two USB-C ports.** The **UART** port goes to a CH343 serial chip. Use it for flashing and logs; it can't act as a keyboard. The **USB / USB-SLAVE** port is the ESP32-S3's native USB, and it **must** be the one plugged into the Mac.


<a id="quickstart"></a>
## 3-minute start: two remote triggers, one firmware

There is one KeyWake download. After flashing, the setup page lets you pick:

| | 🇨🇳 China · Bemfa (巴法云) | 🌍 Overseas · Telegram |
|---|---|---|
| Best for | Using KeyWake from mainland China, without Telegram | You already use Telegram |
| Unlock from the phone | WeChat mini-program, iPhone Shortcuts / Siri, or Mi Home / XiaoAI switch | Send `/unlock` to your own bot |
| What you type | Bemfa private key (UID) + Wi-Fi + Mac login password | Bot token + chat ID + Wi-Fi |

### 🇨🇳 Bemfa, for mainland China

1. Flash the firmware (step 1 below) and open setup mode.
2. Join Wi-Fi **KeyWake-Setup**. The setup page opens by itself.
3. Tap **🇨🇳 国内用户 · 巴法云**.
4. Register for free at [bemfa.com](https://bemfa.com) with a personal email. No company account is required. Copy the **private key (UID)** and paste it into **巴法云私钥**.
5. Pick your 2.4 GHz Wi-Fi, then enter the Wi-Fi password and your **Mac login password**.
6. Tap **Save & Connect**.

The topic defaults to **keywake006**. A topic ending in **006** is treated by Bemfa as a **switch**, which is what enables the WeChat mini-program button, iPhone Shortcuts / Siri, and Mi Home / XiaoAI. Turning that switch on makes KeyWake type the Mac password and press Return. Afterwards KeyWake publishes `off`, so the switch is ready for the next tap. A second tap within about 10 seconds is ignored, so the password is not typed twice.

Topic, server (`bemfa.com:8344`) and the optional trigger word stay inside the collapsed **高级设置 / Advanced** section.

**Note:** a switch can only send “on”, so Bemfa mode stores the Mac login password on the board. Keep the Bemfa UID private, and keep the board where other people cannot take it. Telegram zero-storage and PIN modes are unchanged.

### 🌍 Telegram

Tap **🌍 海外用户 · Telegram** and follow the bot steps below. Devices that were already set up for Telegram stay on Telegram after this update.

<a id="setup"></a>
## Setup

### 1. Flash the firmware from your browser

1. Open **<https://teonlee.github.io/KeyWake/>** in **Chrome or Edge on a computer**. Web Serial doesn't work in Safari, Firefox, or on phones.
2. Pick your board.
3. Put the board in download mode:
   - **ESP32-S3-Zero:** hold **BOOT**, plug it in (or press **RESET**), then release BOOT. Once KeyWake runs, the board is a keyboard and won't show up as a serial port, so you need this step every time you reflash.
   - **ATK ESP32-S3-BOX:** connect the **UART** port. If it doesn't connect, hold **BOOT** and press **RESET**.
4. Click **Connect & Install**, choose the port, and allow the erase.
5. When it's done, press **RESET** (or unplug and replug).

### 2. Create your Telegram bot

<a id="create-your-telegram-bot"></a>

1. Open **Telegram** and search for **@BotFather** (blue check mark). Tap **Start**.
2. Send `/newbot`.
3. Choose a **display name**, e.g. `My Mac KeyWake`.
4. Choose a **username**. It **must end in `bot`**, e.g. `MyMacKeyWake_bot` or `MyMacKeyWakeBot`. Pick another if it's taken.
5. BotFather replies with an **HTTP API token** that looks like `123456789:ABCdef…` (digits, a colon, then about 35 letters and digits). Copy it and keep it private.
6. Get your numeric **chat ID**:
   - message **@userinfobot** and copy the `Id` it replies with, **or**
   - send any message to your new bot, then open `https://api.telegram.org/bot<TOKEN>/getUpdates` in a browser and read `"chat":{"id":123456789,…}`.
7. Open your bot and tap **Start** once.

### 3. Configure KeyWake in the setup portal

1. On first boot (or after a factory reset) KeyWake starts a Wi-Fi network called **`KeyWake-Setup`**. The BOX screen shows setup instructions; the Zero's LED blinks amber.
2. Join it from your phone. The setup page opens by itself; if it doesn't, browse to **<http://192.168.4.1>**.
3. Fill in:
   - **Wi-Fi Network:** tap **Scan** and pick your network, or type the name by hand (hidden networks, or setting up before you move KeyWake), plus the password.
   - **Telegram Bot:** bot token and your chat ID. The page has the same @BotFather guide built in.
   - **Quick Unlock (optional):** turn on **PIN-Encrypted Unlock**, then enter your Mac password and a 4–6 digit PIN twice.
4. Tap **Save & Connect**. KeyWake tests the Wi-Fi first:
   - **Connected:** settings are saved and KeyWake restarts in normal mode.
   - **Failed:** the page tells you why (wrong password, network not found, timeout) and nothing is saved. Fix it, or choose **Save Without Testing** if the network isn't in range yet.
5. Plug KeyWake into the Mac (BOX: the **USB / USB-SLAVE** port) and send `/status` to your bot.

### BOOT button

| Hold BOOT | What happens |
|---|---|
| 3 s, then release | Restart into **setup mode** (your settings stay; blank fields in the portal keep the saved values) |
| 10 s | **Factory reset:** erase Wi-Fi, bot, and PIN settings, then restart into setup mode |

The BOX screen and the Zero's LED (white while held, red on reset) show when each threshold is reached.

If the saved Wi-Fi can't connect, KeyWake keeps retrying forever and never wipes its settings. Hold BOOT for 3 s to change them.

## Commands

| Command | What it does |
|---|---|
| `/status` | Wi-Fi network and IP, signal, uptime, time, USB HID Ready or Not mounted, PIN mode ON/OFF with failed attempts, last unlock, unauthorized count, last 5 events |
| `/wake` | Presses Return only. Wakes the display or dismisses a screen saver |
| `/unlock <password>` | Zero-storage mode: Shift to wake, types the password (1–64 printable US-ASCII characters), presses Return |
| `/unlock <PIN>` | PIN mode: decrypts the stored password with your 4–6 digit PIN and types it. Wrong PIN replies with the attempts left; the 5th wrong PIN wipes the stored password |
| `/help` | Lists the commands for the current mode |

After an unlock attempt, the next one has to wait **10 seconds**. Messages sent while KeyWake was offline are drained and ignored at boot, so an old `/unlock` never fires later.

## Build from source

```bash
# PlatformIO Core (pip install platformio, or the VS Code extension)
pio run -e esp32_s3_zero        # Waveshare ESP32-S3-Zero
pio run -e atk_esp32s3_box      # ALIENTEK ATK ESP32-S3-BOX
```

- Platform `espressif32@9.0.0` (Arduino-ESP32 core 4.0.0, ESP-IDF 6.1, Mbed TLS 4.x / PSA Crypto).
- `scripts/embed_ui.py` gzips `web/portal.html` (with the inlined icon) into `src/portal_gz.h` before every build.
- `scripts/merge_bin.py` writes a single factory image after every build: `docs/firmware/keywake-s3zero.factory.bin` and `docs/firmware/keywake-s3box.factory.bin` (bootloader `0x0`, partitions `0x8000`, boot_app0 `0xe000`, app `0x10000`).
- Flash a local build with `pio run -e esp32_s3_zero -t upload`, with the board in download mode.
- No secrets are compiled in. Everything lives in NVS and is entered through the portal.
- Only Arduino-ESP32 core libraries are used (WiFi, WebServer, DNSServer, Preferences, HTTPClient, WiFiClientSecure, USB HID, cJSON, PSA Crypto). No third-party libraries, and nothing GPL or LGPL-3.0.

### Tests

```bash
brew install mbedtls          # host Mbed TLS 4.x for the PSA API
tests/run_tests.sh
```

The host tests compile the real `src/pin_crypto.c` and `src/pin_guard.c` and check:

- PBKDF2 known-answer vectors, cross-checked against PSA's own `PSA_ALG_PBKDF2_HMAC`
- AES-GCM round trip, wrong PIN, and tampered ciphertext, tag, IV, salt, or header
- the 5-failure state machine: counter persisted before decryption, 5th wrong PIN wipes, correct PIN resets, survives "reboots"
- (if Python `cryptography` is installed) an independent decryption with `hashlib.pbkdf2_hmac` and `AESGCM`

### Project layout

```
src/main.cpp         boot flow, BOOT button, USB HID typing, LED
src/telegram.cpp     Bot API long polling and commands
src/portal.cpp       captive portal (AP, DNS wildcard, WebServer, Wi-Fi test)
src/store.*          NVS settings
src/pin_crypto.*     PBKDF2 + AES-256-GCM via PSA (no Arduino deps)
src/pin_guard.*      wrong-PIN counter and auto-wipe (no Arduino deps)
src/dashboard.h      BOX screen
web/portal.html      setup UI source (single file, works offline)
docs/                GitHub Pages: installer, manifests, factory images
tests/               host unit tests
```

## Troubleshooting

| Problem | Fix |
|---|---|
| Browser finds no serial port | Use a data cable. Zero: hold BOOT while plugging in. BOX: use the UART port. Use Chrome or Edge on a computer |
| `USB HID: Not mounted` | BOX: plug the **USB / USB-SLAVE** port (not UART) into the Mac. Try another cable or port; avoid unpowered hubs |
| macOS asks to identify a new keyboard | Close the Keyboard Setup Assistant, or press a key next to Shift if asked. It only happens once |
| Setup page doesn't open | Browse to `http://192.168.4.1` while joined to `KeyWake-Setup`. Turn off mobile data if your phone keeps leaving the network |
| “Network not found” | KeyWake only sees 2.4 GHz. Enable 2.4 GHz on your router, or use **Save Without Testing** if it's out of range |
| Bot never answers | Check `/status` on the BOX screen. Confirm the token and that you pressed **Start** in your bot. Your chat ID must be the personal (positive) one |
| Password typed wrong | KeyWake types with a **US keyboard layout**. Add a US layout to the FileVault login screen, or avoid characters that move between layouts |
| “PIN unlock was wiped” | 5 wrong PINs erased the stored password. Hold BOOT 3 s and enable PIN unlock again. Meanwhile `/unlock <password>` works |
| Want to start over | Hold BOOT for 10 s, or **Factory Reset…** in the portal |

## Limitations

- **US keyboard layout only.** Characters are sent as US key positions.
- **KeyWake can't see the screen.** It types blindly. If the Mac shows something other than the password field (a user picker, an update dialog), use `/wake` and check with another device later.
- 2.4 GHz Wi-Fi only. Needs internet access to reach `api.telegram.org`.
- One authorized chat. Group chats are ignored.
- The PIN protects against Telegram history and casual flash reads, not against a determined attacker who has the board ([details](#the-honest-part)).
- Not affiliated with Apple or Telegram.

## More by teonlee

- [teonlee on GitHub](https://github.com/teonlee)
- [QuotaBar](https://github.com/teonlee/QuotaBar)
- [RungRelay](https://github.com/teonlee/RungRelay)

## License

Apache License 2.0. See [LICENSE](LICENSE). Third-party components and their licenses are listed in [NOTICE](NOTICE). The BOX font is rasterized DejaVu Sans Mono ([FONT-LICENSE.txt](FONT-LICENSE.txt)).
