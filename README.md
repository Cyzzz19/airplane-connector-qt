# Airplane Connector Qt

PC 地面站客户端 — 配合 [Airplane Connect](https://github.com/anomalyco/opencode) Android 服务端，实现 UVC FPV 视频接收、RC 键盘输入发送。

基于 [Moonlight Qt](https://github.com/moonlight-stream/moonlight-qt) 二次开发（`rebuild` 分支原始代码），增加 RC 遥控输入映射功能。

## 功能

- 通过 WiFi 接收 Android 手机推送的 UVC 摄像头视频 (H.264/HEVC)
- 键盘 WASD/QE + Ctrl/Shift + 数字键 1-4 映射为 RC 遥控通道 (CH1-CH8)
- RC 摇杆/手柄输入直通至 Android 服务端 PPM 融合
- 原生 Moonlight 游戏串流功能保留

## 通道映射

| 通道 | 键盘 | RC 摇杆 | 功能 |
|------|------|---------|------|
| CH1 | A / D | 右摇杆 X | Roll |
| CH2 | W / S | 右摇杆 Y | Pitch |
| CH3 | Ctrl / Shift | 左摇杆 Y | Throttle |
| CH4 | Q / E | 左摇杆 X | Yaw |
| CH5-8 | 1 / 2 / 3 / 4 | 按钮 | 开关通道 |

## 构建

```powershell
.\scripts\build-arch.bat debug
```

- MSVC 2022 + Qt 6.11.0 + jom
- 产物: `build/deploy-x64-debug/Moonlight.exe`

## 上游

本项目 fork 自 [moonlight-qt](https://github.com/moonlight-stream/moonlight-qt)，`rebuild` 分支为上游原始代码（commit `ed029f19`），在此之上增加了 RC 输入功能。

## 许可证

基于 Moonlight Qt，遵循 **GNU General Public License v3.0**。详见 [LICENSE](LICENSE) 文件。

