# 校园导航系统（SchoolNav）— 编译、运行与使用说明

本项目为《2026-2027-1 专业实训（2-2）》选题 2「校园导航系统的设计与实现」的**层次二（提高版）**实现，
以中国石油大学（华东）唐岛湾校区为原型，将校园抽象为带权无向图，提供图形化地图、
地点查询、多策略路径规划、Floyd 全源距离表、游览路线规划与动态路况模拟。

## 1. 运行环境

| 项目 | 版本 / 说明 |
|---|---|
| 操作系统 | Windows 10 / 11（64 位） |
| Qt 版本 | Qt 6.12.1（MinGW 64-bit） |
| 编译器 | MinGW-w64 g++（支持 C++17） |
| 构建工具 | qmake（亦可使用 Qt Creator 直接打开 `.pro`） |
| 依赖模块 | Qt6 Core / Gui / Widgets（仅使用 Qt 自带库，无外部图算法库、无第三方地图控件） |

## 2. 编译与启动

### 方式一：命令行（qmake）

```bash
cd D:/qt.download/project/test
D:/qt.download/6.12.1/mingw_64/bin/qmake.exe SchoolNav.pro
D:/msys2/mingw64/bin/mingw32-make.exe -f Makefile.Release -j4
./SchoolNav.exe
```

若使用本机其他 Qt 安装，把 `qmake` 换成对应路径即可；make 亦可用 `make` / `mingw32-make`。

### 方式二：Qt Creator

打开 `SchoolNav.pro` → 选择 Release 构建套件 → 点击「运行」即可。

### 方式三：命令行（CMake，已验证可用）

```bash
cd D:/qt.download/project/test
D:/qt.download/Tools/CMake_64/bin/cmake.exe -S . -B build_cmake -G "MinGW Makefiles" ^
  -DCMAKE_MAKE_PROGRAM="D:/msys2/mingw64/bin/mingw32-make.exe" ^
  -DCMAKE_PREFIX_PATH="D:/qt.download/6.12.1/mingw_64" ^
  -DCMAKE_CXX_COMPILER="D:/msys2/mingw64/bin/g++.exe"
D:/msys2/mingw64/bin/mingw32-make.exe -C build_cmake -j4
./build_cmake/SchoolNav.exe
```

CMake 构建会在编译后自动把 `data/` 与 `style.qss` 复制到 exe 同目录，可直接双击运行。

### 自动化回归测试

编译生成 `SchoolNav.exe` 后，运行：

```bash
python selftest.py
```

脚本通过 `--cli` 入口批量驱动文本菜单，自动断言 14 组用例（载入校验、地点查询、Dijkstra 导航、Floyd 查询、非法输入重提示等），全部通过输出 `14/14 通过` 并返回 0。无桌面环境下可设置 `QT_QPA_PLATFORM=offscreen`，并确保 PATH 包含 Qt6 的 bin 目录。

### F5 文本菜单模式（命令行）

```bash
./SchoolNav.exe --cli        # 或 -c / textmenu
```

进入文本菜单后可持续输入选项 `1~5`、`h`（菜单）、`q`（退出），支持连续多次地点查询、最短路径与
Floyd 查询；任意层级输入 `@` 返回主菜单，非法输入给出明确提示并重新等待，不会崩溃。
GUI 模式下点击状态栏右下角「F5 文本菜单」按钮也可打开同一套文本菜单对话框。

### 启动数据定位顺序

程序启动后自动载入 `data/campus.json`，依次查找：
1. `exe 所在目录/data/campus.json`
2. `当前工作目录/data/campus.json`
3. `当前工作目录/../data/campus.json`
4. `当前工作目录/../../data/campus.json`

因此打包时请保持 `SchoolNav.exe` 与 `data/` 目录的相对位置不变。

## 3. 数据文件说明

`data/campus.json` 包含 34 个地点（顶点）与 60 条道路（边），全部数据来自文件，源码中不硬编码任何校园数据。

```json
{
  "nodes": [
    { "id": "1", "name": "西北门", "category": "校门",
      "intro": "唐岛湾校区西北侧校门，紧邻长江西路", "x": 155, "y": 34 }
  ],
  "edges": [
    { "u": "1", "v": "5", "distance": 75, "walkable": true,
      "walk_time": 62.5, "bike_allowed": false }
  ]
}
```

| 字段 | 含义 |
|---|---|
| `nodes[].id / name / category / intro` | 编号、名称、类别、简要介绍（F2 查询内容） |
| `nodes[].x / y` | 地图平面坐标，供 G1 自主绘制使用 |
| `edges[].u / v` | 道路两端地点编号（无向边） |
| `edges[].distance` | 实际距离（米），Distance 权重 |
| `edges[].walk_time` | 步行时间（**秒**），按 1.2 m/s 统一折算；缺失时加载器自动折算 |
| `edges[].bike_allowed` | 是否可骑行；可骑行道路在 Time 权重下乘 0.4 折减（25 条禁骑、35 条可骑） |

## 4. 功能与操作说明

顶部 6 个功能按钮对应 6 个面板，也可用快捷键 **F1 ~ F6** 切换：

