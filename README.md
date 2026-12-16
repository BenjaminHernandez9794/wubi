# 五笔输入法（Windows，86 版，五笔拼音混输）

当前进度：
- 第一阶段：输入引擎 + 码表编译 + 命令行测试工具（已完成）
- 第二阶段：TSF 前端 DLL（已在 Win10 真机测试）——候选窗按 `design/ui-v1` 清新薄荷风绘制
- 第三阶段（v0.3.0，已完成，已在 Win10 真机测试）：
  - 第一批：用户词库（自动造词、手动造词、调频、导入导出）、切换提示、悬浮状态条、设置程序
  - 第二批：z 键临时拼音、智能标点、快捷输入（日期时间、符号、数字大写）、输入框类型感知
  - 第三批：UIless 候选接口（全屏游戏）、动态规划拼音整句、NSIS 安装包

## 目录

```
CMakeLists.txt
data/
  compile_dict.py         码表编译器：Rime 文本码表 -> 二进制 .bin
  src/                    码表源文件及许可证
engine/
  include/wubi/*.h        引擎公开接口（dict / pinyin / encoder / engine / user_dict）
  src/*.cpp               实现（与平台无关，Windows 用 CreateFileMapping，其他用 mmap）
tsf/                      Windows TSF 前端（wubi_tsf.dll）
  text_service.*          文本服务：按键→引擎→组字/上屏，中英切换，快捷键
  candidate_window.*      候选窗：分层窗口 + Direct2D/DirectWrite，浅色/深色，横排/竖排
  langbar.*               托盘“输入模式”按钮（中/英、模式菜单）与动态图标
  display_attribute.*     组字串薄荷色点线下划线
  register.cpp            regsvr32 注册（COM + 输入法配置 + 类别）
  settings.*              设置（HKCU\Software\WubiIME），TSF 和设置程序共用
  status_window.*         悬浮状态条（可拖动，点击切换）+ 切换提示
  tsf_compat.h            补齐 mingw 头文件缺的 TSF 接口
installer/                install.bat / uninstall.bat（PowerShell，需管理员）
tools/wubi_cli.cpp        命令行测试工具
tools/wubi_settings.cpp   设置程序 wubi_settings.exe（Direct2D 自绘薄荷风：常规 / 外观 / 用户词库 / 快捷键与快捷输入 / 关于，设计稿 docs/design/settings-v1.png）
tools/tsf_preview.cpp     候选窗渲染预览（输出 BMP，调试 UI 用）
tests/engine_tests.cpp    单元测试
.github/workflows/build.yml  Windows (MSVC x64/x86) 自动构建
```

## 构建

需要 CMake ≥ 3.16、C++17 编译器、Python 3（编译码表）。

Windows（VS 2022 开发者命令行）：
```
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release
build\Release\wubi_cli.exe --data build\data
```

