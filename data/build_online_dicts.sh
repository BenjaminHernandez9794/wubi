#!/usr/bin/env bash
# 编译在线词库（CI 的 dicts 工作流调用，本地也能跑）
#   用法: data/build_online_dicts.sh <白霜 rime-frost 目录> <极点 rime-wubi86-jidian 目录> <输出目录>
# 输出: pinyin.bin wubi86.bin s2t.bin，以及 sources.txt（上游版本，用来判断要不要重新发布）
set -euo pipefail
FROST=$1; JIDIAN=$2; OUT=$3
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$OUT"

# 白霜拼音：字表 + 基础/扩展词库 + 杂项（不收 41448 大字表、GB18030 生僻字、腾讯词向量、错音提示）
# --word-cost 20：白霜的权重尺度下，整句每个词的固定代价（用一组常用句子比较后选的，见 docs/design-v1.md）
PINYIN_SRC=(cn_dicts/8105 cn_dicts/base cn_dicts/ext cn_dicts/others)
args=()
for f in "${PINYIN_SRC[@]}"; do args+=("$FROST/$f.dict.yaml"); done
python3 "$HERE/compile_dict.py" pinyin --word-cost 20 "${args[@]}" "$OUT/pinyin.bin"
# 五笔：极点码表 + 白霜基础词库里极点没有的多字词（按 86 规则自动编码，同码排在极点原词之后）
python3 "$HERE/compile_dict.py" wubi --extra-words "$FROST/cn_dicts/base.dict.yaml" "$JIDIAN/wubi86_jidian.dict.yaml" "$OUT/wubi86.bin"
python3 "$HERE/compile_s2t.py" "$HERE/src/STCharacters.txt" "$HERE/src/STPhrases.txt" "$OUT/s2t.bin"

{
  echo "rime-frost $(git -C "$FROST" rev-parse HEAD)"
  echo "rime-wubi86-jidian $(git -C "$JIDIAN" rev-parse HEAD)"
  echo "pinyin-src ${PINYIN_SRC[*]} word-cost 20"
  echo "wubi-extra cn_dicts/base"
  echo "tools $(cat "$HERE/compile_dict.py" "$HERE/compile_s2t.py" "$HERE/src/STCharacters.txt" "$HERE/src/STPhrases.txt" | sha256sum | cut -c1-16)"
} > "$OUT/sources.txt"
cat "$OUT/sources.txt"
