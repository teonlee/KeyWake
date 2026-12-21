# Mac mini Unlocker

An ESP32-S3 acts as a US-layout USB keyboard. A dedicated Telegram bot accepts commands from one private account. The BOX shows a dashboard and the Zero uses its onboard RGB LED.

**Anyone controlling that Telegram account can send keystrokes to the attached computer.** The device cannot see the screen, check keyboard focus, confirm FileVault is active, or tell whether a login succeeded. Only use it on your own Mac when you know the password field has focus. Test first with harmless text on a disconnected test system. A misplaced password could appear in plain text or be executed as a command.

## Connect and back up first

Use a USB data cable. On the ALIENTEK BOX, **USB SLAVE** is native USB for backup, upload and later keyboard use with the Mac mini. **UART** is the CH343 bridge for 115200 baud logs and alternate flashing. Leave USB-A HOST unused. On the Waveshare Zero, the single USB-C connector is native USB. After upload, native USB presents HID with CDC disabled.

From the project root on macOS, install PlatformIO if needed. The backup scripts use esptool v5 on PATH, the PlatformIO package, or a Python installation. If missing, install esptool v5 first, for example with `pipx install esptool`.

```bash
scripts/setup_mac.sh
scripts/backup_factory_firmware.sh
```

Pick the correct serial port if prompted, or pass it explicitly, for example `scripts/backup_factory_firmware.sh /dev/cu.usbmodem101 4MB` for a Zero. The script detects 16 MB or 4 MB, reads all flash, checks length, and writes a dated image and SHA-256 sidecar under `backups/`. Keep both securely off-device. Backups can contain secrets. To overwrite the same board with its original image, run `scripts/restore_factory_firmware.sh backups/NAME.bin [port]` and type `RESTORE`. This checks the sidecar if present and uses verify-flash when supported.

If the port disappears or upload fails after HID starts, hold BOOT (K0), tap RESET, release BOOT and select the newly enumerated port.

## Configure and build

1. Message @BotFather in Telegram, use `/newbot`, and keep the dedicated token private. Disable group invitations. Stop other pollers and remove any webhook.
2. Send the new bot a private message. Before starting the board, run the following locally in Bash. Check the private message's **chat.id** and **from.id** match your own positive numeric ID. Keep the output private.

   ```bash
   read -rs -p 'Bot token: ' token
   printf 'url = "https://api.telegram.org/bot%s/getUpdates"\n' "$token" | curl -sS -K -
   unset token
   ```

3. Run `cp include/config.example.h include/config.h`. Edit the local file with Wi-Fi credentials, bot token and numeric ID ending in `LL`. Zero disables access. Never put a Mac password in the file. Defaults are Malaysia time, 35 ms between keys and a 10 second cooldown.
4. Compile without uploading with either command.

```bash
pio run -e atk_esp32s3_box
pio run -e esp32s3_zero
```

The verified platform is Espressif32 9.0.0 with Arduino-ESP32 4.0.0. The firmware uses the bundled CA certificates, cJSON, and ESP-IDF i80 ST7789 driver. No registry libraries are required beyond the platform packages. The BOX uses 16 MB flash and octal PSRAM. The Zero uses 4 MB flash and quad PSRAM.

## Upload and use

Run **one** command for the connected board. An optional serial port can follow either command.

```bash
scripts/flash_box.sh
scripts/flash_zero.sh
```

The BOX requires a full-sized factory backup unless you explicitly use `--skip-backup-check`. To switch to the Zero, disconnect the BOX, back up the Zero, and use the Zero command with the same configuration. Run only one poller per token. Plug native USB into the Mac mini. Wi-Fi and NTP sync are required before HTTPS polling starts.

| Command | Action |
| --- | --- |
| `/status` | Show network, time, uptime, USB mount, last unlock, five recent events and unauthorized count. |
| `/wake` | Send Return. This may submit the current field. |
| `/unlock <password>` | Tap Shift, wait, type 1–64 printable US ASCII characters and press Return. Use one separator space. Extra spaces are password characters. |
| `/help` | List commands. |

Commands accept a bot-name suffix. On the Zero, blinking blue means Wi-Fi connection in progress, dim green means Telegram is online, cyan indicates keyboard activity and red indicates a polling error or unauthorized message. Check USB mounting with `/status`.