Linux / macOS：
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
./build/engine_tests build/data
./build/wubi_cli --data build/data
```

## 安装

推荐：从 GitHub Releases 下载 `wubi-ime-setup-<版本>.exe`，双击安装（需要管理员权限，可选安装目录，默认 `C:\Program Files\WubiIME`）。

输入法 DLL 固定装在系统目录：64 位 `C:\Windows\System32\IME\WubiIME\wubi_tsf.dll`，32 位 `C:\Windows\SysWOW64\IME\WubiIME\wubi_tsf.dll`（v0.5.1 起；CS2 等开启 Trusted Mode 的游戏只加载系统目录里的输入法）。词库、设置程序、更新程序仍在安装目录，DLL 通过 `HKLM\Software\WubiIME\InstallDir` 找到它们。

- 安装程序会注册 64 位和 32 位 DLL、给 UWP/搜索框读权限、在开始菜单放“五笔拼音混输 设置”、在“应用和功能”里登记卸载项
- 升级直接运行新版安装程序即可：正被程序占用的旧 DLL 会改名，重启后删除；已打开的程序重启后用上新版。从 0.5.0 及以前升级时，安装目录下旧的 `x64\`、`x86\` DLL 会被清掉
- 静默安装：`wubi-ime-setup-x.y.z.exe /S /D=C:\路径`（`/D` 必须放最后，不加引号）
- 卸载：应用和功能 → 五笔拼音混输；用户词库和设置会保留
- 设置 → 时间和语言 → 语言和区域 → 中文(简体) → 语言选项 → 键盘，确认有“五笔拼音混输”，Win+空格 切换
- 安装程序没有代码签名，SmartScreen 可能提示“未知发布者”，点“更多信息 → 仍要运行”

也可以用压缩包里的 `install.bat` / `uninstall.bat`（PowerShell 脚本，DLL 装到 System32\IME\WubiIME，其余装到 Program Files）。

## 按键（TSF 前端）

| 按键 | 作用 |
|---|---|
| 单按 Shift | 中/英切换；组字中切换会把编码原样上屏 |
| Ctrl+Shift+1 / 2 / 3 | 纯五笔 / 五笔拼音混输 / 纯拼音 |
| Ctrl+. | 中/英文标点 |
| Shift+空格 | 全/半角 |
| Ctrl+Shift+F | 简入繁出（简体编码照常打，候选和上屏是繁体） |
| 横排：← → 移动高亮，↑ ↓ 翻页；竖排：↑ ↓ 移动高亮，← → 翻页 | |
| 鼠标 | 点候选上屏，点 ‹ › 翻页 |
| 托盘图标 | 左键中/英，右键菜单：模式、中文标点、全角、简入繁出、候选竖排、状态条、设置和词库 |
| 中英状态 | 记住用户用 Shift/托盘选的状态，切换输入框时恢复（应用把开关关掉也不影响下一个输入框） |
| Caps Lock | 大写字母直接输出 |

## 用户词库与设置

- 词库文件：`%APPDATA%\WubiIME\user_dict.txt`（UTF-8，`文字<Tab>五笔编码<Tab>拼音输入<Tab>次数`），所有程序共享，改动会自动同步
- 自动造词：拼音整句候选、分段选词拼出的词，会记下拼音输入串和按 86 版规则生成的五笔编码，下次排第一
- 调频：拼音候选按使用次数排（默认开）；五笔候选默认保持固定码位，可在设置里打开
- 手动造词、删除、导入（“文字 编码”或只写文字）、导出、清空：托盘右键 → 设置和词库…
- 设置改完立即生效（输入法在下次按键或切换输入框时读取），不用重启程序
- 托盘右键可打开“显示状态条”；状态条可拖动，点“中/英”“全/半”“。/.”“五/混/拼”切换，右键弹出菜单
- 切换中英、模式、标点、全半角时，光标旁会短暂提示（可在设置里关掉）

## 简入繁出

- Ctrl+Shift+F、托盘菜单或设置页“常规”里打开；候选和上屏都是繁体，打法不变（五笔、拼音照常用简体编码）
- 按 OpenCC 词组正向最长匹配转换，一简多繁按词区分：头发→頭髮、发展→發展、皇后→皇后、后来→後來；词典里没有的单字取最常用写法
- 词库、造词、调频仍按简体记录，开关繁体不影响词库
- 字形为 OpenCC 通用繁体（不做台湾/香港用字转换）

## 在线更新

- `wubi_update.exe`：安装程序把它写进 `HKLM\...\Run`，登录时后台启动；每小时看一次，距上次成功检查满 24 小时且设置里开着“每天自动检查更新”就联网检查
- 检查顺序：`https://github.com/BenjaminHernandez9794/wubi/releases/latest/download/latest.json`（CI 发版时生成，可走镜像）→ 失败再直连 GitHub API `/releases/latest`
- 有新版弹窗（立即更新 / 以后再说 / 跳过这个版本）→ 下载到 %TEMP% → 核对大小和 SHA256 → `runas` 运行 `setup.exe /S /D=安装目录`；安装程序结束旧的 wubi_update/wubi_settings，装完以普通权限重新启动 wubi_update，提示“已更新”
- `wubi_update.exe --check`：手动检查（设置 → 关于 → 立即检查、托盘菜单“检查更新…”）
- 镜像：设置 → 关于 → GitHub 镜像，填前缀（如 `https://ghfast.top/`），实际请求为 前缀 + 原始 GitHub 地址
- 注册表（HKCU\Software\WubiIME）：AutoUpdate、UpdateMirror、LastUpdateCheck、SkipVersion、UpdatePending

