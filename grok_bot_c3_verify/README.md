# Grok Bot 表情驱动 — ESP32-C3 功能验证

将 `grok-bot-study/firmware/BotAnimationReference` 的动作/渲染核心移植到无 PSRAM 的 ESP32-C3。

## 相对原版的适配

- `src/` 为参考包核心代码的本地副本，容量改为编译期配置（`src/BotConfig.h`）：
  - 输出上限 `96×96`，实际验证使用 `64×64`（原 128×128）
  - 粒子 `16`（原 144），拖尾历史 `16`（原 48）
  - 光栅边数 `512`、交点 `512`、顶点 `256`（原 2048/2048/1024）
  - 光栅超采样 `2` 次（原 8 次，C3 单核无硬件 FPU，降低绘制耗时）
- 桌面端全 35 状态、实心/轮廓模式测试无缓冲溢出。
- 内存占用：Motion ≈ 25.7 KB，Renderer ≈ 16.9 KB，工作区 27.6 KB，像素 4 KB，
  显示缓冲 73.7 KB；运行时 `freeHeap` ≈ 133 KB。
- 64×64 Gray8 帧最近邻放大 3× 合成 192×192 RGB565 缓冲，用 `drawRGBBitmap()` 提交到 ST7789（居中）。
- 使用轮廓模式（`view.solid = false`）让眼睛表情更清晰，并为 8 个表情搭配不同深色背景，
  方便肉眼确认画面确实在刷新；下方显示表情名。
- 每 1 秒切换一次表情，循环 8 种：Idle / Listening / Thinking / Searching /
  Working / Happy / Confused / Celebrate；串口同步打印表情名和耗时统计。
- 使用 `-O2` 编译以提升 C3 上的渲染速度。

## 编译 / 烧录

```sh
cd /home/lixin/lixin/github/clawd_mochi
arduino-cli compile \
  --fqbn 'esp32:esp32:esp32c3:CDCOnBoot=cdc,CPUFreq=160,FlashMode=dio,FlashFreq=80,FlashSize=4M,UploadSpeed=921600' \
  --libraries /home/lixin/build-deploy/Arduino/libraries \
  --build-path /tmp/bot_c3_build \
  --build-property 'compiler.optimization_flags=-O2' \
  grok_bot_c3_verify/grok_bot_c3_verify.ino

arduino-cli upload -p /dev/ttyACM0 \
  --fqbn 'esp32:esp32:esp32c3:CDCOnBoot=cdc,CPUFreq=160,FlashMode=dio,FlashFreq=80,FlashSize=4M,UploadSpeed=921600' \
  --input-dir /tmp/bot_c3_build --upload-property upload.speed=460800 \
  grok_bot_c3_verify/grok_bot_c3_verify.ino
```

## 实测耗时（ESP32-C3 @160MHz）

- 单帧渲染 ≈ 90–130 ms（64×64，2× 超采样，轮廓模式边数更多）
- SPI 提交 ≈ 20 ms（192×192 RGB565，40MHz）
- 60Hz `Motion::tick()` ≈ 13 ms/次，C3 软浮点下会占满大部分 CPU
- 状态切换间隔 ≈ 1.0–1.1 s；屏幕刷新约 2 fps

原包来源与许可：`grok-bot-study/RIGHTS.md`（仅个人非商业研究参考）。