Telegram bot messages pass through Telegram servers and lack end-to-end encryption. **Delete the password message immediately after use.** Protect the account with two-step verification. Firmware clears password and response buffers and keeps only timestamps and event labels in RAM. It never intentionally saves or echoes the Mac password. Wi-Fi credentials and the bot token are embedded in the firmware. Protect the board, build outputs and backups accordingly.

Startup discards pending updates. During operation, messages up to 120 seconds old can still run after a network interruption. History, counters and cooldown reset on reboot. HTTP responses must have a known length below 64 KiB. An oversized update may stall polling until removed. Physical display orientation, USB timing, network behavior and FileVault compatibility require on-board testing.

## 中文快速上手 / Quick start (中文)

1. **安装工具**：Mac 上运行 `scripts/setup_mac.sh` 安装 PlatformIO。如果没有 esptool，可以建虚拟环境：`python3 -m venv .venv && .venv/bin/pip install esptool`（脚本会自动找到 `.venv` 里的 esptool，并同时兼容 esptool v4 和 v5 的命令写法）。
2. **先备份原厂固件**：用数据线连接开发板，运行 `scripts/backup_factory_firmware.sh`。正点原子 ESP32S3-BOX 会备份完整 16MB，文件保存在 `backups/`，并生成 `.sha256` 校验文件。请另外保存一份。
3. **创建自己的 Telegram 机器人**：在 Telegram 找 @BotFather，发送 `/newbot`，保存好 token（不要发给别人）。然后给你的新机器人发一条消息，再用上面英文部分的 curl 命令查出你自己的 chat id。
4. **填写配置**：`cp include/config.example.h include/config.h`，填入你自己的 Wi-Fi 名称、Wi-Fi 密码、机器人 token 和你的 chat id（数字后面加 `LL`）。**千万不要把 Mac 的登录密码写进这个文件。** `config.h` 已被 git 忽略。
5. **刷入**：BOX 用 `scripts/flash_box.sh`（如果没有原厂备份会拒绝执行）；ESP32-S3-Zero 用 `scripts/flash_zero.sh`。
6. **使用**：把开发板的原生 USB 口插到 Mac mini 上（BOX 上标着 **USB SLAVE** 的 Type-C 口）。在 Telegram 里给你的机器人发送 `/help`、`/status`、`/wake` 或 `/unlock <密码>`。用完后请删除含有密码的那条消息。
7. **恢复原厂**：`scripts/restore_factory_firmware.sh backups/<备份文件>.bin`，然后输入 `RESTORE` 确认。

**接口说明（正点原子 ESP32S3-BOX）**：`USB SLAVE` 是芯片原生 USB，用来备份、刷机，之后也用它当键盘插到 Mac mini。`UART` 是 CH343 串口，可以看日志。USB-A `HOST` 口不要用。

**已知问题（CH343 UART 口刷写）**：在 macOS 上通过 CH343 `UART` 口操作时，esptool 上传 stub 可能报 “Failed to write to target RAM (result was 0107: Checksum error)”，而 `--no-stub` 写入可能报 “Failed to write to target Flash after seq 0 (result was 0105)”。脚本默认加上 `--no-stub`。如果写入仍然失败，可以改用原生 USB 口（`USB SLAVE`），或者把 esptool 的写入块改小（`FLASH_WRITE_SIZE = 0x100`）。读取备份在 `--no-stub` 下可以正常完成，只是比较慢（16MB 大约 45 分钟）。

---

## English quick start

1. Install PlatformIO with `scripts/setup_mac.sh`. The scripts also find esptool inside a local `.venv` and work with both esptool v4 and v5.
2. Back up the factory firmware first: `scripts/backup_factory_firmware.sh`. Keep a second copy of `backups/`.
3. Create your own bot with @BotFather (`/newbot`), message it once, and find your own numeric chat id (see the curl command above).
4. `cp include/config.example.h include/config.h` and fill in YOUR Wi-Fi, YOUR bot token and YOUR chat id. Never store the Mac login password in any file.
5. Flash the BOX with `scripts/flash_box.sh` or the Zero with `scripts/flash_zero.sh`.
6. Plug the native USB port (BOX: **USB SLAVE**) into the Mac mini and send `/help` to your bot.
7. Restore with `scripts/restore_factory_firmware.sh backups/<backup>.bin`.
