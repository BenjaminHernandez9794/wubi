# 五笔输入法（Windows）设计方案 v1

## 1. 目标与范围
- 平台：Windows 10/11，x64 + x86（32 位程序也要能用），可选 ARM64
- 编码：86 版五笔（一/二/三级简码、全码、词组、z 键万能键）
- 五笔拼音混输：同一串输入同时查五笔和拼音，拼音候选附带五笔编码提示（反查学习）
- 第一版不做：云输入、手写、皮肤商店、多方案切换

## 2. 总体架构（自研，C++17 + TSF）
三层：
1. TSF 前端 DLL（WubiTip.dll，进程内 COM）：按键、组字串、候选窗、托盘语言栏
2. 输入引擎静态库（libengine，与 Windows 无关，可在 Linux 上单测）：码表查询、拼音切分、候选合并排序、造词
3. 配置程序（Settings.exe）+ 安装包

### 2.1 TSF 前端
- 接口：ITfTextInputProcessorEx、ITfKeyEventSink、ITfThreadMgrEventSink、ITfCompositionSink、ITfDisplayAttributeProvider、ITfCandidateListUIElement（全屏游戏/UIless 模式）
- 注册：ITfInputProcessorProfileMgr::RegisterProfile，LANGID 0x0804（简体中文）
- 类别：GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT（UWP/开始菜单/Edge）、SYSTRAYSUPPORT、UIELEMENTENABLED、SECUREMODE
- 候选窗：Win32 分层窗口 + Direct2D/DirectWrite，Per-Monitor DPI v2，位置用 ITfContextView::GetTextExt 跟随光标
- 沙盒兼容：DLL 与词库目录加 “ALL APPLICATION PACKAGES” 读权限，否则 UWP 应用里打不出字
- 密码框/安全桌面：自动切英文，不记录输入

### 2.2 引擎
- 五笔码表：编译成二进制（排序数组 + 前缀索引），内存映射（mmap）只读共享，多个进程不重复占内存
- 拼音：音节切分（含歧义如 xian / xi'an）→ 全拼、简拼、混合简拼查词；第一版按词频，后续可加二元语法整句
- 混输判定规则：
  - 输入 ≤4 码：五笔精确匹配排最前 → 五笔逐码提示 → 拼音候选
  - 输入 >4 码或含五笔不可能的组合：只走拼音
  - 拼音候选后面显示灰色五笔编码，帮助记码
- 上屏规则（可配置）：
  - 四码唯一自动上屏
  - 五码顶字：纯五笔模式默认开；混输模式下仅当输入串无法作为拼音前缀时才顶字，避免打断拼音
  - 空格上屏首选，; ' 选二三候选，数字选 1–9
  - 空码提示（不自动清空，可配置）
- 词组：按 86 规则自动生成二字/三字/多字词编码；用户造词（Ctrl+= 或连续上屏自动造词，可关）
- 词频：五笔候选默认固定码位不调频（五笔用户靠肌肉记忆），拼音候选调频
- 字符集过滤：GB2312 / GBK / 全部（CJK 扩展区）

### 2.3 数据与词库
- 86 五笔码表：采用开源可再分发的表（如 RIME 社区 wubi86 词库，许可证需逐一核对）
- 拼音词库：开源词频表（如 rime-essay / libpinyin 数据），同样核对许可证
- 构建时用 Python 脚本把文本码表编译成二进制，打包进安装程序
- 用户数据：%AppData%\WubiIME\（用户词库、配置 config.json）；写入时加文件锁，多进程安全

### 2.4 交互与快捷键
- Shift 中英切换、Ctrl+. 中英标点、Shift+Space 全半角
- 翻页：- = 和 , .
- z 键：万能键（代替任意一码）
- 候选数 5–9 可调，横排/竖排
- 托盘/语言栏菜单：模式切换（纯五笔/混输/纯拼音）、设置

