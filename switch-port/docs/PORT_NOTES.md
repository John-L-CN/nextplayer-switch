# Next Player — Nintendo Switch 移植

将 GitHub 上 [anilbeesetti/nextplayer](https://github.com/anilbeesetti/nextplayer)
（Android 原生视频播放器，Kotlin + Compose + Media3）的核心体验移植到
Nintendo Switch（Horizon OS homebrew，C + libnx + SDL2 + FFmpeg）。

> 原版是 Android 应用，Switch 上跑不了 Kotlin/ART，因此"移植"采取
> **核心功能重写**策略：保持 Next Player 的界面风格与交互逻辑，
> 用 Switch 原生技术栈重新实现。

## 功能映射表（Android → Switch）

| Next Player (Android) | nextplayer-switch | 状态 |
|---|---|---|
| 视频库 / 文件夹视图 | `browser.c`：sdmc 目录浏览器，按文件夹浏览视频文件 | ✅ v0.1 |
| 播放器内核（Media3/ExoPlayer） | `player.c`：FFmpeg demux + 软解，SDL2 渲染 + SDL2 音频 | ✅ v0.1 |
| 播放/暂停、±10s 快进快退 | 手柄 A/X/Y + 触屏 | ✅ v0.1 |
| 进度条 & 拖动 | 手柄左右 + 触屏点击定位 | ✅ v0.1 |
| 倍速播放 | ZL/ZR（0.5x–4.0x） | ✅ v0.1 |
| 音量 | 上下方向键 + 触屏 | ✅ v0.1 |
| 播放完自动下一个（播放列表） | 同目录顺序连播 | ✅ v0.1 |
| 外挂字幕（SRT） | freetype + pl 共享字体渲染 | ✅ v0.2 |
| 记忆播放位置 | `config.c` 持久化 | ✅ v0.1 |
| 外观设置（主题/排序/网格） | 设置页（排序、倒序） | ⏳ 规划 |
| 网络流（SMB/WebDAV/HTTP） | libcurl HTTP 先行，SMB 后续 | ⏳ 规划 |
| 硬件解码（NVDEC） | Tegra X1 NVDEC，参考 moonlight-switch | ⏳ 规划 |

## 按键说明

| 按键 | 浏览器 | 播放器 |
|---|---|---|
| ↑/↓ | 移动光标 | 音量 −/+ |
| ←/→ | — | 快退/快进 10s |
| A | 打开文件/进入目录 | 播放/暂停 |
| B | 返回上级 | 退出播放 |
| X | — | 快退 30s |
| Y | — | 快进 30s |
| L/R | — | 上一曲/下一曲 |
| ZL/ZR | — | 倍速 −/+ |
| 触屏 | 点击/滚动 | 点右侧 +10s / 左侧 −10s / 中间暂停 |

## 构建

需要 Docker（工具链全部来自官方 `devkitpro/devkita64` 镜像）：

```sh
make -f docker.mk        # 或
docker run --rm -v "$(pwd)":/project -w /project devkitpro/devkita64 make
```

产物：`nextplayer-switch.nro` → 放到 SD 卡 `/switch/`，
通过 hbmenu（Homebrew Menu）启动。

## 目录

```
switch-port/
├── Makefile        devkitPro switch 模板工程
├── docker.mk       Docker 构建入口
├── docs/PORT_NOTES.md  本文件
└── src/
    ├── main.c      入口 + 状态机
    ├── browser.c/h sdmc 文件浏览器
    ├── player.c/h  FFmpeg 解码播放内核
    ├── subtitle.c/h SRT 解析 + 渲染
    ├── ui.c/h      绘制/字体/OSD
    ├── config.c/h  设置持久化
    └── util.c/h    时间格式化等
```

## 许可

原项目 Apache-2.0；本移植遵循同样许可。
