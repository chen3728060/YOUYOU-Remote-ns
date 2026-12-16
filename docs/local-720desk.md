# 本地修改版 0.4.7beta

本地交付产物位于工作区的 `output/0.4.7beta/`。

基线为 `v0.4beta`，提交 `f9f86c0607bd7f063f73a1f2cf09351f723b6065`。

## 行为

- 串流时按 L + ＋ 打开本地菜单，在「更多 · 网络信息」开启「显示帧率」。返回串流画面后，右上角以半透明灰色圆角框显示帧率和网络往返延迟，例如 `60.0fps / 4ms`。它与左下角「常驻网络信息」独立开关，默认关闭并记住选择。
- 「网络信息」和两个浮层使用当前 ICE 候选对的 STUN 往返时间。复用原有约 4–6 秒一次的保活测量。尚无样本或样本超过 15 秒时显示 `--`。「详细运行统计」单独显示 `SCTP RTT`。
- 初次连接和重新连接均使用旧版 0.3.74 的桌面分辨率选择请求。默认 1280×720；菜单选择 540p/1080p 时跟随所选尺寸。
- `ConnectOptions.capture` 字段 4 恢复为 `ChooseType_RESOLUTION=4`，字段 6 恢复所选宽高。
- 保留 0.4 的编码、码率和隐私能力字段，以及后续缩放补救流程。
- 手柄震动按设备位置分流。双设备左侧输出 160 Hz，右侧输出 320 Hz。单设备接收两个频带，无法确认左右位置时保留双侧同振。起震和归零在同次输出更新前到达时，可补播一次 30 ms 短震。
- 已登录首页和外设菜单可以打开震动试听，支持左右单侧、重震、轻震、爆发和脉冲。菜单试听使用主手柄和当前强度。失焦、关闭震动或断开时立即进入停震流程，失败后继续重绑和重试。
- 使用 FULL 资源模式，从用户提供的 UU TV 3.5.0 APK 恢复 19 项菜单图片，保留三项项目自有图片。单选按钮和小手柄图标继续遵循上游原有绘制规则。
- 正式版采用 A 版的批量 UDP 收包和批量缓冲复用，关闭 A/B 测试使用的收包、视频和输入诊断。
- 程序内部、加载器 NACP 和构建清单均使用 `0.4.7beta`，内部项目版本为 `0.4.7`。
- 下次正式交付使用 `0.4.8beta`。同一次发布重复编译不递增，见项目 `AGENTS.md`。

## 本机重新构建

在项目根目录执行：

```powershell
./scripts/build-720desk.ps1 -Jobs 6
```

若需要重新提取本地认证材料：

```powershell
./scripts/build-720desk.ps1 -Apk '../uuremote TV 3.5.0 APK.apk' -Jobs 6
```

带 `-Apk` 的入口也会先恢复完整图标。提取使用本机 Python 3.11，以及只安装在 `.tools/image-libs` 的 Pillow 13.0.0 和 resvg-py 0.5.0：

```powershell
python -m pip --isolated install --target .tools/image-libs -r scripts/ui-assets-requirements.txt
py -3.11 scripts/extract_ui_assets.py '../uuremote TV 3.5.0 APK.apk' --output .tools/ui-tv
```

提取脚本包含 19 项明确映射：优先使用原 PNG，其他原 VectorDrawable 按原路径、颜色和透明度栅格化。普通图片为 64×64 RGBA，手柄插图为 420×300。`.tools/ui-tv/source-manifest.json` 记录 APK 内来源及前后哈希，`icon-preview.png` 对照源图和打包像素。构建缺图或尺寸错误即中止，不静默切换为简化模式。

本次工具均放在 `.tools`：Python 3.14.0、CMake 3.31.10、Ninja 1.12.1、仓库锁定的 Switch SDK，以及原生测试用 MinGW GCC 16.2.0 编译器依赖子集。没有安装完整的桌面媒体 SDK。

Windows 嵌入式 Python 的 `python314._pth` 添加了 `../../scripts`，供构建清单导入相邻脚本。

依赖准备沿用 `fetch_deps.py`、`patch_deps.py` 和 `fetch_rbe_sources.py --download`，40 份覆盖文件、3016 个反馈依赖文件均按仓库锁核验。SDK 引导脚本移植上游 `0f4efec` 的“并行下载、串行解压”修正。

GPU 依赖采用仓库归档记录的源码，而非旧发行包：

