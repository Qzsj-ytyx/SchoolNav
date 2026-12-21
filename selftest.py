#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
校园导航系统 CLI 自动化回归测试。

用途：通过 SchoolNav.exe --cli 入口批量驱动文本菜单，断言关键输出，
      替代手工逐条点击 14 组测试用例，可用于每次改动后的一键回归。

运行方式：
    python selftest.py                 # 自动查找同目录 SchoolNav.exe
    python selftest.py path/to/exe     # 指定可执行文件

环境变量：
    QT_QPA_PLATFORM=offscreen          # 无桌面环境下建议设置
    PATH 需包含 Qt6 的 bin 目录（Windows 下动态库定位）

断言方法：对每组输入拼接后的完整 stdout 做子串匹配（all 语义），
          全部通过返回 0，任一失败返回 1。
"""

import os
import subprocess
import sys

# 用例定义：(编号, 名称, 输入序列, 期望子串列表)
CASES = [
    ("TC01", "F1 载入校验",
     ["5", "q"],
     ["地图载入成功", "34 节点, 60 边", "节点数: 34, 道路数: 60"]),

    ("TC02", "F2 地点精确查询（实验类）",
     ["2", "基础实验楼", "@", "q"],
     ["[13] 基础实验楼", "类别: 实验"]),

    ("TC03", "F2 地点模糊查询（办公类）",
     ["2", "行政楼", "@", "q"],
     ["[11] 行政楼", "类别: 办公"]),

    ("TC04", "F2 非法输入重提示",
     ["2", "不存在的地点XYZ", "@", "q"],
     ["未找到地点", "请重新输入"]),

    ("TC05", "F3 最短距离导航 1->32",
     ["3", "1", "32", "1", "q"],
     ["总距离: 371.0 m", "西北门(1)", "16-17号公寓区(32)"]),

    ("TC06", "F3 最少时间导航 1->20",
     ["3", "1", "20", "2", "q"],
     ["预计用时:", "秒", "小黄山(20)"]),

    ("TC07", "F3 非法起点安全处理",
     ["3", "99", "1", "1", "q"],
     ["请选择", "返回主菜单"]),

    ("TC08", "F4 Floyd 查询 1->34",
     ["4", "1", "34", "q"],
     ["最短距离: 265.0 m", "10-15号公寓区(34)"]),

    ("TC09", "F5 显示全部地点",
     ["1", "q"],
     ["[1]", "[34]", "地点"]),

    ("TC10", "F5 菜单返回与退出",
     ["2", "@", "q"],
     ["已返回主菜单", "已退出文本菜单"]),

    ("TC11", "F5 帮助菜单重显",
     ["h", "q"],
     ["F5 校园导航文本菜单", "退出文本菜单"]),

    ("TC12", "地点编号连续性",
     ["1", "q"],
     ["[30]", "[31]", "[32]", "[33]", "[34]"]),

    ("TC13", "F3 起终点相同",
     ["3", "1", "1", "1", "q"],
     ["总距离: 0.0 m", "西北门(1)"]),

    ("TC14", "F4 不可达 / 非法端点",
     ["4", "99", "1", "q"],
     ["请选择", "返回主菜单"]),
]


def run_case(exe, inputs):
    """驱动 CLI 一次，返回合并的 stdout/stderr。"""
    env = os.environ.copy()
    env.setdefault("QT_QPA_PLATFORM", "offscreen")
    payload = "\n".join(inputs) + "\n"
    try:
        proc = subprocess.run(
            [exe, "--cli"],
            input=payload.encode("utf-8"),
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            env=env,
            timeout=30,
        )
        # 程序用 toLocal8Bit 输出，中文 Windows 下为 GBK；优先 UTF-8 再回退 GBK。
        raw = proc.stdout
        for enc in ("utf-8", "gbk", "cp936"):
            try:
                return raw.decode(enc)
            except UnicodeDecodeError:
                continue
        return raw.decode("utf-8", errors="replace")
    except FileNotFoundError:
        return "ERROR: 找不到可执行文件 " + exe
    except subprocess.TimeoutExpired:
        return "ERROR: CLI 运行超时"


def main():
    exe = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "SchoolNav.exe")
    if not os.path.exists(exe):
        print("找不到可执行文件:", exe)
        return 1

    print("=" * 64)
    print("校园导航系统 CLI 自动化回归测试")
    print("可执行文件:", exe)
    print("=" * 64)

    passed = 0
    failed = []
    for cid, name, inputs, expects in CASES:
        out = run_case(exe, inputs)
        missing = [e for e in expects if e not in out]
        if not missing:
            passed += 1
            print(f"[PASS] {cid} {name}")
        else:
            failed.append((cid, name, missing, out))
            print(f"[FAIL] {cid} {name}  缺失: {missing}")

    print("-" * 64)
    print(f"结果: {passed}/{len(CASES)} 通过")
    if failed:
        print("\n失败详情（输出片段）：")
        for cid, name, missing, out in failed:
            print(f"\n--- {cid} {name} 缺失 {missing} ---")
            print(out[-1200:])
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
