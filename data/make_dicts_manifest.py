#!/usr/bin/env python3
"""把在线词库压成 .gz 并生成 dicts.json（CI dicts 工作流调用）。

用法: make_dicts_manifest.py <词库目录> <输出目录> <版本 YYYYMMDDHHMM> <显示用日期> <仓库 owner/name>
输出目录里得到 pinyin-<版本>.bin.gz 等三个文件和 dicts.json。格式见 tools/update_core.h ParseDictManifest。
"""
import gzip
import hashlib
import json
import os
import sys

FORMAT = 2  # dicts.json 清单格式：2 = 五笔含自动补充词（记录 flags），旧版客户端不认，不会换上


def main(src, out, version, label, repo):
    os.makedirs(out, exist_ok=True)
    files = []
    for name in ("pinyin.bin", "wubi86.bin", "s2t.bin"):
        raw = open(os.path.join(src, name), "rb").read()
        gz = gzip.compress(raw, compresslevel=9, mtime=0)
        asset = "%s-%s.bin.gz" % (name[:-4], version)
        open(os.path.join(out, asset), "wb").write(gz)
        files.append({
            "name": name,
            "url": "https://github.com/%s/releases/download/dicts/%s" % (repo, asset),
            "size": len(gz),
            "sha256": hashlib.sha256(gz).hexdigest(),
            "raw_size": len(raw),
            "raw_sha256": hashlib.sha256(raw).hexdigest(),
        })
    sources = open(os.path.join(src, "sources.txt"), encoding="utf-8").read().strip()
    manifest = {"version": version, "format": FORMAT, "label": label, "sources": sources, "files": files}
    with open(os.path.join(out, "dicts.json"), "w", encoding="utf-8") as f:
        json.dump(manifest, f, ensure_ascii=False, indent=1)
    for x in files:
        print("%-11s %9d -> %8d" % (x["name"], x["raw_size"], x["size"]))


if __name__ == "__main__":
    if len(sys.argv) != 6:
        print(__doc__)
        sys.exit(2)
    main(*sys.argv[1:])
