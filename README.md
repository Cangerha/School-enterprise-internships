# GEC6818 嵌入式 Linux 多功能终端（综合实训项目）

基于 GEC6818 开发板（800×480 LCD、触摸屏、音频输出）实现的多功能嵌入式终端，采用课程讲授的初学者技术路线：C 语言、BMP 静态界面 + 帧缓冲 mmap、按坐标分区触摸判断、mplayer `-slave`/FIFO 播放音视频。

## 功能一览

- **入口与主界面**：登录界面（触摸任意位置）→ 左滑解锁（`slide.bmp`）→ 主界面（左半「实用工具」/ 右半「游戏」两级菜单）
  - 主界面与两级菜单采用浅色卡片风格（白色圆角卡片 + 彩色渐变图标 + 灰色说明文字），素材为 `main.bmp`、`tools.bmp`、`picture_menu.bmp`、`games.bmp`
  - 主界面与两级菜单进入时播放白色扫光：浅色页面下仅黑色文字参与扫光（背景与彩色图标保持原样），深色页面沿用整图扫光；扫光同时响应触摸，点击可立即打断扫光进入对应页面
  - 开机动画由组员 A 负责实现，当前版本已移除旧的扫光实现，待组员 A 合入后在 `main.c` 预留位置调用
- **实用工具**
  - **音乐**：扫描 `/root/project/music/*.mp3`；动态文字界面显示曲目、播放状态、真实进度时间、音量、循环模式；支持播放/暂停、上一首/下一首、顺序循环/单曲循环/随机、音量±与记忆、进度条点击/拖动定位、动态分页列表、自动下一首
  - **视频**：扫描 `/root/project/video/*.avi`；按原比例黑边显示、进度条点击/拖动（绝对 seek）、快退/快进 5 秒、倍速（1.0x/1.5x/2.0x/0.5x）、全屏切换、旋转 90°、音量±与记忆、动态信息栏、动态分页列表、暂停/继续、自动下一部
  - **图片**：动态扫描 `/root/project/photos/*.bmp`（支持任意分辨率 24/32 位、顶向下/底向上 BMP）；单图查看支持左右滑切换、上滑返回、双击放大到 2 倍、放大后单指拖动平移、再次双击还原、右上角 BACK 返回按钮、底部张数/文件名/缩放状态；九宫格多图预览支持动态缩略图与分页（每页 9 张）；保留幻灯片轮播 `1/2/3.bmp`
- **游戏**（游戏模块由组员 B 实现）：雷霆战机（`plane_war.c`）、华容道（`hrd.c`）、游戏音效（`sfx.c` + `assets/sfx/*.wav`）
- **公共模块**：触摸分区（`ui_hit.c`）、原始触摸 DOWN/MOVE/UP 事件（`ui_touch.c`）、软件后备缓冲 + 16px 中英文点阵字库（`draw.c` + `assets/fonts/font16.bin`，中文按钮/提示与中文/英文/数字文件名，支持 UTF-8 与 GBK 文件名）、自然排序（`strutil.c`）、独立 mplayer 控制器（`mplayer_ctl.c`：FIFO 控制 + PID 管理 + `ANS_TIME_POSITION`/`ANS_LENGTH` 进度解析）

## 目录结构

```text
.
├─ build.sh                 交叉编译脚本（arm-linux-gcc 生成 bin/main）
├─ inc/
│  ├─ main.h                公共声明、触摸/帧缓冲/相册辅助、多手势结构体
│  ├─ menu.h                二级菜单接口
│  ├─ ui_hit.h              各界面触摸分区判断
│  ├─ music.h / video.h     音乐/视频模块接口
│  ├─ gallery.h             动态图库接口
│  ├─ draw.h                动态绘制（内存后备缓冲、16px 中英文点阵、UTF-8/GBK 解码、宽度截断）
│  ├─ ui_touch.h            非阻塞 DOWN/MOVE/UP 触摸事件
│  ├─ strutil.h             文件名自然排序
│  ├─ mplayer_ctl.h         独立 mplayer 控制器
│  ├─ graph.h / plane_war.h / hrd.h / sfx.h   游戏与音效接口
├─ src/
│  ├─ main.c                开机流程、登录解锁、主界面循环
│  ├─ menu.c                实用工具/图片/游戏二级菜单
│  ├─ ui_hit.c              触摸分区判断
│  ├─ picture.c             静态 BMP 显示、幻灯片、帧缓冲局部绘制
│  ├─ gallery.c             动态图库（扫描/BMP解析/缩放/双击放大拖动/分页九宫格）
│  ├─ music.c               音乐动态界面、真实进度/拖动、循环、音量记忆、列表
│  ├─ video.c               视频动态底栏、比例适配、全屏/旋转/倍速/快退、列表
│  ├─ draw.c / ui_touch.c / strutil.c / mplayer_ctl.c   公共模块
│  ├─ touch.c               触摸读取、滑动/手势识别、多手势库
│  ├─ plane_war.c / graph.c / hrd.c / sfx.c             游戏与音效（组员 B）
├─ assets/
│  ├─ photos/               相册图片（当前 16 张 800×480 BMP，1.bmp~16.bmp）
│  ├─ fonts/font16.bin      16px 中英文点阵字库（95 个 ASCII + 21791 个 GBK 汉字，约 810KB）
│  ├─ 1/2/3.bmp             幻灯片保留素材
│  ├─ login.bmp、slide.bmp、main.bmp、tools.bmp、picture_menu.bmp、games.bmp 等静态界面素材
│  └─ sfx/                  游戏音效 wav（15 个）
├─ bin/main                 编译产物（本地构建后生成/部署）
```

