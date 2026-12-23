# AI Passport Launcher

基于 [FoloToy AI Passport](https://gitee.com/FoloToy/ai-passport) 的 ESP32-C3 固件。首页按 ▼ 进入应用列表，长按 ▲ 返回；停在应用里不会自动回首页。内置 Token 用量、吃什么、敲木鱼、番茄钟、天气、提醒事项、日历和设置（亮度、音量）。公开版首页使用太阳图标和作者 GitHub 二维码，可通过 `tools/gen_launcher_assets.py` 自定义。

<p align="center">
  <img src="screenshots/apps.png" width="100%" alt="敲木鱼、番茄钟与吃什么">
  <br>
  <sub>敲木鱼、番茄钟与吃什么（固件界面预览）</sub>
</p>

## 构建

在 ESP-IDF 5.5.3 环境中，从仓库根目录执行 `idf.py set-target esp32c3` 和 `idf.py build`。目标设备为 8 MB Flash 的 AI Passport。详见[上游开发文档](docs/README.zh_CN.md)。

## Mac 数据服务

在同一可信 Wi-Fi 内运行 `python3 tools/passport_bridge.py --city 深圳`，城市可替换。日历和提醒事项需要 macOS 授权。设备收不到局域网广播时，加 `--notify 设备MAC@设备IP`。

Token 用量页按 ▲ 切换 Agent，按 ▼ 切换日、周、月。套餐额度读取 Mac 应用 Tiny Usage 存在本机的数据，支持 Claude、Codex、Antigravity 和 Cursor；没装就只显示 Claude 和 Codex 的 token 数。

可选：装了 [Hardware Hub](https://github.com/paulzheng116/PaulZs-Hardware-Hub) 的话，把 `tools/hardware-hub/passport.json` 复制到 `~/.config/hardware-hub/`，填上板子的 MAC，就能在菜单栏看状态。

**隐私提醒** 局域网 HTTP 接口可以读取个人数据和修改提醒事项。不要在公共网络运行或将端口转发到公网。详见[服务说明](tools/passport_bridge.py)。

沿用 FoloToy 的 MIT 许可。上游品牌素材归原作者所有。Noto Sans CJK 和思源黑体字形按 SIL OFL 1.1 授权，见 NOTO-LICENSE.txt。