## 在线词库

- 词库不打进安装包，单独发布在固定的预发布 `dicts`（不会成为 releases/latest）：`https://github.com/BenjaminHernandez9794/wubi/releases/download/dicts/dicts.json`
- 内容：白霜拼音 rime-frost（`cn_dicts/8105 base ext others`，GPL-3.0）编成 pinyin.bin，极点五笔 86（MIT）编成 wubi86.bin，OpenCC（Apache-2.0）编成 s2t.bin；各自 gzip，dicts.json 记录每个文件压缩前后的大小和 SHA256
- CI：`.github/workflows/dicts.yml` 每周一（北京时间 03:00）拉上游，`data/build_online_dicts.sh` 编译、`data/make_dicts_manifest.py` 打包；上游和编译脚本都没变就不发布，可手动 workflow_dispatch（force 强制发布）
- 白霜的权重尺度和 pinyin_simp 不同，整句每词代价写在 .bin 文件头（`compile_dict.py --word-cost 20`），旧版引擎会忽略
- 更新程序：`wubi_update.exe` 常驻时每 24 小时检查（设置“每天自动更新词库”，注册表 AutoDictUpdate，默认开）；`--dicts` 只更新词库，`--check` 时也会顺便更新；还没有在线词库时每小时重试，每个文件重试 3 次，已校验的文件保留在 `<版本>.part` 下次续上。下载（可走镜像，失败直连）→ 核对 .gz 的大小和 SHA256 → 解压（zlib 的 puff，`third_party/puff`）→ 核对解压后的 SHA256 → 试加载 → 放到 `%LOCALAPPDATA%\WubiIME\dicts\<版本>` 并给 ALL APPLICATION PACKAGES 读权限 → 写 HKCU `DictDir`/`DictVersion`/`DictLabel`/`LastDictCheck`；失败原因写 `DictLastError`
- 输入法 DLL：启动时优先用 `DictDir`；注册表变了就在不组字的时候换上新词库（`Engine::Load` 先在临时对象里验证，失败保留旧词库）；只保留当前和上一版目录
- 卸载时删除当前用户的在线词库目录和 DictDir 等值

## 快捷输入与智能处理

| 输入 | 结果 |
|---|---|
| `z` + 拼音（纯五笔模式） | 临时拼音，候选后显示五笔编码，可分段选词 |
| `rq` / `sj` / `xq` | 日期（2026年12月8日、2026-12-08…）/ 时间 / 星期 |
| `zv` | 符号类别：bd 标点、dw 单位、jt 箭头、py 拼音、ss 上下标、sx 数学、tx 图形、xh 序号、xl 希腊 |
| `zv` + 数字 | 中文数字、大写金额、千分位（`zv1234.5` → 一千二百三十四点五 / 壹仟贰佰叁拾肆元伍角 / 1,234.5）；数字是输入，用空格、`;`、`'` 或鼠标选 |
| 数字后的 `.` `,` `:` | 保持英文（3.14、1,000、12:30） |
| 密码、邮箱、数字、电话输入框 | 自动切英文，离开后恢复；网址栏可在设置里打开 |

- 拼音整句用动态规划（词频对数 − 每词固定代价）选分词，比原来的“最长词”更准，例如 wojintianhenmang → 我今天很忙
- UIless：实现了 ITfCandidateListUIElementBehavior，全屏游戏等程序可以关掉我们的候选窗、自己画候选

## 命令行工具

```
wubi_cli [--data 目录] [--mode wubi|mixed|pinyin] [--page N] [-c 命令]...
  q <编码>       列出全部候选：五=五笔  提=逐码提示  拼=拼音  句=整句
  k <按键串>     模拟逐键输入，<sp> <cr> <bs> <esc> <up> <down> <pgup> <pgdn>
  enc <词>       计算 86 五笔词组编码
  rev <字或词>   反查五笔编码
  mode wubi|mixed|pinyin
  reset
```

