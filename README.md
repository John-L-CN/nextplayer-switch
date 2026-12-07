# Next Player Switch

把 GitHub 上的 [anilbeesetti/nextplayer](https://github.com/anilbeesetti/nextplayer)
（4.9k★ Android 原生视频播放器，Kotlin + Compose + Media3）移植到
Nintendo Switch 的 homebrew 项目。

> Android 应用跑在 Horizon OS 上做不到（无 ART/Kotlin 运行时），因此移植策略是
> **核心体验重写**：保持 Next Player 的界面风格与交互逻辑，用 Switch 原生栈
> （libnx + SDL2 + FFmpeg，C 语言）重新实现。功能映射见
> [switch-port/docs/PORT_NOTES.md](switch-port/docs/PORT_NOTES.md)。

## 当前状态（v0.1）

- ✅ sdmc 文件浏览器（按目录浏览视频，DIR/视频过滤排序）
- ✅ FFmpeg 软解播放内核（三线程 demux/audio/video，音频时钟主同步）
- ✅ SDL2 硬件渲染（IYUV 纹理 + 信箱式适配 720p）
- ✅ 手柄 + 触屏控制（播放/暂停/±10s/±30s/音量/倍速 0.25–4.0x）
- ✅ 外挂 SRT 字幕（含中文，pl 共享字体渲染）
- ✅ 播放位置记忆 / 同目录连播
- ✅ 宿主功能测试全绿（解码/时钟/EOF/seek/字幕，ASan 无堆错误无泄漏）

## 构建

需要 Docker（工具链来自官方 `devkitpro/devkita64` 镜像，无需本地装 devkitPro）：

```sh
cd switch-port
make -f docker.mk
```

产物：`switch-port/nextplayer-switch.nro`

## 安装到 Switch

1. 复制 `nextplayer-switch.nro` 到 SD 卡 `/switch/` 目录
2. 从相册入口（hbmenu）启动 homebrew menu，选择 Next Player
3. 视频文件放 SD 卡任意目录，浏览器中选择即可播放

按键说明见 [PORT_NOTES.md](switch-port/docs/PORT_NOTES.md#按键说明)。

## 测试

播放内核不依赖真机，可在宿主机上验证：

```sh
cd switch-port
gcc -g -O1 -DTEST_NO_TTF -Itests/fake_sdl -Isrc tests/host_test.c \
    tests/sdl_stub.c src/player.c src/subtitle.c src/util.c \
    $(pkg-config --cflags --libs libavformat libavcodec libswscale \
      libswresample libavutil) -lpthread -lm -o /tmp/host_test
/tmp/host_test   # 生成 3s 测试视频并跑完整播放/seek/字幕断言
```

## 目录

```
switch-port/          Switch 移植主工程（本仓库核心）
├── Makefile          devkitPro 官方模板工程
├── docker.mk         Docker 一键构建
├── src/              C 源码（main/browser/player/subtitle/ui/config/util）
├── tests/            宿主机功能测试 + SDL 桩
└── docs/PORT_NOTES.md  功能映射表 / 按键说明 / 路线图
src-android/          上游 Android 源码（参考用，不随本仓库分发）
```

## 许可

原项目 Apache-2.0，本移植遵循同样许可。
