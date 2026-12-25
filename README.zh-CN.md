<p align="center">
  <img src="assets/logo.png" alt="KeyWake 图标" width="160">
</p>

<h1 align="center">KeyWake</h1>

<p align="center">
  <b>用手机解锁开启了 FileVault 的 Mac。</b><br>
  一块 ESP32-S3 以真实 USB 键盘的身份插在 Mac 上，你在 Telegram 里发消息，它就替你输入密码。
</p>

<p align="center">
  <a href="https://teonlee.github.io/KeyWake/"><b>浏览器一键刷写</b></a> ·
  <a href="README.md">English</a> ·
  <a href="#setup">安装设置</a> ·
  <a href="#security">安全说明</a>
</p>

---

## 为什么需要 KeyWake？（FileVault 难题）

你为 Mac mini 配好了 SSH、Tailscale 或屏幕共享，随时随地都能远程连上。可一旦 macOS 自动更新或停电重启，就连不上了。

开启 **FileVault** 后，Mac 重启会停在**启动前登录界面**。此时磁盘仍处于加密状态，macOS 还没启动，网络和远程登录服务都没有运行，SSH、Tailscale、屏幕共享统统连不上。只有插在 Mac 上的键盘能通过这个界面。

**KeyWake 就是这把键盘。** 一块便宜的 ESP32-S3 开发板一直插在 Mac 的 USB 口上，macOS 把它当成普通 USB 键盘。你用手机上的 Telegram 来控制它。

## 工作原理

```
 你的手机              Telegram          KeyWake (ESP32-S3)            你的 Mac
 ────────              ────────          ──────────────────            ────────
 /unlock <密码>   ──►  你的私人   ──►    通过 Wi-Fi 轮询机器人  ──USB──► Shift（唤醒）
 或 /unlock <PIN>      机器人            校验 Chat ID                   输入密码
                                         （PIN 模式下解密）             回车
```

1. 你给自己的 Telegram 机器人发送 `/unlock <密码>`（PIN 模式下发送 `/unlock <PIN>`）。
2. KeyWake 通过 Wi-Fi 长轮询 Telegram Bot API。不用开放端口，不用端口转发，手机上除了 Telegram 也不用装别的 App。
3. 只响应**私聊**消息，而且消息的 chat ID **和**发送者 ID 都必须等于你设置的 Chat ID。超过 120 秒的旧消息，以及开发板时钟同步之前收到的消息，一律忽略。
4. 先按一下 Shift 唤醒屏幕，再用 USB 键盘输入密码、按回车，然后立刻从内存中擦除密码。