示例：
```
> q khlg          中国 跨国 跑车
> q women         我们(trwu) 我(trnt) ...     拼音候选带五笔编码
> k nihao,shijie. 上屏: 你好，世界。
> enc 输入法       ltif
```

## 引擎规则（已实现）

| 规则 | 说明 |
|---|---|
| 候选顺序（混输） | 五笔精确匹配 → 拼音 → 五笔逐码提示；同一文字只出现一次，五笔码位优先 |
| 何时查拼音 | 纯拼音模式总是查；混输时：超过 4 码、含 `'`，或 ≥2 码且能切成“完整音节 + 末尾音节前缀” |
| 四码唯一自动上屏 | 精确候选只有 1 个且没有拼音候选时上屏（可关） |
| 五码顶字 | 第 5 码时首选上屏、开始新字；混输下若加上这一码仍像拼音（如 wome→women）则不顶字（可关） |
| z 万能键 | z 代替任意一码，如 `kzlg` 出 中国、吴国… |
| 拼音 | 全拼、简拼（zg）、混合简拼（zhongg）、`'` 分隔（xi'an）、末音节前缀（wome→我们）、整句（贪心最长词）、分段选字 |
| 选字 | 空格首选；数字 1–9；`;` 第二个；`'` 第三个（仅纯五笔，混输/拼音下 `'` 是分隔符） |
| 翻页 | `-` `=`、PageUp/PageDown、↑↓ 移动高亮；`,` `.` 翻页默认关（开了就不能直接打标点顶屏） |
| 标点 | 组字时打标点：首选上屏 + 中文标点；成对引号自动交替 |
| 其他 | 回车上屏编码；Esc 清空；退格可撤销分段选字；全角（英文状态下字母数字也转全角）；纯拼音和混输的拼音候选都带五笔编码；字符集过滤 GB2312/GBK/全部（默认 GBK） |
| 造词编码 | 二字 AaAbBaBb、三字 AaBaCaCb、四字以上 AaBaCaZa |

## 词典数据与许可证

- 五笔：KyleBing/rime-wubi86-jidian 的 `wubi86_jidian.dict.yaml`（MIT，见 `data/src/LICENSE.wubi86_jidian`），约 8.9 万条
- 拼音：rime/rime-pinyin-simp 的 `pinyin_simp.dict.yaml`（Apache-2.0，见 `data/src/LICENSE.pinyin_simp`），约 6.5 万条
- 简繁转换：BYVoid/OpenCC 的 `STCharacters.txt` + `STPhrases.txt`（Apache-2.0，见 `data/src/LICENSE.opencc`），`data/compile_s2t.py` 编译成 s2t.bin（约 5.3 万条，1.8 MB）
- 编译后：wubi86.bin ≈ 3.1 MB，pinyin.bin ≈ 2.3 MB，内存映射加载，多进程共享
- 在线词库（不在安装包里，见“在线词库”）：拼音用 gaboolic/rime-frost 白霜拼音（GPL-3.0），约 61.6 万条，pinyin.bin ≈ 29 MB
- gzip 解压：zlib 的 puff（`third_party/puff`，zlib 许可）

## 已知限制（后续阶段处理）

- 已在 Win10 真机测试（记事本、Edge、开始菜单搜索），见 docs/test-v0.2.md、docs/test-v0.3.md；UIless 接口还没有在真实全屏游戏里验证
- 未签名：部分安全软件可能拦截注册；CS2 的 Trusted Mode 除了要求 DLL 在系统目录，还要求有代码签名，所以未签名版本在 CS2 里仍可能切不出来（启动项加 `-allow_third_party_software` 可放行）；装在 Program Files 以外时需给 ALL APPLICATION PACKAGES 读权限，UWP/搜索框才能加载

- 整句只用词频（没有二元语言模型），长句仍可能选错个别字
