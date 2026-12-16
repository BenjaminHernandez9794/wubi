#!/usr/bin/env python3
"""把 Rime 格式的文本码表编译成输入法引擎使用的二进制词典（.bin）。

用法:
    python3 compile_dict.py wubi   src/wubi86_jidian.dict.yaml  out/wubi86.bin
    python3 compile_dict.py pinyin src/pinyin_simp.dict.yaml    out/pinyin.bin
    python3 compile_dict.py pinyin --word-cost 9 a.dict.yaml b.dict.yaml ... out/pinyin.bin
        多个源文件合并（同字同音取最大权重），用于在线词库（白霜拼音 cn_dicts/*）。
        --word-cost：整句动态规划里每个词的固定代价，写进文件头（0 = 引擎默认 16）。

二进制格式（小端，详见 engine/src/dict.cpp 中的 FileHeader / RawRecord）:
    FileHeader (64 字节)
    RawRecord[rec_count]    每条 24 字节，按 key 排序
    string pool             所有 UTF-8 / ASCII 字符串，去重
    reverse index u32[]     （仅五笔）按 text 字节序排序的记录号，每个 text 取最长编码
    syllables               （仅拼音）'\n' 分隔的音节表

五笔: key = 编码 (a-y, 1-4 码)，aux 为空；同码内按权重降序、原顺序稳定排序。
拼音: key = 各音节首字母 (如 "zg")，aux = 全拼 (如 "zhong guo")；同 key 内按权重降序。
charset: 0 = GB2312 内, 1 = GBK 内, 2 = 超出 GBK。
"""
import re
import struct
import sys

MAGIC = b"WBIM"
VERSION = 1
KIND_WUBI = 1
KIND_PINYIN = 2

HEADER_FMT = "<4sIIIIIIIIIIIIIII"   # 4 + 15*4 = 64 bytes
RECORD_FMT = "<IIIIHBBB3x"          # 24 bytes
assert struct.calcsize(HEADER_FMT) == 64
assert struct.calcsize(RECORD_FMT) == 24

WUBI_CODE_RE = re.compile(r"^[a-z]{1,4}$")
PINYIN_SYL_RE = re.compile(r"^[a-z]{1,6}$")


def charset_of(text):
    try:
        text.encode("gb2312")
        return 0
    except UnicodeEncodeError:
        pass
    try:
        text.encode("gbk")
        return 1
    except UnicodeEncodeError:
        return 2


def read_body(path):
    """返回 '...' 之后的数据行（已按 tab 分列），跳过注释和空行。"""
    in_body = False
    with open(path, encoding="utf-8") as f:
        for raw in f:
            line = raw.rstrip("\n").rstrip("\r")
            if not in_body:
                if line.strip() == "...":
                    in_body = True
                continue
            if not line or line.startswith("#"):
                continue
            yield line.split("\t")


def load_wubi(path):
    rows = []
    for order, cols in enumerate(read_body(path)):
        if len(cols) < 2:
            continue
        text, code = cols[0], cols[1].strip()
        if not text.strip() or not WUBI_CODE_RE.match(code):
            continue
        try:
            weight = int(cols[2]) if len(cols) > 2 and cols[2].strip() else 0
        except ValueError:
            weight = 0
        rows.append((code, text, "", weight, order))
    # 码表顺序即用户熟悉的码位：同码按权重降序，权重相同保持原顺序
    rows.sort(key=lambda r: (r[0], -r[3], r[4]))
    return rows


def load_pinyin(paths):
    if isinstance(paths, str):
        paths = [paths]
    best = {}       # (text, syllables) -> [weight, order]
    syllables = set()
    order = 0
    for path in paths:
      for cols in read_body(path):
        order += 1
        if len(cols) < 2:
            continue
        text, code = cols[0], cols[1].strip()
        syls = code.split()
        if not text.strip() or not syls or not all(PINYIN_SYL_RE.match(s) for s in syls):
            continue
        if len(cols) > 3 and cols[3].strip():
            continue        # 第 4 列是错音提示（白霜 corrections），不收
        if len(syls) == 1:
            syllables.add(syls[0])
        try:
            weight = int(cols[2]) if len(cols) > 2 and cols[2].strip() else 0
        except ValueError:
            weight = 0
        k = (text, " ".join(syls))
        if k in best:
            best[k][0] = max(best[k][0], weight)
        else:
            best[k] = [weight, order]
    rows = [("".join(s[0] for s in aux.split()), text, aux, w, o) for (text, aux), (w, o) in best.items()]
    rows.sort(key=lambda r: (r[0], -r[3], r[4]))
    return rows, sorted(syllables)


def build(kind, rows, syllables=None, word_cost=0):
    pool = bytearray()
    offsets = {}

    def intern(s):
        b = s.encode("utf-8")
        if b not in offsets:
            offsets[b] = len(pool)
            pool.extend(b)
        return offsets[b], len(b)

    recs = bytearray()
    for key, text, aux, weight, _ in rows:
        ko, kl = intern(key)
        to, tl = intern(text)
        ao, al = intern(aux) if aux else (0, 0)
        if kl > 255 or al > 255 or tl > 65535:
            raise ValueError("entry too long: %r" % text)
        recs += struct.pack(RECORD_FMT, ko, to, ao, min(weight, 0xFFFFFFFF),
                            tl, kl, al, charset_of(text))

    rev = bytearray()
    rev_count = 0
    if kind == KIND_WUBI:
        best = {}
        for i, (key, text, _, _, _) in enumerate(rows):
            tb = text.encode("utf-8")
            # 每个字/词保留最长（全码）编码，长度相同取第一个
            if tb not in best or len(key) > len(rows[best[tb]][0]):
                best[tb] = i
        for tb in sorted(best):
            rev += struct.pack("<I", best[tb])
        rev_count = len(best)

    syl = ("\n".join(syllables)).encode("ascii") if syllables else b""

    header_size = 64
    rec_offset = header_size
    str_offset = rec_offset + len(recs)
    rev_offset = str_offset + len(pool)
    rev_offset += (-rev_offset) % 4
    syl_offset = rev_offset + len(rev)

    out = bytearray()
    out += struct.pack(HEADER_FMT, MAGIC, VERSION, kind, len(rows),
                       rec_offset, str_offset, len(pool),
                       rev_count, rev_offset, syl_offset, len(syl),
                       int(round(word_cost * 100)), 0, 0, 0, 0)   # 第 12 个字段：词代价 ×100
    out += recs
    out += pool
    out += b"\0" * (rev_offset - len(out))
    out += rev
    out += syl
    return bytes(out)


def main(argv):
    argv = list(argv)
    word_cost = 0.0
    if "--word-cost" in argv:
        i = argv.index("--word-cost")
        word_cost = float(argv[i + 1])
        del argv[i:i + 2]
    if len(argv) < 4 or argv[1] not in ("wubi", "pinyin") or (argv[1] == "wubi" and len(argv) != 4):
        print(__doc__)
        return 2
    kind, srcs, dst = argv[1], argv[2:-1], argv[-1]
    src = srcs[0]
    if kind == "wubi":
        rows = load_wubi(src)
        data = build(KIND_WUBI, rows)
        extra = ""
    else:
        rows, syls = load_pinyin(srcs)
        data = build(KIND_PINYIN, rows, syls, word_cost)
        extra = ", %d syllables" % len(syls)
    with open(dst, "wb") as f:
        f.write(data)
    print("%s: %d entries%s, %.1f KB -> %s" % (kind, len(rows), extra, len(data) / 1024, dst))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