> **KeyWake 依赖 Telegram。** 用 @BotFather 两分钟就能免费创建一个机器人（[见下方教程](#create-your-telegram-bot)）。

<a id="security"></a>
## 两种安全模式

| | **零存储**（默认） | **PIN 加密解锁**（可选） |
|---|---|---|
| 你发送 | `/unlock <Mac 密码>` | `/unlock 4821`（4–6 位数字 PIN） |
| 开发板上存储 | 不存任何与密码有关的内容 | 只存盐值、IV、密文和认证标签。不存明文密码，也不存 PIN |
| Telegram 聊天记录里 | 密码（直到你删除消息） | 只有 PIN |
| 加密方式 | — | PBKDF2-HMAC-SHA256（100,000 次迭代，16 字节随机盐）→ AES-256-GCM（12 字节随机 IV，128 位标签） |
| 猜错 | — | 连续 5 次 PIN 错误会删除加密的密码并关闭 PIN 模式。计数在**每次尝试之前**写入 NVS，断电重启也不会清零 |

### 坦白说明

- **4–6 位 PIN 的熵很低。** PIN 总共最多 1,110,000 种组合。拿到开发板并读出 flash 的人可以离线逐个尝试。PBKDF2 只能拖慢，不能阻止。5 次错误自动清除只能防住通过 Telegram 的**在线**猜测。**请把开发板放在别人拿不到的地方。** 如需更强保护，可以自行开启 ESP32-S3 flash 加密。这会永久烧写 eFuse，之后无法再用浏览器刷写。
- **Telegram 机器人聊天不是端到端加密的**，Telegram 服务器可以读取。零存储模式下 Mac 密码会经过 Telegram，**用完请删除消息**。KeyWake 每次都会提醒你。
- **设置过程使用开放 Wi-Fi**（`KeyWake-Setup`）和明文 HTTP。请在私密环境下完成设置，只需一分钟。
- 拿到机器人 token 的人可以读取发给你机器人的消息，请像密码一样保管。如果泄露，在 @BotFather 中发送 `/revoke` 作废。
- 在设置页面修改 Chat ID 会清除已保存的 PIN 解锁，新的聊天无法用旧密码试 PIN。

## 需要准备

| | ESP32-S3-Zero（微雪） | ATK ESP32-S3-BOX（正点原子） |
|---|---|---|
| Flash | 4 MB | 16 MB |
| 状态显示 | RGB 指示灯 | 320×240 屏幕，实时状态面板 |
| 刷写接口 | 唯一的 USB-C（需进入下载模式） | **UART** 口（CH343 USB 转串口芯片） |
| 接 Mac 的接口 | 同一个 USB-C | **USB / USB-SLAVE** 口（ESP32-S3 原生 USB） |

另外还需要：一根 USB 数据线，Mac 附近的 2.4 GHz Wi-Fi（ESP32-S3 不支持 5 GHz），以及手机上的 Telegram，或国内使用的巴法云账号。

> **ATK ESP32-S3-BOX 有两个 USB-C 口。** **UART** 口连到 CH343 串口芯片，用于刷写和查看日志，不能当键盘。**USB / USB-SLAVE** 口才是 ESP32-S3 的原生 USB，**必须**插这个口到 Mac 上。


<a id="quickstart"></a>
## 3 分钟上手：两种远程方式，同一份固件

GitHub 上只有一个 KeyWake，不用下载两个版本。刷进开发板后，在设置页点一下选择：

| | 🇨🇳 国内用户 · 巴法云 | 🌍 海外用户 · Telegram |
|---|---|---|
| 适合 | 在国内，不想翻墙 | 已经在用 Telegram |
| 手机上怎么解锁 | 微信小程序、iPhone 快捷指令 / Siri、米家 / 小爱，点一下开关 | 给自己的机器人发 `/unlock` |
| 设置页要填 | 巴法云私钥 + Wi-Fi + Mac 登录密码 | 机器人 Token + Chat ID + Wi-Fi |

### 🇨🇳 国内巴法云（免翻墙）

1. 用浏览器刷写固件（见下方第 1 步），然后让 KeyWake 进入设置模式。
2. 手机连接 Wi-Fi **KeyWake-Setup**，打开设置页。
3. 点 **🇨🇳 国内用户 · 巴法云**。
4. 打开 [bemfa.com](https://bemfa.com) 免费注册（个人邮箱即可，不用企业认证），复制**私钥 UID**，粘贴到 **巴法云私钥**。
5. 选择家里的 2.4 GHz Wi-Fi，填写 Wi-Fi 密码和 **Mac 登录密码**。
6. 点 **Save & Connect**。

主题默认是 **keywake006**，一般不用改。名字以 **006** 结尾时，巴法云会把它当成**开关**设备，于是微信小程序按钮、iPhone 快捷指令 / Siri、米家 / 小爱都可以直接用。在这些地方把开关打开，KeyWake 就会像键盘一样输入 Mac 密码并回车。解锁后它会把开关拨回“关”，方便下次再点。连续点击会有约 10 秒冷却，避免密码被输入两次。

技术项（主题、服务器 bemfa.com:8344、触发词）都在折叠的 **高级设置** 里，小白不用打开。

**请注意：** 开关只能发送“开”，所以巴法云模式会把 Mac 登录密码保存在开发板里。请保管好巴法云私钥，并让开发板待在别人拿不走的地方。Telegram 的零存储 / PIN 模式不受影响。

### 🌍 海外 Telegram

点 **🌍 海外用户 · Telegram**，按原来的方式创建机器人并填写 Token 和 Chat ID。以前已经配好的设备升级后仍然走 Telegram，不用重新设置。

<a id="setup"></a>
## 安装设置

### 1. 用浏览器刷写固件

1. 在**电脑上的 Chrome 或 Edge** 打开 **<https://teonlee.github.io/KeyWake/>**。Safari、Firefox 和手机不支持 Web Serial。
2. 选择你的开发板。
3. 让开发板进入下载模式：
   - **ESP32-S3-Zero：** 按住 **BOOT**，插上 USB（或按一下 **RESET**），再松开 BOOT。KeyWake 运行后开发板就是一个键盘，不会出现串口，所以每次重新刷写都要做这一步。
   - **ATK ESP32-S3-BOX：** 连接 **UART** 口。如果连不上，按住 **BOOT** 再按一下 **RESET**。
4. 点击 **Connect & Install**，选择端口，允许擦除。
5. 完成后按 **RESET**（或拔插一次）。

### 2. 创建 Telegram 机器人

<a id="create-your-telegram-bot"></a>

1. 打开 **Telegram**，搜索 **@BotFather**（带蓝色认证标志），点 **Start**。
2. 发送 `/newbot`。
3. 输入**显示名称**，例如 `My Mac KeyWake`。
4. 输入**用户名**，**必须以 `bot` 结尾**，例如 `MyMacKeyWake_bot` 或 `MyMacKeyWakeBot`。如果已被占用就换一个。
5. BotFather 会回复一个 **HTTP API token**，格式类似 `123456789:ABCdef…`（数字、冒号，再加约 35 个字母数字）。复制下来，不要外泄。
6. 获取你的数字 **Chat ID**：
   - 给 **@userinfobot** 发条消息，复制它回复的 `Id`；**或者**
   - 给你的新机器人随便发一条消息，然后在浏览器打开 `https://api.telegram.org/bot<TOKEN>/getUpdates`，找到 `"chat":{"id":123456789,…}`。
7. 打开你的机器人，点一次 **Start**。

### 3. 在设置页面配置 KeyWake

1. 首次开机（或恢复出厂设置后），KeyWake 会开启名为 **`KeyWake-Setup`** 的 Wi-Fi。BOX 屏幕会显示设置说明，Zero 的指示灯会闪琥珀色。
2. 用手机连接这个 Wi-Fi，设置页面会自动弹出；如果没有弹出，在浏览器打开 **<http://192.168.4.1>**。
3. 填写：
   - **Wi-Fi Network：** 点 **Scan** 选择网络，也可以手动输入名称（适用于隐藏网络，或者在搬到别处之前预先设置），再填密码。
   - **Telegram Bot：** 机器人 token 和你的 Chat ID。页面里也内置了同样的 @BotFather 教程。
   - **Quick Unlock（可选）：** 打开 **PIN-Encrypted Unlock**，输入 Mac 密码，再输入两次 4–6 位 PIN。
4. 点击 **Save & Connect**。KeyWake 会先测试 Wi-Fi：
   - **连接成功：** 保存设置，重启进入正常模式。
   - **连接失败：** 页面会说明原因（密码错误、找不到网络、超时），什么都不会保存。修改后重试；如果网络暂时不在范围内，可以选 **Save Without Testing**。
5. 把 KeyWake 插到 Mac 上（BOX 插 **USB / USB-SLAVE** 口），给机器人发送 `/status`。

### BOOT 按键

| 按住 BOOT | 效果 |
|---|---|
| 3 秒后松开 | 重启进入**设置模式**（设置保留；页面里留空的字段会沿用已保存的值） |
| 10 秒 | **恢复出厂设置：** 清除 Wi-Fi、机器人和 PIN 设置，重启进入设置模式 |

BOX 屏幕和 Zero 指示灯（按住时白色，重置时红色）会提示是否达到对应时长。

如果保存的 Wi-Fi 连不上，KeyWake 会一直重试，绝不会自行清除设置。按住 BOOT 3 秒即可修改。

## 命令

| 命令 | 作用 |
|---|---|
| `/status` | Wi-Fi 名称和 IP、信号、运行时间、当前时间、USB HID 状态（Ready / Not mounted）、PIN 模式开关和失败次数、上次解锁、未授权次数、最近 5 条事件 |
| `/wake` | 只按一次回车，唤醒屏幕 |
| `/unlock <密码>` | 零存储模式：按 Shift 唤醒，输入密码（1–64 个可打印 US-ASCII 字符），按回车 |
| `/unlock <PIN>` | PIN 模式：用 4–6 位 PIN 解密已存的密码并输入。PIN 错误会回复剩余次数，第 5 次错误会删除已存的密码 |
| `/help` | 列出当前模式下的命令 |

每次解锁尝试之后，下一次要等 **10 秒**。开机时会清空离线期间积压的消息，旧的 `/unlock` 不会延迟触发。

## 从源码构建

```bash
pio run -e esp32_s3_zero        # 微雪 ESP32-S3-Zero
pio run -e atk_esp32s3_box      # 正点原子 ATK ESP32-S3-BOX
tests/run_tests.sh              # 主机单元测试（需 brew install mbedtls）
```

- 平台 `espressif32@9.0.0`（Arduino-ESP32 core 4.0.0，ESP-IDF 6.1，Mbed TLS 4.x / PSA Crypto）。
- `scripts/embed_ui.py` 在构建前把 `web/portal.html` 压缩成 `src/portal_gz.h`。
- `scripts/merge_bin.py` 在构建后生成合并固件 `docs/firmware/keywake-s3zero.factory.bin` 和 `docs/firmware/keywake-s3box.factory.bin`。
- 固件里不编译任何密钥。所有配置通过设置页面写入 NVS。
- 只使用 Arduino-ESP32 内置库，没有第三方库，也没有 GPL / LGPL-3.0 依赖。

## 常见问题

| 问题 | 解决方法 |
|---|---|
| 浏览器找不到串口 | 换数据线。Zero：按住 BOOT 再插 USB。BOX：用 UART 口。使用电脑上的 Chrome / Edge |
| `USB HID: Not mounted` | BOX 要把 **USB / USB-SLAVE** 口（不是 UART）接 Mac。换线或换口，避免无源 Hub |
| macOS 弹出键盘设置助理 | 直接关掉即可，只会出现一次 |
| 设置页面不弹出 | 连着 `KeyWake-Setup` 时访问 `http://192.168.4.1`。如果手机总是断开，关闭移动数据 |
| 提示 “Network not found” | KeyWake 只支持 2.4 GHz。在路由器开启 2.4 GHz，或不在范围内时用 **Save Without Testing** |
| 机器人不回复 | 看 BOX 屏幕状态。确认 token 正确、已在机器人里点过 **Start**，Chat ID 是个人的正数 ID |
| 密码输错 | KeyWake 按 **US 键盘布局**输入。请给 FileVault 登录界面添加美式键盘，或避免使用不同布局下位置不同的字符 |
| 提示 “PIN unlock was wiped” | 5 次 PIN 错误已删除已存的密码。按住 BOOT 3 秒重新开启 PIN 解锁，期间可用 `/unlock <密码>` |
| 想从头再来 | 按住 BOOT 10 秒，或在设置页面点 **Factory Reset…** |

## 局限

- **仅支持 US 键盘布局。**
- **KeyWake 看不到屏幕**，它是盲打。如果 Mac 显示的不是密码框（例如用户选择、更新对话框），先用 `/wake`，再用其他设备确认。
- 仅支持 2.4 GHz Wi-Fi，并且需要能访问 `api.telegram.org`。
- 只认一个授权聊天，群组消息会被忽略。
- PIN 能防止明文出现在 Telegram 记录里，也能防住随手读取 flash，但挡不住拿到开发板的有心人（[详见](#坦白说明)）。
- 与 Apple、Telegram 无关联。

## More by teonlee

- [teonlee 的 GitHub](https://github.com/teonlee)
- [QuotaBar](https://github.com/teonlee/QuotaBar)
- [RungRelay](https://github.com/teonlee/RungRelay)

## 许可证

Apache License 2.0，见 [LICENSE](LICENSE)。第三方组件及其许可证见 [NOTICE](NOTICE)。BOX 屏幕字体为光栅化的 DejaVu Sans Mono（[FONT-LICENSE.txt](FONT-LICENSE.txt)）。
