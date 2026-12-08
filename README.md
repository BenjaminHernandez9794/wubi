# 五笔输入法（Windows，86 版，五笔拼音混输）

当前进度：
- 第一阶段：输入引擎 + 码表编译 + 命令行测试工具（已完成）
- 第二阶段：TSF 前端 DLL（已在 Win10 真机测试）——候选窗按 `design/ui-v1` 清新薄荷风绘制
- **第三阶段 第一批：用户词库（自动造词、手动造词、调频、导入导出）、切换提示、悬浮状态条、设置程序（已完成）**
- 第三阶段 第二批：z 键临时拼音、智能标点、快捷输入（日期时间、符号、大写金额）、输入框类型感知
- 第三阶段 第三批：UIless（全屏游戏）、更好的拼音整句、正式安装包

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
tools/wubi_settings.cpp   设置程序 wubi_settings.exe（常规 / 外观 / 用户词库 / 关于）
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

## 安装（第二阶段）

1. 从 Actions 的 `wubi-ime-windows` 产物下载（含 x64、x86 两个 DLL、data、安装脚本），解压
2. 双击 `install.bat`（会请求管理员权限），装到 `C:\Program Files\WubiIME`，并分别注册 64 位和 32 位 DLL
3. 设置 → 时间和语言 → 语言和区域 → 中文(简体) → 语言选项 → 键盘，确认有“五笔拼音混输”
4. Win+空格 切换过去；已经打开的程序要重启才会加载
5. 卸载：双击 `uninstall.bat`

## 按键（TSF 前端）

| 按键 | 作用 |
|---|---|
| 单按 Shift | 中/英切换；组字中切换会把编码原样上屏 |
| Ctrl+Shift+1 / 2 / 3 | 纯五笔 / 五笔拼音混输 / 纯拼音 |
| Ctrl+. | 中/英文标点 |
| Shift+空格 | 全/半角 |
| 横排：← → 移动高亮，↑ ↓ 翻页；竖排：↑ ↓ 移动高亮，← → 翻页 | |
| 鼠标 | 点候选上屏，点 ‹ › 翻页 |
| 托盘图标 | 左键中/英，右键菜单：模式、中文标点、全角、候选竖排 |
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
- 编译后：wubi86.bin ≈ 3.1 MB，pinyin.bin ≈ 2.3 MB，内存映射加载，多进程共享

## 已知限制（后续阶段处理）

- 已在 Win10 真机测试（记事本、Edge、开始菜单搜索），见 docs/test-v0.2.md；悬浮状态条、切换提示、设置程序、UIless（全屏游戏）留到后续阶段
- 未签名：部分安全软件可能拦截注册；装在 Program Files 以外时需给 ALL APPLICATION PACKAGES 读权限，UWP/搜索框才能加载

- 整句是贪心最长词，没有语言模型，长句质量一般
- 还没有用户词库、调频、造词入口（编码规则已就绪）
- 标点不做智能判断（数字后的 `.` 仍会变成 。）
