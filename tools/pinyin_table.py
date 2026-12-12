"""Regenerate the offline phonetic table from Unicode 17 Unihan.zip, kMandarin.
Source https://www.unicode.org/Public/17.0.0/ucd/Unihan.zip (Unicode License V3).
Use common GB2312 first level characters before infrequent candidates.
"""

import sys, zipfile, unicodedata as ud, re, collections
from pathlib import Path

chars = collections.defaultdict(list)
for line in zipfile.ZipFile(sys.argv[1]).read("Unihan_Readings.txt").decode().splitlines():
    if "\tkMandarin\t" not in line:
        continue
    code, field, py = line.split("\t")
    ch = chr(int(code[2:], 16))
    if not 0x4E00 <= ord(ch) <= 0x9FFF:
        continue
    try:
        key = int.from_bytes(ch.encode("gb2312"), "big")
    except UnicodeEncodeError:
        key = 70000 + ord(ch)
    for part in py.split():
        p = ud.normalize("NFD", part.lower()).replace("u\u0308", "v")
        p = re.sub("[^a-z]", "", p)
        if p and (key, ch) not in chars[p]:
            chars[p].append((key, ch))
freq = "的我你是了一在不人有和这中大为上个国到说们地也子时道出而要于就下得可会自来年看生对里天作小用去能着只成过多好没从都然还如事发面家想高长经与后头无样现行点心开关机关文件夹系统浏览器网页应用收藏新建桌设置深浅暗色亮壁纸中国你好世界拼音输入法搜索保存文字作品计划测试星辰折芒移动时间工具管理删除命名日历照片电脑下载视频音乐所有低是测试目录数据图像压缩包灯廊"
with (Path(__file__).resolve().parents[1] / "artwork/pinyin.tsv").open("w", encoding="utf-8") as f:
    for p, items in sorted(chars.items()):
        order = sorted(items, key=lambda it: freq.index(it[1]) if it[1] in freq else it[0])
        print(p, "".join(ch for _, ch in order), file=f, sep="\t")