| 面板 | 对应要求 | 主要操作 |
|---|---|---|
| F1 载入校验 | 层次一 F1 | 查看节点/道路/连通概览；重新载入；列出全部地点；校验失败给明确错误提示 |
| F2 地点查询 | 层次一 F2 | 输入编号或名称片段查询类别与简介；模糊匹配列出全部候选 |
| G2 多策略导航 | 层次一 F3 + 层次二 G2 + 创新项 | 选起点、终点与策略：①最短距离；②最少时间（含骑行折减与动态路况，单位秒）；③途经指定中间点；④**备选路线 Top-3（Yen's K 短路创新功能，多方案对比距离/用时/拥堵段数，点击任一条切换地图高亮）**；点地图可自动填入输入框 |
| F4 Floyd 矩阵 | 层次一 F4 | 构建 34×34 全源距离矩阵；按起终点查询距离与路径；「批量一致性验证」与 F3 Dijkstra 逐点互证；「耗时对比(15~50顶点)」实时输出两种算法实测运行时间 |
| G3 游览规划 | 层次二 G3 | 输入 ≥4 个景点，按**固定起点、闭环巡回**口径比较输入顺序与贪心重排总路程；k=4~6 可按同口径穷举对照并给出公平近似比 |
| G4 动态路况 | 层次二 G4 | 自动/随机制造拥堵、重置全部路况；**指定任意一条道路封路、开通、修改通行时间（秒）或恢复默认时间**；路况变化后按时间权重在线重算路径 |
| F5 文本菜单 | 层次一 F5 | 状态栏「F5 文本菜单」按钮弹出文本菜单对话框，或命令行 `--cli` 进入；清晰文本菜单、连续多次查询、非法输入重新提示（F1/F2/F3/F4 全覆盖） |

地图交互：滚轮缩放（以光标为锚点）、拖拽平移、点击地点选中并联动输入框、悬停显示简介、
点击左上角图例分类筛选、右上角浮层缩放与复位。封路道路显示为红色虚线加叉，拥堵道路按倍率显示橙/红色，
导航路径以蓝色置顶高亮。

## 5. 源码结构（提交清单）

界面层已按职责拆分为多个编译单元，避免全部 UI 逻辑堆积在单一文件（便于维护与报告中的模块化说明）：

| 文件 | 职责 |
|---|---|
| `main.cpp` | 程序入口：QApplication 初始化、样式加载、F5 命令行模式入口 |
| `AppUi.h` | 界面公共依赖头：集中引入 Qt 与 STL 头文件 |
| `AppContext.h / AppContext.cpp` | 全局共享状态（图实例、Floyd 缓存）与载入/解析/路径文本等公共函数 |
| `TextMenu.h / TextMenu.cpp` | F5 文本菜单状态机、横幅与弹出对话框（GUI 与 CLI 共用） |
| `MainWindow.h` | 主窗口类声明：Q_OBJECT、UI 成员与方法接口 |
| `MainWindow.Core.cpp` | 主窗口构造、顶栏、卡片/清空按钮、事件过滤器等框架逻辑 |
| `Panels.F1F2.cpp` | F1 载入校验、F2 地点查询面板 |
| `Panels.G2.cpp` | G2 多策略导航面板（含备选路线 Top-3） |
| `Panels.F4.cpp` | F4 Floyd 矩阵面板与高亮/刷新 |
| `Panels.G3.cpp` | G3 游览规划面板与 TSP 算法（贪心/穷举） |
| `Panels.G4.cpp` | G4 动态路况面板与在线重算 |
| `Graph.h / Graph.cpp` | 图建模与路径计算模块：校验、名称检索、Dijkstra、Floyd、Yen's K 短路备选路线、动态路况状态 |
| `DataLoader.h / DataLoader.cpp` | 数据读取模块：JSON 解析、秒级步行时间折算、调用 F1 校验 |
| `MapWindow.h / MapWindow.cpp` | G1 地图视图模块：QPainter 自绘区域块/道路/高亮路径/图例与交互 |
| `selftest.py` | CLI 自动化回归测试脚本（14 组用例，一键验证） |
| `style.qss` | 浅色主题样式表 |
| `data/campus.json` | 校园地图数据文件 |
| `SchoolNav.pro` | qmake 工程文件（C++17，Qt6 Widgets） |
| `CMakeLists.txt` | CMake 工程文件（已验证可用） |
| `测试用例文档.md` | 测试用例（输入 / 预期输出 / 实际输出） |
| `README.md` | 本说明 |

打包提交前请删除 `debug/`、`release/`、`build/`、`.obj/`、`.moc/`、`.qtcreator/`、
`Makefile*`、`*.exe` 等构建产物与历史临时文件，仅保留上述源码、数据、QSS、`.pro` 与文档。
课程设计报告（需求分析、总体设计、详细设计、测试、总结及算法实测对比）按学校模版另行撰写。

## 6. 文档索引

- 功能测试与实测输出：见 `测试用例文档.md`
- 课程设计报告：按学校模版另行撰写，本次未生成