## 3. 工程结构
```
wubi-ime/
  engine/        引擎（纯 C++，含单元测试）
  tip/           TSF 前端 DLL
  settings/      配置程序
  data/          码表源文件 + 编译脚本
  installer/     Inno Setup 或 WiX 脚本
  .github/workflows/  Windows 构建（x64/x86）
```
- 构建：CMake + MSVC；GitHub Actions 的 Windows 机器自动编译出安装包
- 安装：注册 DLL（x64 与 x86 各一份），卸载时反注册；建议代码签名，否则部分程序/杀软可能拦截

## 4. 分阶段
1. 引擎 + 码表编译 + 命令行测试工具（输入编码看候选）
2. TSF 前端最小可用：能在记事本里打出五笔
3. 候选窗美化、DPI、UWP/浏览器/游戏兼容
4. 拼音混输、反查提示、造词、用户词库
5. 配置程序、安装包、签名

## 5. 风险
- 测试必须在真实 Windows 上做（TSF 无法在 Linux 模拟）
- 词库许可证：只用可再分发的数据
- 个别程序（老游戏、管理员权限程序）兼容性需逐个验证

## 备选路线
基于 RIME（小狼毫 Weasel）定制一个五笔86+拼音混输方案：几天可用，但定制深度受限于 RIME。

## 附：第二阶段实现记录（2026-12-08）

- UI 按 `design/ui-v1`（清新薄荷风）实现：分层窗口（WS_EX_LAYERED | NOACTIVATE | TOPMOST），Direct2D DC 渲染目标画到 32 位 DIB，再 UpdateLayeredWindow，按显示器 DPI 缩放；阴影用多层渐淡圆角矩形近似。
- 组字：ITfContextComposition 组字 + 自定义显示属性（薄荷色点线下划线）；按键回调里同步编辑会话，鼠标点击/托盘切换走异步会话。
- 中英：单按 Shift 切换（组字中编码原样上屏），与系统 GUID_COMPARTMENT_KEYBOARD_OPENCLOSE 同步。
- 快捷键（变更）：Ctrl+Shift+1/2/3 切模式、Ctrl+. 中英文标点、Shift+空格 全/半角。
- 方向键（变更）：横排 ←→ 移高亮、↑↓ 翻页；竖排相反。
- 托盘：GUID_LBI_INPUTMODE 按钮，动态绘制图标（五/混/拼/英），右键菜单。
- 设置存 HKCU\Software\WubiIME（Mode、ChinesePunct、FullShape、Vertical、PageSize、FontSize、Theme）。
- 引擎新增 WouldHandle()（OnTestKeyDown 不改状态地判断是否吃键）、TakeRawInput()。
- 延后：悬浮状态条与切换提示、设置程序、UIless 模式（全屏游戏）。

### 2026-12-08 v0.2.1 调整
- 中英状态以用户的切换为准，切换输入框时恢复（应对 Edge 地址栏等改动系统开关）
- 英文状态下全角对字母数字生效
- 纯拼音模式也显示五笔编码
- 候选窗挂在文档窗口下，兼容开始菜单搜索等沉浸式窗口

### 2026-12-08 第三阶段第一批
- 用户词库：%APPDATA%\WubiIME\user_dict.txt（文字/五笔码/拼音串/次数），多进程共享，保存时与磁盘合并；拼音整句、分段选词自动造词；拼音默认调频，五笔默认固定码位
- 切换提示：光标旁 0.9 秒；悬浮状态条默认关，托盘菜单或设置里打开，位置存注册表
- 设置程序 wubi_settings.exe：常规 / 外观 / 用户词库 / 快捷键与快捷输入 / 关于；TSF 通过注册表键修改时间发现设置变化
- v0.3.1 设置程序改版（设计稿 docs/design/settings-v1.png）：与候选窗同一套薄荷配色，Direct2D 自绘；左侧竖向导航，设置分组放进圆角卡片，开关/分段按钮/步进器；改动即时保存，底部只留“恢复默认”和“完成”；外观页有候选窗实时预览；跟随系统深色模式（标题栏同步变深）

