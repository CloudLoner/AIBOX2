#!/usr/bin/env python3
"""
整理英语生词本 CSV 为 AIBOX 桌面单词学习版：
- 清洗/精简冗长词典释义为小屏易读格式
- 补全缺失释义（调用有道词典公开 JSON 接口）
- 挑选最简单易懂的短双语例句（优先简单词、适中长度 20~80 字符）
- 支持断点续传缓存，输出 UTF-8-BOM CSV：word,star,phonetic,meaning,example_en,example_cn
"""
import csv
import json
import os
import re
import sys
import time
import urllib.parse
import urllib.request
from concurrent.futures import ThreadPoolExecutor, as_completed

SRC_CSV = r"f:\WorkSpace\AIBOX2\生词本_2026-12-15.csv"
OUT_DIR = r"f:\WorkSpace\AIBOX2\desk-companion\dist\vocab"
OUT_CSV = os.path.join(OUT_DIR, "生词本_学习版.csv")
CACHE_JSON = r"f:\WorkSpace\AIBOX2\desk-companion\_pack-work\vocab_cache.json"

POS_RE = re.compile(r"\b(n\.|v\.|vt\.|vi\.|adj\.|adv\.|prep\.|conj\.|pron\.|int\.|aux\.)")


def clean_meaning(raw: str, max_chars: int = 38) -> str:
    if not raw:
        return ""
    s = raw.strip()
    # 去掉词形变化附录
    for cut in ("时 态:", "时态:", "副 词:", "副词:", "名 词:", "名词:",
                "形容词:", "比较级:", "复 数:", "复数:", "过去式:", "现在分词:"):
        idx = s.find(cut)
        if idx > 0:
            s = s[:idx]
    # 去掉括号内过长的解释
    s = re.sub(r"（[^）]{8,}）", "", s)
    s = re.sub(r"\([^)]{10,}\)", "", s)
    # 规范分隔符
    s = re.sub(r"^\s*-\s*", "", s)
    s = re.sub(r"\s*-\s*", "；", s)
    s = re.sub(r"\s+", " ", s).strip(" ；;，,")
    # 拆分成短项，控制在 max_chars 以内
    parts = [p.strip() for p in re.split(r"[；;]", s) if p.strip()]
    out = []
    total = 0
    for p in parts:
        # 去掉纯重复或过长补充
        if total + len(p) + (1 if out else 0) <= max_chars:
            out.append(p)
            total += len(p) + (1 if out else 0)
        else:
            if not out:
                # 第一条就超长，按逗号截断
                sub = [x.strip() for x in re.split(r"[，,]", p) if x.strip()]
                acc = ""
                for x in sub:
                    cand = (acc + "，" + x) if acc else x
                    if len(cand) <= max_chars:
                        acc = cand
                    else:
                        break
                out.append(acc if acc else p[:max_chars])
            break
    return "；".join(out)


def parse_note_example(note: str):
    if not note:
        return "", ""
    s = note.strip()
    if s.startswith("生词来源:"):
        s = s[5:].strip()
    # 尝试分离英文句和后面的中文翻译
    m = re.search(r"([A-Za-z][^\u4e00-\u9fff]{8,140}[.?!\"'])\s*([\u4e00-\u9fff].{2,80})", s)
    if m:
        en = re.sub(r"\s+", " ", m.group(1)).strip()
        cn = re.sub(r"\s+", " ", m.group(2)).strip()
        if len(en) <= 95:
            return en, cn
    return "", ""


def sentence_simplicity_score(en: str, word: str) -> float:
    """分数越低越简单易读"""
    en = en.strip()
    L = len(en)
    if L < 14 or L > 110:
        return 999.0 + abs(L - 48)
    tokens = re.findall(r"[A-Za-z']+", en)
    if len(tokens) < 4 or len(tokens) > 18:
        return 500.0 + abs(len(tokens) - 9) * 10
    avg_wlen = sum(len(t) for t in tokens) / max(1, len(tokens))
    # 惩罚数字、引号、分号、括号、大写专有名词过多
    punct_pen = sum(en.count(c) for c in '";:()[]—–') * 4.0
    # 长度偏向 28~68 字符
    len_pen = abs(L - 48) * 0.35
    # 包含目标词加分
    w_low = word.lower().split()[0]
    has_word = 0.0 if (w_low in en.lower()) else 12.0
    # 非句首大写字母（专有名词）略微惩罚
    caps = sum(1 for t in tokens[1:] if t[0].isupper() and t != "I" and not t.startswith("I'"))
    return avg_wlen * 5.0 + len_pen + punct_pen + has_word + caps * 3.0


