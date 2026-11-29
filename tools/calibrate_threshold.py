#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
tools/calibrate_threshold.py —— 声纹判定阈值校准（FAR / FRR / EER）

为什么需要这个脚本：
    CAM++ 的余弦相似度阈值在不同来源差异极大（模型卡约 0.31、公开实测 0.2~0.3、
    部分部署脚本用 0.6），没有任何“官方推荐值”。阈值强依赖麦克风、录音环境、
    说话人集合与是否做分数归一化。稳妥做法是用你自己的录音重算 EER，再取合适工作点。

输入格式（JSON，推荐）：
    {
      "positive": [0.82, 0.74, 0.69, ...],   # 同一说话人的分数（应判定为通过）
      "negative": [0.35, 0.28, 0.51, ...]    # 不同说话人的分数（应判定为拒绝）
    }

输入格式（CSV，可选）：
    每行 `label,score`，label 为 pos/1/true 或 neg/0/false

用法：
    python tools/calibrate_threshold.py scores.json
    python tools/calibrate_threshold.py scores.csv --max-far 0.01
    python tools/calibrate_threshold.py scores.json --step 0.005

输出：
    - 选定步长下的 FAR / FRR 对照表
    - EER（等错误率）与对应阈值
    - 满足 --max-far 的最小阈值（偏安全侧，推荐用于“验证身份”场景）

如何收集分数：
    1. 用 examples/enroll_verify 注册 3~5 个人，每人 2~3 条录音；
    2. 再用同人新录音做 verify，记录 score → 加入 positive；
    3. 用不同人的录音做 verify（或对别人做 verify），记录 score → 加入 negative；
    4. 每条真实分数照抄进 JSON。样本量建议 positive / negative 各 >= 30 条。
"""

import argparse
import json
import os
import sys


def load_scores(path):
    ext = os.path.splitext(path)[1].lower()
    positive = []
    negative = []

    if ext == ".json":
        with open(path, "r", encoding="utf-8") as handle:
            data = json.load(handle)
        positive = [float(v) for v in data.get("positive", [])]
        negative = [float(v) for v in data.get("negative", [])]
    elif ext in (".csv", ".txt"):
        with open(path, "r", encoding="utf-8") as handle:
            for line in handle:
                line = line.strip()
                if not line or line.startswith("#"):
                    continue
                parts = [p.strip() for p in line.replace("\t", ",").split(",")]
                if len(parts) < 2:
                    continue
                label, score = parts[0].lower(), parts[1]
                try:
                    value = float(score)
                except ValueError:
                    continue
                if label in ("pos", "positive", "1", "true", "same"):
                    positive.append(value)
                elif label in ("neg", "negative", "0", "false", "different"):
                    negative.append(value)
    else:
        raise SystemExit("只支持 .json / .csv / .txt 输入")

    return positive, negative


def far_frr(positive, negative, threshold):
    """FAR = 不同人被误接受的比例；FRR = 同一人被误拒绝的比例。"""
    far = 0.0
    frr = 0.0
    if negative:
        far = sum(1 for s in negative if s >= threshold) / float(len(negative))
    if positive:
        frr = sum(1 for s in positive if s < threshold) / float(len(positive))
    return far, frr


def sweep(positive, negative, step):
    rows = []
    threshold = 0.0
    while threshold <= 1.0001:
        far, frr = far_frr(positive, negative, threshold)
        rows.append((threshold, far, frr, abs(far - frr)))
        threshold += step
    return rows


def main():
    parser = argparse.ArgumentParser(description="声纹阈值校准：FAR / FRR / EER")
    parser.add_argument("scores", help="分数文件（.json 或 .csv）")
    parser.add_argument("--step", type=float, default=0.01, help="阈值扫描步长，默认 0.01")
    parser.add_argument("--max-far", type=float, default=0.01,
                        help="偏安全侧建议阈值所允许的最大 FAR，默认 0.01（1%%）")
    parser.add_argument("--quiet", action="store_true", help="只输出结论，不打印完整表格")
    args = parser.parse_args()

    if not os.path.isfile(args.scores):
        print("找不到分数文件：{}".format(args.scores))
        return 1

    positive, negative = load_scores(args.scores)
    if not positive or not negative:
        print("分数不足：positive={} 条，negative={} 条。两类都需要至少若干条样本。".format(
            len(positive), len(negative)))
        return 1

    rows = sweep(positive, negative, args.step)

    eer_row = min(rows, key=lambda r: r[3])
    safe_rows = [r for r in rows if r[1] <= args.max_far]
    safe_row = min(safe_rows, key=lambda r: r[0]) if safe_rows else None

    print("=" * 74)
    print("Voiceprint 阈值校准")
    print("样本：positive={} 条，negative={} 条".format(len(positive), len(negative)))
    print("=" * 74)

    if not args.quiet:
        print("{:>7}  {:>8}  {:>8}".format("阈值", "FAR", "FRR"))
        for threshold, far, frr, _gap in rows:
            if abs(threshold * 100 - round(threshold * 100)) < 1e-9:  # 每 0.01 打一行
                print("{:7.3f}  {:8.3f}  {:8.3f}".format(threshold, far, frr))
        print("-" * 74)

    print("EER 工作点：阈值 = {:.3f}，FAR = {:.3f}，FRR = {:.3f}".format(
        eer_row[0], eer_row[1], eer_row[2]))
    if safe_row is not None:
        print("偏安全工作点（FAR <= {:.1%}）：阈值 = {:.3f}，FRR = {:.3f}".format(
            args.max_far, safe_row[0], safe_row[2]))
    else:
        print("注意：在给定 --max-far 下没有可行阈值，说明分开度不足（模型或录音条件需要改善）")

    print("-" * 74)
    print("建议：")
    print("  1. 身份验证（防误接受优先）→ 用偏安全工作点的阈值；")
    print("  2. 体验优先（少误拒）→ 用 EER 阈值；")
    print("  3. 把选定值写进 Voiceprint.threshold（节点属性），并记录本次样本来源与数量；")
    print("  4. 更换麦克风 / 环境后应重新采集样本并重跑本脚本。")
    return 0


if __name__ == "__main__":
    sys.exit(main())
