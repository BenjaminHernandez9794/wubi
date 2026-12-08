# 五笔输入法（Windows，86 版，五笔拼音混输）

当前进度：**第一阶段 —— 输入引擎 + 码表编译 + 命令行测试工具**（已完成）。
下一阶段：TSF 前端 DLL（在记事本里能打字）。

## 目录

```
CMakeLists.txt
data/
  compile_dict.py         码表编译器：Rime 文本码表 -> 二进制 .bin
  src/                    码表源文件及许可证
engine/
  include/wubi/*.h        引擎公开接口（dict / pinyin / encoder / engine）
  src/*.cpp               实现（与平台无关，Windows 用 CreateFileMapping，其他用 mmap）
tools/wubi_cli.cpp        命令行测试工具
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
| 其他 | 回车上屏编码；Esc 清空；退格可撤销分段选字；全角；字符集过滤 GB2312/GBK/全部（默认 GBK） |
| 造词编码 | 二字 AaAbBaBb、三字 AaBaCaCb、四字以上 AaBaCaZa |

## 词典数据与许可证

- 五笔：KyleBing/rime-wubi86-jidian 的 `wubi86_jidian.dict.yaml`（MIT，见 `data/src/LICENSE.wubi86_jidian`），约 8.9 万条
- 拼音：rime/rime-pinyin-simp 的 `pinyin_simp.dict.yaml`（Apache-2.0，见 `data/src/LICENSE.pinyin_simp`），约 6.5 万条
- 编译后：wubi86.bin ≈ 3.1 MB，pinyin.bin ≈ 2.3 MB，内存映射加载，多进程共享

## 已知限制（后续阶段处理）

- 整句是贪心最长词，没有语言模型，长句质量一般
- 还没有用户词库、调频、造词入口（编码规则已就绪）
- 标点不做智能判断（数字后的 `.` 仍会变成 。）