def fetch_youdao(word: str) -> dict:
    url = "https://dict.youdao.com/jsonapi_s?doctype=json&jsonversion=4&le=en&q=" + urllib.parse.quote(word)
    req = urllib.request.Request(url, headers={
        "User-Agent": "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36"
    })
    for attempt in range(2):
        try:
            with urllib.request.urlopen(req, timeout=8) as r:
                d = json.loads(r.read().decode("utf-8", errors="ignore"))
            # 提取释义
            trs = []
            for tr in d.get("ec", {}).get("word", {}).get("trs", []):
                pos = tr.get("pos", "")
                tran = tr.get("tran", "")
                if tran:
                    trs.append((pos + " " + tran).strip())
            if not trs:
                for wt in d.get("web_trans", {}).get("web-translation", [])[:1]:
                    vals = [t.get("value", "") for t in wt.get("trans", [])[:3] if t.get("value")]
                    if vals:
                        trs.append("；".join(vals))
            if not trs:
                fanyi = d.get("fanyi", {}).get("tran", "")
                if fanyi:
                    trs.append(fanyi)
            meaning = clean_meaning("；".join(trs[:2]))

            # 提取最简单的双语例句
            pairs = d.get("blng_sents_part", {}).get("sentence-pair", [])
            best_en, best_cn, best_sc = "", "", 9999.0
            for p in pairs:
                en = re.sub(r"<[^>]+>", "", p.get("sentence", "")).strip()
                cn = re.sub(r"<[^>]+>", "", p.get("sentence-translation", "")).strip()
                if not en or not cn:
                    continue
                sc = sentence_simplicity_score(en, word)
                if sc < best_sc:
                    best_sc = sc
                    best_en, best_cn = en, cn
            # 如果没有双语例句，看看权威/柯林斯例句
            if not best_en:
                for sec in d.get("collins", {}).get("collins_entries", []):
                    for ent in sec.get("entries", {}).get("entry", []):
                        for te in ent.get("tran_entry", []):
                            for ex in te.get("exam_sents", {}).get("sent", []):
                                en = ex.get("eng_sent", "").strip()
                                cn = ex.get("chn_sent", "").strip()
                                if en and cn:
                                    sc = sentence_simplicity_score(en, word)
                                    if sc < best_sc:
                                        best_sc = sc
                                        best_en, best_cn = en, cn
            # 截断过长例句防止极端情况
            if len(best_en) > 105:
                best_en = best_en[:102].rstrip() + "..."
            if len(best_cn) > 55:
                best_cn = best_cn[:52].rstrip() + "..."
            return {"m": meaning, "en": best_en, "cn": best_cn}
        except Exception:
            if attempt == 0:
                time.sleep(0.4)
    return {"m": "", "en": "", "cn": ""}


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    os.makedirs(os.path.dirname(CACHE_JSON), exist_ok=True)

    with open(SRC_CSV, "r", encoding="utf-8-sig") as f:
        rows = list(csv.DictReader(f))

    cache = {}
    if os.path.exists(CACHE_JSON):
        try:
            with open(CACHE_JSON, "r", encoding="utf-8") as f:
                cache = json.load(f)
        except Exception:
            cache = {}

    todo = [r["单词"].strip() for r in rows if r["单词"].strip() and r["单词"].strip() not in cache]
    print(f"Total: {len(rows)}, Cached: {len(cache)}, To fetch: {len(todo)}", flush=True)

    done = 0
    t0 = time.time()
    if todo:
        with ThreadPoolExecutor(max_workers=12) as ex:
            futs = {ex.submit(fetch_youdao, w): w for w in todo}
            for fut in as_completed(futs):
                w = futs[fut]
                try:
                    cache[w] = fut.result()
                except Exception:
                    cache[w] = {"m": "", "en": "", "cn": ""}
                done += 1
                if done % 200 == 0 or done == len(todo):
                    with open(CACHE_JSON, "w", encoding="utf-8") as f:
                        json.dump(cache, f, ensure_ascii=False)
                    dt = time.time() - t0
                    print(f"Progress: {done}/{len(todo)} ({dt:.1f}s)", flush=True)

    # 汇总输出学习版 CSV
    no_m = 0
    no_ex = 0
    out_rows = []
    for r in rows:
        w = r["单词"].strip()
        if not w:
            continue
        star = len(r.get("星标", "").strip()) or 1
        phon = r.get("音标", "").strip()
        orig_m = clean_meaning(r.get("释义", "").strip())
        note = r.get("笔记", "").strip()
        info = cache.get(w, {})

        meaning = orig_m if orig_m else info.get("m", "")
        if not meaning and note:
            meaning = note[:36]
        if not meaning:
            no_m += 1

        ex_en = info.get("en", "")
        ex_cn = info.get("cn", "")
        if not ex_en:
            ne, nc = parse_note_example(note)
            if ne:
                ex_en, ex_cn = ne, nc
        if not ex_en:
            no_ex += 1
            # 兜底简单例句
            ex_en = f"Try to use '{w}' in a short sentence."
            ex_cn = f"试着用“{w}”造一个简短的句子。"

        out_rows.append({
            "word": w,
            "star": star,
            "phonetic": phon,
            "meaning": meaning,
            "example_en": ex_en,
            "example_cn": ex_cn,
        })

    with open(OUT_CSV, "w", encoding="utf-8-sig", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=["word", "star", "phonetic", "meaning", "example_en", "example_cn"])
        writer.writeheader()
        writer.writerows(out_rows)

    print(f"Saved {len(out_rows)} words to {OUT_CSV} (no_meaning={no_m}, fallback_ex={no_ex})", flush=True)


if __name__ == "__main__":
    main()
