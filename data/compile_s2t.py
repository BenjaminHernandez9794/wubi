#!/usr/bin/env python3
"""把 OpenCC 的简→繁词典编译成简入繁出用的二进制表（s2t.bin）。

用法:
    python3 compile_s2t.py src/STCharacters.txt src/STPhrases.txt out/s2t.bin

数据来自 OpenCC（Apache-2.0）：STCharacters 取每个字的第一个繁体写法，STPhrases 的词组优先。
二进制格式（小端）:
    header  "WBS2" u32 version u32 count u32 max_key_chars u32 str_offset u32 str_size (24 字节)
    record[count]  u32 key_off, u32 val_off, u16 key_len, u16 val_len, u32 reserved（16 字节，按 key 的 UTF-8 字节序排序）
    string pool
引擎做正向最长匹配，查不到的字原样输出。
"""
import struct
import sys


def load(path):
    out = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\r\n")
            if not line or line.startswith("#") or "\t" not in line:
                continue
            k, v = line.split("\t", 1)
            v = v.split(" ")[0]  # 一简多繁时取第一个（最常用）
            if k and v:
                out[k] = v
    return out


def main(argv):
    if len(argv) != 4:
        print(__doc__)
        return 2
    table = load(argv[1])
    table.update(load(argv[2]))
    # 没有变化的条目不需要存（单字），词组即使相同也要存，用来挡住逐字转换
    items = []
    for k, v in table.items():
        if len(k) == 1 and k == v:
            continue
        items.append((k.encode("utf-8"), v.encode("utf-8"), len(k)))
    items.sort(key=lambda t: t[0])
    pool = bytearray()
    recs = bytearray()
    for kb, vb, _ in items:
        ko = len(pool); pool += kb
        vo = len(pool); pool += vb
        recs += struct.pack("<IIHHI", ko, vo, len(kb), len(vb), 0)
    max_chars = max(n for _, _, n in items)
    str_off = 24 + len(recs)
    data = struct.pack("<4sIIIII", b"WBS2", 1, len(items), max_chars, str_off, len(pool)) + recs + pool
    with open(argv[3], "wb") as f:
        f.write(data)
    print("%s: %d entries, max %d chars, %d bytes" % (argv[3], len(items), max_chars, len(data)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