> `music/`（mp3）与 `video/`（avi）文件较大，不放在仓库中，部署时复制到开发板 `/root/project/music/` 与 `/root/project/video/`（当前使用 `1.mp3`、`chuha.mp3` 与 `1.avi`、`2.avi`、`3.avi`）。

## 开发与编译环境

- 开发板：GEC6818，LCD 800×480 32bpp `/dev/fb0`，触摸屏 `/dev/input/event0`（gslX680）
- 交叉编译器：`arm-linux-gcc 5.4.0`（Ubuntu 16.04 虚拟机）
- 板端播放器：`mplayer 1.0rc2`（支持 `-slave`、`-input file=`、`-identify`）
- 编译：`project/build.sh`（脚本内路径 `/mnt/hgfs/share/project` 如与本机不同请按实际修改）；生成 `bin/main`

## 板端部署

1. 将编译生成的 `main` 与 `assets/` 下的静态 BMP 复制到开发板 `/root/project/`；
2. 将 `assets/photos/` 下全部图片放到 `/root/project/photos/`（根目录同时保留 `1/2/3.bmp` 供幻灯片使用）；
3. **将 `assets/fonts/font16.bin` 放到 `/root/project/fonts/font16.bin`**（动态中文界面与中文文件名显示依赖该字库，缺失时中文会显示为 `?`）；
4. `/root/project/music/` 放 mp3（文件名可为中文、英文或数字），`/root/project/video/` 放 avi，`/root/project/sfx/` 放 wav；
5. 启动：`cd /root/project && ./main > /tmp/main.log 2>&1 &`；
6. 运行后会生成音量记忆文件 `.music_volume`、`.video_volume`，删除可恢复默认音量 100%。

## 操作说明

| 界面         | 操作                                                                                                                                             |
| ------------ | ------------------------------------------------------------------------------------------------------------------------------------------------ |
| 图库单图查看 | 左滑下一张、右滑上一张、上滑或点右上 BACK 返回；双击放大 2 倍、放大后单指拖动平移、再次双击还原                                                  |
| 图库九宫格   | 点缩略图查看；顶部 PREV/NEXT 翻页（每页 9 张）；BACK 返回                                                                                        |
| 音乐         | `PREV` / `PLAY·PAUSE` / `NEXT` / `MODE`；`VOL-` / `VOL+` / `LIST` / `EXIT`；点击或拖动进度条定位                                                 |
| 音乐列表     | 点行切换曲目；顶部 PREV/NEXT 翻页（每页 6 首）；BACK 返回                                                                                        |
| 视频         | 第一行 `PREV` / `NEXT` / `PLAY·PAUSE` / `-5s` / `+5s` / `FULL`；第二行 `VOL-` / `VOL+` / `SPEED` / `ROT` / `LIST` / `EXIT`；点击或拖动进度条定位 |
| 视频全屏     | 全屏隐藏控制栏；触摸任意位置松手退出全屏并恢复普通模式                                                                                           |
| 视频列表     | 点行切换视频；顶部 PREV/NEXT 翻页（每页 6 部）；BACK 返回                                                                                        |
| 游戏菜单     | 左上半屏雷霆战机、右上半屏华容道、底部返回                                                                                                       |

> 动态界面按钮/提示/状态/列表均为中文，由 16px 点阵字库实时绘制；音乐/视频/相册文件名支持中文、英文、数字混合（UTF-8 与 GBK 编码均可正确显示），过长文件名自动截断并补 `..`。

## 当前状态与已知问题

- 已完成并上板验证：登录/解锁、两级菜单；动态图库（16 张分页九宫格/单图查看/双击放大/拖动/返回/自然排序/多分辨率 BMP）；音乐（动态中文界面、真实进度、进度条拖动、暂停冻结、暂停中拖动、循环模式、音量记忆、动态列表、自动下一首）；视频（等比黑边显示、进度条拖动、快退/快进 5 秒、倍速、全屏、旋转、暂停、动态列表、音量记忆、自动下一部）；华容道双缓冲（解决闪屏）与游戏入口、新版 mplayer 音效逻辑
- 开机动画：由组员 A 负责实现，当前版本已移除旧的扫光代码与 `boot1/2.bmp` 资源，待合入
- 说明：视频居中/黑边使用 `scale+expand` 滤镜实现（避免此板 mplayer fbdev 大偏移 `-geometry` 不生效）；暂停/继续使用 `SIGSTOP/SIGCONT`（此版 mplayer FIFO `pause` 不能冻结进度）
- 密码锁：由组员 A 实现，`main.c` 已预留接入位置，尚未合入
- 游戏音效：`sfx.c` 复用 `mplayer_ctl.c`，常驻 1 个 `mplayer -slave -idle` 进程，通过 FIFO 发 `loadfile` 切换 `assets/sfx/*.wav`；音量用 `volume 100 1`，播放日志 `/tmp/sfx_mplayer.log`（找不到 `mplayer` 时音效不发声，不影响游戏画面与返回）
- 图库按需求仅支持 BMP，不做 JPG/PNG 适配；幻灯片未改动，仍播放根目录 `1/2/3.bmp`
- 项目说明、演示脚本与开发记录见本地工作区 `综合实训资料/`（不随代码仓库提交）

## 分工

- 组员 A：开机动画（负责中，待合入）、密码锁、多手势触摸识别库
- 组员 B：雷霆战机、华容道、游戏音效
- 本人：主界面与两级菜单、动态图库、音乐、视频、公共模块、模块整合与验证、文档/演示/打包