| 项目 | 固定版本/提交 | 源码归档 SHA256 |
|---|---|---|
| deko3d | `373bfd43d8b2d805fa2eb7d406dbb823032df958` | `90df01ca2349c87643d05a5a066825dfb56f30b27d1b5a44af4fbb9519f5e0ae` |
| dekotools | `c15523cea963c04fad77a46f23c3a96d26a86ab9` | `bc2b67928377eb676704a0568f0ef17dc20b9846fd586f286dcd0aa507895f81` |

uam 使用官方 Windows 1.1.0-2 包，包 SHA256 为 `7765523b9912fd454bcbb1ccfb90d3569b7099d1bcb3ce5997bf31bd1d7c6858`。dekotools 的生成器使用 winflexbison 2.5.26，ZIP SHA256 为 `d6b348e63ef2a1101298ace92f70db4ce917af9ac85afd4e822bea9aa7f9e18a`。

本机 `.tools/build-dekotools.py` 和 `.tools/build-deko.py` 记录了实际生成、编译及安装命令。重新运行 `bootstrap_sdk.py` 会覆盖 deko3d 头文件，之后必须先重新运行这两个 GPU 构建脚本，再构建 NRO。工具链包均按原仓库锁校验，部分原生编译器包通过 MSYS2 镜像取得，未改变锁定哈希。

## 离线测试

40 项原生回归通过，包括协议、手柄、震动和帧提交。WebRTC 回环验证了真实 ICE 样本、保活刷新和关闭后清除读数。候选对统计测试覆盖事务匹配、重复应答、重传、路径切换和样本过期。资源校验和五项图标转换测试通过。本机测试细节见交付目录的构建记录。

```powershell
$env:PATH = "$PWD/.tools/native-sdk/mingw64/bin;" + $env:PATH
./.tools/host-tools/cmake/data/bin/cmake.exe --build build-core --target protocol_test bitrate_settings_test vibration_test vibration_output_test gamepad_input_test present_identity_test
./.tools/host-tools/cmake/data/bin/ctest.exe --test-dir build-core -R '^(protocol|bitrate_settings|vibration|vibration_output|gamepad_input|present_identity)$' --output-on-failure
py -3.11 tests/resource_manifest_test.py
py -3.11 tests/ui_asset_extraction_test.py
```

NRO 核验通过，实际打包 22 项菜单图片。程序含新 ICE RTT 和原有 SCTP RTT 代码，加载器版本和构建输入哈希已核对。资源哈希、版本、文件大小及 SHA256 见交付目录的构建清单和记录。

## 安装与真机验收

如果已安装本地 `0.4.6beta`，退出程序后替换 NRO 即可保留现有登录和配置。下面的干净安装步骤用于从上游旧版本首次迁移。

1. 在电脑备份旧的 SD 卡 `switch/UURemote-ns/` 文件夹。新建干净的同名文件夹，仅放入本次 `UURemote-ns.nro`，不要复制旧配置和登录缓存。
2. 按住 R 启动游戏，通过完整应用模式进入 hbmenu/sphaira，打开 YOUYOU 远程并重新登录。
3. 电脑先设为 1920×1080。连接后，在 Windows 显示设置检查桌面实际变为 1280×720；仅视频帧变为 720p 不算验收通过。
4. 与 `0.4.3beta` 对照，在双 Joy-Con、单 Joy-Con 和 Pro 手柄上检查左右方向、短撞击和持续震动，再检查第二玩家、关闭／弱／中／强、试听、离开菜单、失焦和断开重连。记录设备型号，确认退出效果后及时停震。
5. 用手柄和触屏切换「显示帧率」和「常驻网络信息」，确认四种开关组合各自正确。打开本地菜单时右上角浮层隐藏，返回画面时恢复。重启应用确认开关保存，断开并重连时确认重新采样。
6. 分别在掌机和 TV 模式查看右上角位置、灰底和白字的可读性，同时打开两个浮层时核对帧率和延迟读数。
7. 同一轮局域网串流记录电脑到 Switch 的 Ping、三个界面的 ICE RTT 及运行统计的 SCTP RTT。公网上分别抽查 P2P 和 TURN，核对网络延迟随当前连接通道更新。断开并重连时核对新样本。

构建和离线测试已完成。新 NRO 的局域网、公网 P2P 和 TURN 真机实测待安装后进行。