### 2026-12-08 第三阶段第二、三批
- z 临时拼音只在纯五笔模式生效（混输下 z 开头本来就是拼音）；zv 引导符号和数字，数字键在 zv 数字模式下是输入
- 智能标点：引擎记录最后一个字符（含交给应用的按键），数字后的 . , : 不转换；换输入框清空引号配对
- 输入范围：OnSetFocus 时异步读 GUID_PROP_INPUTSCOPE（先 GetAppProperty 再 GetProperty），密码/邮箱/数字/电话/文件名临时英文；网址栏默认不切（设置可开）
- 整句：DP，score = Σ(log(weight+1) − 16)
- UIless：CandidateListUI 只报告当前页；BeginUIElement 返回 show=FALSE 时不显示候选窗
- 安装包：NSIS（Linux 上 makensis 生成），CI 的 package 作业产出 wubi-ime-setup-<版本>.exe

### 2026-12-09 简入繁出（v0.4.0）
- 用户要求加繁体输入，确认为“简入繁出”、通用繁体（不做台湾/香港用字）
- 数据：OpenCC STCharacters + STPhrases（Apache-2.0），`data/compile_s2t.py` → `s2t.bin`（排序键值表，内存映射，可选文件）
- 引擎 `wubi::S2T` 正向最长匹配（最长 12 字）；`Config::traditional` 开启后，`BuildContext` 只把显示用的候选和 preedit 转繁体，`ProcessKey`/`SelectOnPage`/`TakeRawInput` 转上屏文本；内部候选、用户词库、调频保持简体
- 前端：Ctrl+Shift+F、托盘菜单“简入繁出”、设置页常规卡片开关，注册表值 `Traditional`

### 2026-12-09 在线自动更新（v0.5.0）
- 用户要求：默认每天自动检查 GitHub Releases，可关闭，可配 GitHub 镜像；有更新弹窗询问。仓库已改为公开。
- 独立程序 `tools/wubi_update.cpp`（不放进 TSF DLL，避免在每个进程里联网）；平台无关部分在 `tools/update_core.h`（版本比较、镜像拼接、JSON 解析，单测覆盖）
- CI 发版额外上传 latest.json（version/url/size/sha256/notes），镜像通常只转发 github.com 文件，所以优先读它，API 作后备
- 安装：下载→校验→runas 静默安装；安装程序 taskkill 旧进程、写 Run 项、用 explorer 降权重新启动常驻进程

### 2026-12-17 在线词库（v0.6.0）
- 用户问有没有免费开源词库并在线更新；确认拼音换白霜拼音（rime-frost，GPL-3.0，雾凇拼音的带词频分支），词库后台静默更新
- GPL 词库不打进安装包（安装包仍带 Apache-2.0 的 pinyin_simp 作内置词库），单独发布在固定标签 `dicts` 的预发布，附各上游许可证全文和上游 commit
- 选表：8105 字表 + base + ext + others（约 61.6 万条，29 MB，gzip 后 11 MB）；不收 41448/GB18030 生僻字、腾讯词向量、细胞词库、错音提示
- 整句代价：白霜权重尺度更大，比较 8/12/16/18/20/22 后选 20（“三点钟开会”“把程序发布了上去”正确，“最近在学习”不被破坏），写进 .bin 文件头 reserved[0]（×100）
- 存放：%LOCALAPPDATA%\WubiIME\dicts\<版本>（每个用户自己的，更新程序以普通权限就能写；给应用容器读权限），HKCU DictDir 指向当前版本；版本目录不覆盖，避免替换正被映射的文件
- 热替换：DLL 在注册表时间戳变化时检查 DictDir，不组字时重新加载；Engine::Load 改为先验证再替换
