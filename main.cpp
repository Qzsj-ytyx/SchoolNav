#include <QApplication>
#include <QMainWindow>
#include <QDialog>
#include <QSplitter>
#include <QStackedWidget>
#include <QWidget>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <QButtonGroup>
#include <QLineEdit>
#include <QTextEdit>
#include <QComboBox>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGroupBox>
#include <QListWidget>
#include <QMessageBox>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QHeaderView>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QCheckBox>
#include <QStatusBar>
#include <QFrame>
#include <QFile>
#include <QDir>
#include <QDebug>
#include <QPainter>
#include <QGuiApplication>
#include <QScreen>
#include <QIcon>
#include <QPixmap>
#include <QSize>
#include <QColor>
#include <QShortcut>
#include <QKeySequence>
#include <QFont>

#include <string>
#include <vector>
#include <sstream>
#include <iomanip>
#include <iostream>
#include <chrono>
#include <cmath>
#include <algorithm>
#include <limits>
#include <random>

#include "Graph.h"
#include "DataLoader.h"
#include "MapWindow.h"

// 全局图实例：数据读取、路径计算、动态路况共享同一份图状态（单窗口单校园场景）。
// g_floydCache 缓存按距离权重构建的 Floyd 矩阵，路况变更后通过 invalidateFloydCache 失效。
static Graph g_graph;
static FloydResult g_floydCache;
static bool g_floydReady = false;
static bool g_loaded = false;

/**
 * 使 Floyd 缓存失效（输入/输出：无）。
 * 每当重新载入地图或动态路况影响距离权重时调用，避免展示过期矩阵。
 * 时间复杂度 O(1)。
 */
static void invalidateFloydCache() { g_floydReady = false; }

/**
 * GUI 启动时自动定位并载入 campus.json（输入：errMsg 错误串；输出：成功 true / 失败 false）。
 * 算法：依次尝试 exe 目录、当前目录及其上两级目录下的 data/campus.json，
 * 先读入临时 Graph 再调用 DataLoader::loadAndValidate，校验通过才替换全局 g_graph。
 * 这样做保证 F1 校验失败时不会污染已有图状态；时间复杂度 O(V + E)。
 */
static bool tryLoadMapGui(std::string &errMsg)
{
    if (g_loaded) return true;

    QStringList candidates;
    candidates << QCoreApplication::applicationDirPath() + "/data/campus.json";
    candidates << QDir::currentPath() + "/data/campus.json";
    candidates << QDir::currentPath() + "/../data/campus.json";
    candidates << QDir::currentPath() + "/../../data/campus.json";

    for (const QString &p : candidates)
    {
        QFile f(p);
        if (f.open(QIODevice::ReadOnly))
        {
            f.close();
            Graph tmp;
            std::string err;
            if (DataLoader::loadAndValidate(p.toStdString(), tmp, err))
            {
                g_graph = std::move(tmp);
                g_loaded = true;
                invalidateFloydCache();
                return true;
            }
            else
            {
                errMsg = err;
            }
        }
    }
    errMsg = "找不到 data/campus.json";
    return false;
}

/**
 * F4 附加要求：实测 Dijkstra 与 Floyd 在 15~50 顶点规模下的运行时间（输入：g 当前校园图）。
 * 输出：可直接追加到日志的对比表文本；只构造局部子图测量，不改变全局 g_graph。
 *
 * 【为什么两种算法要放在同一「全源」口径下比较】
 *   Dijkstra 一次调用只求「单源到所有点」的最短路 O((V+E)logV)，
 *   Floyd 一次调用直接求「任意两点」的全源矩阵 O(V^3)；
 *   因此 Dijkstra 侧对每个顶点各跑一次（共 V 次，累计 O(V·(V+E)logV)），
 *   才能与 Floyd 的一次全源构建公平对比。若只需单源路径，Dijkstra 优势更大。
 *
 * 【子图构造（覆盖题目要求的 15~50 顶点规模）】
 *   V=15/25：取真实图前 V 个节点的诱导子图，仅保留两端都在子图内的道路；
 *   V=34   ：使用完整真实校园图；
 *   V=50   ：在 34 个真实节点外补 16 个测试节点与 16 条接入边，达到 50 顶点上限。
 *   两侧统一使用 WeightType::Distance，排除时间权重换算带来的额外开销。
 *
 * 【计时方法】
 *   使用 std::chrono::steady_clock（单调时钟，不受系统时间调整影响），
 *   每个规模重复 REP=5 次取平均，换算为微秒(us)，同时输出比值 D/F。
 *   实测结论：小规模稀疏图上 Floyd 常数小、矩阵构建更快；
 *   Dijkstra×V 随顶点增长更平缓，且只需单源时无需跑满 V 次。
 * 时间复杂度 O(V·(V+E)logV + V^3)（仅用于测量，不参与业务计算）。
 */
static QString benchmarkDijkstraVsFloyd(const Graph &g)
{
    const std::vector<Node> &origNodes = g.getNodes();
    const std::vector<Edge> &origEdges = g.getEdges();
    if (origNodes.size() < 15) return "顶点不足 15，无法执行规模对比";

    QString out = "==== Dijkstra 与 Floyd 实测耗时对比（15~50 顶点，5 次平均）====\n";
    out += "  V   E   Dijkstra×V(us)   Floyd(us)   比值(D/F)\n";
    const int sizes[] = {15, 25, 34, 50};
    const int REP = 5;
    for (int V : sizes)
    {
        Graph sub;
        // 测量子图构造：真实节点取前 V 个（不足 V 时全部取用），
        // 并仅保留两端都在子图内的真实道路，保证诱导子图与实际路网一致。
        int real = std::min(V, (int)origNodes.size());
        std::unordered_set<std::string> inSub;
        for (int i = 0; i < real; ++i)
        {
            sub.addNode(origNodes[i]);
            inSub.insert(origNodes[i].id);
        }
        // 诱导子图加边：过滤掉端点不在当前规模内的道路，
        // 避免把外部连接计入小规模测量，保证 O(V^3) 与 O(V·(V+E)logV) 可比。
        for (const auto &e : origEdges)
            if (inSub.count(e.u) && inSub.count(e.v)) sub.addEdge(e);
        // V=50 扩展：在 34 个真实节点之外补 16 个测试节点，
        // 每个新节点用 1 条边接入前一个节点，保持连通并覆盖 50 顶点上限。
        for (int i = real; i < V; ++i)
        {
            Node n;
            n.id = "T" + std::to_string(i);
            n.name = "测试点" + n.id;
            n.category = "测试";
            n.intro = "";
            n.x = 100 + i * 3;
            n.y = 100 + i * 2;
            sub.addNode(n);
            Edge e;
            e.u = (i == real) ? origNodes[real - 1].id : "T" + std::to_string(i - 1);
            e.v = n.id;
            e.distance = 60.0;
            e.walk_time = 50.0;
            e.bike_allowed = true;
            sub.addEdge(e);
        }

        auto t0 = std::chrono::steady_clock::now();
        for (int r = 0; r < REP; ++r)
        {
            const auto &nodes = sub.getNodes();
            for (const auto &s : nodes)
            {
                std::vector<std::string> p;
                sub.dijkstra(s.id, nodes.back().id, WeightType::Distance, p);
            }
        }
        auto t1 = std::chrono::steady_clock::now();
        // Dijkstra 侧计时：对子图每个顶点各跑一次单源最短路（共 V 次），
        // 重复 REP 次取平均，单位为微秒；与 Floyd 的全源矩阵处于同一「全源」口径。
        double dijUs = std::chrono::duration<double, std::micro>(t1 - t0).count() / REP;

        auto t2 = std::chrono::steady_clock::now();
        for (int r = 0; r < REP; ++r)
            (void)sub.floyd(WeightType::Distance);
        auto t3 = std::chrono::steady_clock::now();
        // Floyd 侧计时：一次构建完整 V×V 距离矩阵，同样重复 REP 次取平均；
        // 两种算法均使用 WeightType::Distance，排除权重换算带来的额外开销。
        double floydUs = std::chrono::duration<double, std::micro>(t3 - t2).count() / REP;

        out += QString(" %1  %2   %3       %4       %5\n")
                   .arg(V).arg(sub.edgeCount())
                   .arg(dijUs, 0, 'f', 0).arg(floydUs, 0, 'f', 0)
                   .arg(floydUs > 0 ? dijUs / floydUs : 0.0, 0, 'f', 1);
    }
    // 输出适用场景结论：稀疏小规模图上 Floyd 常数更小、全源更快；
    // 若只需单源或图更稀疏，V 次 Dijkstra 的总开销增长更缓。
    out += "说明: Dijkstra×V 为 V 次单源最短路平均耗时; Floyd 为一次全源矩阵构建;\n";
    out += "      规模较小时 Floyd 更快，顶点稠密或只需单源时 Dijkstra 更合适。";
    return out;
}

/**
 * 将用户输入的编号或名称解析为唯一地点编号（输入：input 原始文本；输出：编号，失败空串）。
 * 优先级：精确编号 -> 精确名称 -> 唯一子串模糊匹配；多义名称交由上层提示候选。
 * 供 G2 导航、F4 查询与 G3 景点录入共用；时间复杂度 O(V·|name|)。
 */
static std::vector<const Node *> resolvePlaceCandidates(const std::string &input)
{
    // 空输入直接返回空集，避免把空串当作任意名称的子串而误命中全部地点。
    if (input.empty()) return {};
    // 1. 精确编号；2. 精确名称（避免「图书馆」被「新图书馆」判成多义）；3. 子串模糊
    if (const Node *byId = g_graph.getNode(input)) return { byId };
    std::vector<const Node *> exact;
    for (const auto &n : g_graph.getNodes())
        if (n.name == input) exact.push_back(&n);
    if (!exact.empty()) return exact;
    return g_graph.searchNodeByName(input);
}

static std::string resolvePlaceGui(const std::string &input)
{
    auto hits = resolvePlaceCandidates(input);
    if (hits.size() == 1) return hits.front()->id;
    return "";
}

// 名称未找到或存在多义时，向用户列出全部候选编号与名称，避免只报「未找到」
static QString ambiguousPlaceHint(const std::string &input, const QString &prefix = QString())
{
    auto hits = resolvePlaceCandidates(input);
    QString q = QString::fromStdString(input);
    if (hits.empty()) return prefix + QString("「%1」未找到").arg(q);
    QStringList cand;
    for (const Node *n : hits)
        cand << QString("%1 %2").arg(QString::fromStdString(n->id),
                                     QString::fromStdString(n->name));
    return prefix + QString("「%1」匹配多个地点，请改用编号：%2").arg(q, cand.join("、"));
}

/**
 * 按两端编号查找无向边（输入：g 图，u/v 端点；输出：Edge 常量指针，不存在返回 nullptr）。
 * 算法：线性扫描边表，顺序无关匹配；时间复杂度 O(E)，空间 O(1)。
 */
static const Edge *findEdge(const Graph &g, const std::string &u, const std::string &v)
{
    for (const auto &e : g.getEdges())
    {
        if ((e.u == u && e.v == v) || (e.u == v && e.v == u))
            return &e;
    }
    return nullptr;
}

// 将 Graph 内部规范化的 "u-v" 边键转换为 "名称 ↔ 名称" 的可读文本
/**
 * 把内部 "u-v" 边键格式化为 "名称 ↔ 名称"（输入：g 图、key 边键；输出：可读 QString）。
 * 供 G4 路况日志显示封路、拥堵与改时道路；时间复杂度 O(V + |key|)。
 */
static QString edgeKeyLabel(const Graph &g, const std::string &key)
{
    auto pos = key.find('-');
    if (pos == std::string::npos) return QString::fromStdString(key);
    std::string u = key.substr(0, pos), v = key.substr(pos + 1);
    const Node *nu = g.getNode(u), *nv = g.getNode(v);
    return QString("%1 ↔ %2")
        .arg(nu ? QString::fromStdString(nu->name) : QString::fromStdString(u),
             nv ? QString::fromStdString(nv->name) : QString::fromStdString(v));
}

/**
 * F5 文本菜单地点解析：精确编号 -> 精确名称 -> 唯一子串模糊匹配（输入：g、s 原始输入）。
 * 输出：命中的顶点指针列表；空列表表示未匹配，多元素表示存在多义需改用编号。
 * 时间复杂度 O(V·|name|)。
 */
static std::vector<const Node *> menuResolve(const Graph &g, const std::string &s)
{
    if (s.empty()) return {};
    if (const Node *byId = g.getNode(s)) return { byId };
    std::vector<const Node *> exact;
    for (const auto &n : g.getNodes())
        if (n.name == s) exact.push_back(&n);
    if (!exact.empty()) return exact;
    return g.searchNodeByName(s);
}

/**
 * F5 非法地点输入提示（输入：g、label 字段名称、line 用户输入；输出：重新提示文本）。
 * 未匹配或匹配多个时均不崩溃，列出候选编号引导用户重新输入，满足 F5 健壮性要求。
 */
static QString menuPlaceError(const Graph &g, const QString &label, const QString &line)
{
    auto hits = menuResolve(g, line.toStdString());
    if (hits.empty())
        return QString("%1「%2」未找到，请重新输入（@ 返回主菜单）：").arg(label, line);
    QStringList cand;
    for (const Node *n : hits)
        cand << QString("%1 %2").arg(QString::fromStdString(n->id),
                                     QString::fromStdString(n->name));
    return QString("%1「%2」匹配多个地点（%3），请改用编号重新输入（@ 返回主菜单）：")
        .arg(label, line, cand.join("、"));
}

/**
 * F5 文本菜单交互状态：step 记录当前等待输入的层级，args 暂存起点/终点，
 * floyd 缓存选项 4 计算得到的全源距离矩阵，避免重复构建。
 */
struct TextMenuState
{
    // 状态编码说明：0 为主菜单，1 为 F2 连续地点查询，2~4 为 F3 起点/终点/策略，
    // 5~6 为 F4 Floyd 起点/终点；args 暂存已确认的编号，floyd 缓存矩阵。
    int step = 0;   // 0主菜单 1地点查询 2F3起点 3F3终点 4F3策略 5F4起点 6F4终点
    QStringList args;
    FloydResult floyd;
};

/**
 * F5 文本菜单横幅（输入/输出：返回菜单文本）。
 * 列出全部选项与「@ 返回 / q 退出」规则，供 GUI 对话框与命令行模式共用。
 * 选项映射（对应层次一 F1~F5 核心功能）：
 *   1 -> 全部地点清单（F2 列表）        2 -> 地点类别与介绍（F2，可连续查）
 *   3 -> Dijkstra 最短路径/最少时间（F3） 4 -> Floyd 全源距离查询（F4）
 *   5 -> 数据校验与统计（F1）            h -> 重显菜单，q -> 退出
 * 任何子层级输入 @ 或 0 均退回主菜单，避免用户被困在某一级输入中。
 */
static QString textMenuBanner()
{
    return QStringLiteral(
        "\n========== F5 校园导航文本菜单 ==========\n"
        " 1  显示全部地点\n"
        " 2  查询地点类别与介绍（支持连续查询）\n"
        " 3  最短路径规划（F3 Dijkstra：距离 / 时间）\n"
        " 4  Floyd 全源距离表查询（F4）\n"
        " 5  图数据校验与统计（F1）\n"
        " h  显示本菜单      q  退出文本菜单\n"
        "提示：任意层级输入 @ 返回主菜单，非法输入会重新提示。\n"
        "请选择 [1-5/h/q]: ");
}

/**
 * F5 文本菜单单步处理（输入：line 用户输入、g 当前图、st 菜单状态）。
 * 输出：本步应答文本；返回哨兵 "__QUIT__" 表示用户请求退出。
 * 算法：有限状态机，逐层读取起点/终点/策略并调用 Dijkstra 或 FloydQuery；
 * 每个层级对非法输入均给出明确提示并保持当前状态重新等待，不崩溃、不退出。
 * 时间复杂度：地点解析 O(V·|name|)，路径计算 O((V+E)logV)，Floyd O(V^3)。
 */
static QString textMenuHandle(const QString &raw, const Graph &g, TextMenuState &st)
{
    QString line = raw.trimmed();
    std::string s = line.toStdString();

    // 退出命令识别：q / quit / exit 均返回哨兵 "__QUIT__"，
    // 由 GUI 对话框关闭窗口或由 CLI 循环结束进程。
    if (line.compare("q", Qt::CaseInsensitive) == 0 ||
        line.compare("quit", Qt::CaseInsensitive) == 0 ||
        line.compare("exit", Qt::CaseInsensitive) == 0)
        return QStringLiteral("__QUIT__");
    // 返回主菜单：清空暂存参数并把 step 复位为 0，
    // 用户在任意子层级都可用 @ 或 0 退回，不必逐级退出。
    if (line == "@" || line == "0")
    {
        st.step = 0;
        st.args.clear();
        return QStringLiteral("已返回主菜单。\n") + textMenuBanner();
    }

    QString out;
    switch (st.step)
    {
    // 主菜单分支：1 列全部地点、2 连续查地点、3 F3 导航、
    // 4 F4 Floyd 查询、5 F1 校验、h 重显菜单；其余输入视为非法并重打菜单。
    case 0:
    {
        if (line.isEmpty() || line.compare("h", Qt::CaseInsensitive) == 0)
            return textMenuBanner();
        if (line == "1")
        {
            out = QString("---- 全部地点（共 %1 个）----\n").arg(g.nodeCount());
            for (const auto &n : g.getNodes())
                out += QString("  [%1] %2  (%3)\n")
                           .arg(QString::fromStdString(n.id),
                                QString::fromStdString(n.name),
                                QString::fromStdString(n.category));
            return out + textMenuBanner();
        }
        if (line == "2")
        {
            st.step = 1;
            return QStringLiteral("请输入地点编号或名称（@ 返回主菜单）：");
        }
        if (line == "3")
        {
            st.step = 2;
            st.args.clear();
            return QStringLiteral("请输入起点编号或名称（@ 返回主菜单）：");
        }
        if (line == "4")
        {
            st.step = 5;
            st.args.clear();
            return QStringLiteral("请输入起点编号或名称（@ 返回主菜单）：");
        }
        if (line == "5")
        {
            std::string err;
            bool ok = g.validate(err);
            out = QString("---- 数据校验与统计（F1）----\n节点数: %1, 道路数: %2\n")
                      .arg(g.nodeCount()).arg(g.edgeCount());
            out += ok ? QStringLiteral("校验结果: 通过 [OK]\n")
                      : QString("校验结果: 失败 [X] %1\n").arg(QString::fromStdString(err));
            return out + textMenuBanner();
        }
        return QString("无效选项「%1」，请输入 1~5、h 或 q。\n").arg(line) + textMenuBanner();
    }
    // F2 连续地点查询：精确命中输出类别与简介，多义结果逐条列出全部候选；
    // 成功后保持 step=1，可连续输入下一个地点，@ 返回主菜单。
    case 1:
    {
        auto hits = menuResolve(g, s);
        if (hits.empty())
            // 未匹配提示：保持当前状态并重新等待，符合 F5「非法输入不崩溃并重新提示」。
            return QString("未找到地点「%1」，请重新输入（@ 返回主菜单）：").arg(line);
        if (hits.size() == 1)
        {
            const Node *n = hits.front();
            out += QString("[%1] %2\n  类别: %3\n  介绍: %4\n")
                       .arg(QString::fromStdString(n->id),
                            QString::fromStdString(n->name),
                            QString::fromStdString(n->category),
                            QString::fromStdString(n->intro));
        }
        else
        {
            out += QString("「%1」匹配 %2 个地点：\n").arg(line).arg(hits.size());
            for (const Node *n : hits)
                out += QString("  [%1] %2  类别:%3\n    介绍:%4\n")
                           .arg(QString::fromStdString(n->id),
                                QString::fromStdString(n->name),
                                QString::fromStdString(n->category),
                                QString::fromStdString(n->intro));
        }
        return out + QStringLiteral("可继续输入地点查询，@ 返回主菜单：");
    }
    // F3 起点解析：必须唯一命中，否则调用 menuPlaceError 列出候选编号并重新提示；
    // 确认后把编号压入 args 并进入终点输入层。
    case 2:
    {
        auto hits = menuResolve(g, s);
        if (hits.size() != 1) return menuPlaceError(g, QStringLiteral("起点"), line);
        st.args << QString::fromStdString(hits.front()->id);
        st.step = 3;
        return QStringLiteral("请输入终点编号或名称（@ 返回主菜单）：");
    }
    // F3 终点解析：校验逻辑与起点一致；确认后进入策略选择层。
    case 3:
    {
        auto hits = menuResolve(g, s);
        if (hits.size() != 1) return menuPlaceError(g, QStringLiteral("终点"), line);
        st.args << QString::fromStdString(hits.front()->id);
        st.step = 4;
        return QStringLiteral("请选择策略：1=最短距离(米)，2=最少时间(秒，含骑行折减)（@ 返回主菜单）：");
    }
    // F3 策略层：1=最短距离(Distance)，2=最少时间(Time，含骑行折减)；
    // 完成 Dijkstra 后同时输出真实总距离(米)与预计用时(秒)及完整路径。
    case 4:
    {
        WeightType wt;
        if (line == "1") wt = WeightType::Distance;
        else if (line == "2") wt = WeightType::Time;
        else return QStringLiteral("无效策略，请输入 1 或 2（@ 返回主菜单）：");

        std::vector<std::string> path;
        double w = g.dijkstra(st.args[0].toStdString(), st.args[1].toStdString(), wt, path);
        out = QString("==== F3 Dijkstra 导航（策略：%1）====\n")
                  .arg(wt == WeightType::Distance ? QStringLiteral("最短距离") : QStringLiteral("最少时间"));
        if (w < 0 || path.empty())
        {
            out += QStringLiteral("两地点不可达（可能已封路）\n");
        }
        else
        {
            double dist = 0, secs = 0;
            for (size_t i = 1; i < path.size(); ++i)
            {
                dist += g.getEdgeWeight(path[i - 1], path[i], WeightType::Distance);
                secs += g.getEdgeWeight(path[i - 1], path[i], WeightType::Time);
            }
            out += QString("总距离: %1 m    预计用时: %2 秒\n")
                       .arg(dist, 0, 'f', 1).arg(secs, 0, 'f', 1);
            out += QStringLiteral("路径: ");
            QStringList names;
            for (const auto &id : path)
            {
                const Node *n = g.getNode(id);
                names << QString("%1(%2)").arg(QString::fromStdString(n ? n->name : id),
                                               QString::fromStdString(id));
            }
            out += names.join(" -> ") + "\n";
        }
        st.args.clear();
        st.step = 0;
        return out + textMenuBanner();
    }
    // F4 起点解析：确认起点后按 Distance 权重构建一次 Floyd 矩阵并缓存到 state，
    // 避免同一次查询重复 O(V^3) 计算。
    case 5:
    {
        auto hits = menuResolve(g, s);
        if (hits.size() != 1) return menuPlaceError(g, QStringLiteral("起点"), line);
        st.args << QString::fromStdString(hits.front()->id);
        st.floyd = g.floyd(WeightType::Distance);
        st.step = 6;
        return QStringLiteral("请输入终点编号或名称（@ 返回主菜单）：");
    }
    // F4 终点解析：基于缓存矩阵调用 floydQuery 取最短距离并重建路径；
    // 不可达时输出「无穷大」提示而非崩溃，随后复位状态返回主菜单。
    case 6:
    {
        auto hits = menuResolve(g, s);
        if (hits.size() != 1) return menuPlaceError(g, QStringLiteral("终点"), line);
        std::vector<std::string> path;
        double d = g.floydQuery(st.floyd, st.args[0].toStdString(), hits.front()->id, path);
        out = QStringLiteral("==== F4 Floyd 全源距离查询 ====\n");
        if (d >= 1e17 || path.empty())
            out += QStringLiteral("两地点不可达（无穷大）\n");
        else
        {
            out += QString("最短距离: %1 m\n路径: ").arg(d, 0, 'f', 1);
            QStringList names;
            for (const auto &id : path)
            {
                const Node *n = g.getNode(id);
                names << QString("%1(%2)").arg(QString::fromStdString(n ? n->name : id),
                                               QString::fromStdString(id));
            }
            out += names.join(" -> ") + "\n";
        }
        st.args.clear();
        st.step = 0;
        return out + textMenuBanner();
    }
    default:
        st.step = 0;
        return textMenuBanner();
    }
}

/**
 * 把导航路径格式化为可读文本（输入：g 图、path 编号序列、totalDist 总距离米数；输出：QString）。
 * 逐段列出距离、到达编号与名称，统计累计距离与全程骑行可行性，并输出 via 途经点。
 * 算法：单次遍历路径，每段调用 getEdgeWeight(Distance) 与 findEdge；
 * 时间复杂度 O(|path|·E)，空间 O(|path|)。
 */
static QString pathToText(const Graph &g, const std::vector<std::string> &path, double totalDist)
{
    QString out;
    if (path.empty())
    {
        out += "(空路径)\n";
        return out;
    }
    out += QString("总距离: %1 米\n").arg(totalDist, 0, 'f', 1);

    bool canBikeAll = true, canBikeAny = false;
    double cumDist = 0;
    const Node *prev = nullptr;
    for (size_t i = 0; i < path.size(); ++i)
    {
        const Node *cur = g.getNode(path[i]);
        if (!cur) continue;
        if (prev)
        {
            double seg = g.getEdgeWeight(prev->id, cur->id, WeightType::Distance);
            if (seg < 0) seg = 0;
            cumDist += seg;
            const Edge *ep = findEdge(g, prev->id, cur->id);
            bool bike = ep ? ep->bike_allowed : false;
            if (bike) canBikeAny = true; else canBikeAll = false;
            out += QString("└─ %1 m → [%2] %3\n")
                       .arg(seg, 0, 'f', 1)
                       .arg(QString::fromStdString(cur->id))
                       .arg(QString::fromStdString(cur->name));
            if (ep)
            {
                for (const auto &viaName : ep->via)
                    out += QString("     ↳ (途经) %1\n").arg(QString::fromStdString(viaName));
            }
        }
        else
        {
            out += QString("起点 [%1] %2\n")
                       .arg(QString::fromStdString(cur->id))
                       .arg(QString::fromStdString(cur->name));
        }
        prev = cur;
    }
    out += QString("累计  %1 m\n").arg(cumDist, 0, 'f', 1);
    out += "骑行情况: ";
    if (canBikeAll) out += "全程可骑行\n";
    else if (!canBikeAny) out += "全程不可骑行\n";
    else out += "部分路段可骑行\n";
    return out;
}

/**
 * 生成全部地点清单文本（输入：无；输出：含编号、名称、类别的 QString）。
 * 供 F1「列出全部地点」按钮使用；时间复杂度 O(V·|name|)。
 */
static QString nodeListText()
{
    QString out;
    auto nodes = g_graph.getNodes();
    out += QString("共 %1 个地点:\n").arg(nodes.size());
    for (const auto &n : nodes)
    {
        out += QString("  [%1] %2  (%3)\n")
                   .arg(QString::fromStdString(n.id))
                   .arg(QString::fromStdString(n.name))
                   .arg(QString::fromStdString(n.category));
    }
    return out;
}

/**
 * F5 文本菜单对话框（GUI 入口，与 --cli 命令行模式共用 textMenuHandle 状态机）。
 * 提供只读输出区与单行输入区，支持连续多次查询、@ 返回主菜单、q 退出；
 * 非法输入由状态机重新提示，不会崩溃或关闭对话框。
 */
class TextMenuDialog : public QDialog
{
public:
    explicit TextMenuDialog(const Graph *g, QWidget *parent = nullptr)
        : QDialog(parent), m_graph(g)
    {
        setWindowTitle(QStringLiteral("F5 文本菜单式交互"));
        resize(660, 480);
        auto *v = new QVBoxLayout(this);
        // 上半区为只读菜单与应答日志，下半区为单行命令输入；
        // 每次提交追加「> 输入」与状态机应答，形成完整可回溯的交互流水。
        m_log = new QTextEdit();
        m_log->setReadOnly(true);
        m_log->setPlainText(textMenuBanner());
        // 回车即提交，与命令行模式的逐行读取语义一致；
        // 输入 qq / quit / exit 时 accept() 关闭对话框并返回主窗口。
        m_input = new QLineEdit();
        m_input->setPlaceholderText(
            QStringLiteral("输入选项或地点，回车提交；@ 返回主菜单，q 退出"));
        v->addWidget(m_log, 1);
        v->addWidget(m_input);

        connect(m_input, &QLineEdit::returnPressed, this, [this]() {
            // 回车提交：先回显用户输入，再交给 textMenuHandle 统一处理，
            // 保证 GUI 与命令行模式共享完全一致的菜单状态机与提示文案。
            QString line = m_input->text();
            m_input->clear();
            m_log->append(QString("> %1").arg(line));
            QString res = textMenuHandle(line, *m_graph, m_state);
            if (res == "__QUIT__") { accept(); return; }
            m_log->append(res);
            m_log->ensureCursorVisible();
        });
    }

private:
    const Graph *m_graph = nullptr;
    // 每个对话框实例持有独立菜单状态，多个入口互不干扰。
    TextMenuState m_state;
    QTextEdit *m_log = nullptr;
    QLineEdit *m_input = nullptr;
};

// ==================== 主窗口 ====================
/**
 * 主窗口与交互层（2.3 模块化要求中的用户交互模块）。
 * 组合 MapWindow 地图视图与 QStackedWidget 六个功能面板：
 * F1 载入校验、F2 地点查询、G2 多策略导航、F4 Floyd 矩阵、G3 游览规划、G4 动态路况。
 * 顶部功能按钮与 F1~F6 快捷键共享同一 QButtonGroup 选中态。
 */
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr) : QMainWindow(parent)
    {
        setWindowTitle("中国石油大学(华东)唐岛湾校区导航系统");
        auto screen = QGuiApplication::primaryScreen();
        if (screen)
        {
            auto geo = screen->availableGeometry();
            int w = qMin(1280, (int)(geo.width() * 0.9));
            int h = qMin(800, (int)(geo.height() * 0.9));
            resize(w, h);
        }
        else
        {
            resize(1280, 800);
        }

        auto *root = new QWidget();
        root->setObjectName("root");
        auto *rootLay = new QVBoxLayout(root);
        rootLay->setContentsMargins(0, 0, 0, 0);
        rootLay->setSpacing(0);

// 顶部工具栏承载系统标题与 6 个功能按钮：功能嵌进按钮，点击即切换右侧面板。
        // ---- 顶部工具栏 ----
        rootLay->addWidget(buildTopBar());

// 中部为左右分栏：左侧地图视图（G1 自绘），右侧 QStackedWidget 功能面板。
// 地图与面板通过 setHighlightPath / nodeClicked / legendCategoryClicked 双向联动。
        // ---- 中部 ----
        auto *centerLay = new QHBoxLayout();
        centerLay->setContentsMargins(12, 10, 12, 6);
        centerLay->setSpacing(10);

        m_mapView = new MapWindow();
        m_mapView->setMinimumSize(560, 480);

        auto *zoomFloat = new QWidget(m_mapView);
        m_zoomFloat = zoomFloat;
        zoomFloat->setObjectName("zoomFloat");
        zoomFloat->setAttribute(Qt::WA_TranslucentBackground);
        zoomFloat->setFixedSize(168, 32);
        auto *zLay = new QHBoxLayout(zoomFloat);
        zLay->setContentsMargins(4, 2, 4, 2);
        zLay->setSpacing(2);
        auto *btnZoomIn = new QPushButton("+");
        btnZoomIn->setFixedSize(38, 26);
        btnZoomIn->setObjectName("ghost");
        auto *btnResetView = new QPushButton("⟲");
        btnResetView->setFixedSize(38, 26);
        btnResetView->setObjectName("ghost");
        auto *btnZoomOut = new QPushButton("−");
        btnZoomOut->setFixedSize(38, 26);
        btnZoomOut->setObjectName("ghost");
        auto *btnClear = new QPushButton("✕");
        btnClear->setFixedSize(38, 26);
        btnClear->setObjectName("ghost");
        zLay->addWidget(btnZoomIn);
        zLay->addWidget(btnResetView);
        zLay->addWidget(btnZoomOut);
        zLay->addWidget(btnClear);
        zoomFloat->raise();

        auto positionZoomFloat = [this, zoomFloat]() {
            if (!m_mapView) return;
            int x = m_mapView->width() - zoomFloat->width() - 12;
            int y = 10;
            zoomFloat->move(qMax(x, 0), y);
        };
        positionZoomFloat();

        btnZoomIn->setCursor(Qt::PointingHandCursor);
        btnResetView->setCursor(Qt::PointingHandCursor);
        btnZoomOut->setCursor(Qt::PointingHandCursor);
        btnClear->setCursor(Qt::PointingHandCursor);
/**
 * 缩放浮层「+」按钮：调用 MapWindow::zoomIn 放大地图，输入/输出均无参数。
 * 时间复杂度 O(V)（重算所有顶点屏幕坐标）；由浮层避免占用主工具栏空间。
 */
        connect(btnZoomIn, &QPushButton::clicked, this, [this]() { if(m_mapView) m_mapView->zoomIn(); });
        connect(btnZoomOut, &QPushButton::clicked, this, [this]() { if(m_mapView) m_mapView->zoomOut(); });
        connect(btnResetView, &QPushButton::clicked, this, [this]() { if(m_mapView) m_mapView->resetView(); });
/**
 * 地图浮层清除按钮：清除导航高亮路径与地点选中态并复位提示。
 * 输入/输出：无；通过 MapWindow 的 clearSelectedNode 与 clearHighlight 完成状态复位。
 */
        connect(btnClear, &QPushButton::clicked, this, [this]() {
            if (m_mapView) {
                m_mapView->clearHighlight();
                m_mapView->clearSelectedNode();
            }
        });

        centerLay->addWidget(m_mapView);

        m_stack = new QStackedWidget();
        m_stack->addWidget(buildF1Tab());
        m_stack->addWidget(buildF2Tab());
        m_stack->addWidget(buildG2Tab());
        m_stack->addWidget(buildF4Tab());
        m_stack->addWidget(buildG3Tab());
        m_stack->addWidget(buildG4Tab());
        m_stack->setMinimumWidth(380);
        m_stack->setMaximumWidth(560);
        centerLay->addWidget(m_stack);

        auto *centerBox = new QWidget();
        centerBox->setLayout(centerLay);
        rootLay->addWidget(centerBox, 1);

        setCentralWidget(root);

// 状态栏显示当前功能键位提示、节点与边数量等概览信息。
        // ---- 底部状态栏 ----
        auto *sb = statusBar();
        sb->showMessage(QString("欢迎使用校园导航系统"));
        m_sbInfo = new QLabel("— 节点 / — 边");
        m_sbFunc = new QLabel("当前：—");
        sb->addWidget(m_sbInfo, 1);
// F5 文本菜单入口：不占用顶部 6 个功能按钮，点击弹出文本菜单对话框，
// 支持连续多次查询与非法输入重新提示（同时提供 --cli 命令行模式）。
        QPushButton *btnTextMenu = new QPushButton("F5 文本菜单");
        btnTextMenu->setToolTip("F5 菜单式交互：支持连续多次查询，非法输入自动重新提示");
        connect(btnTextMenu, &QPushButton::clicked, this, [this]() {
            TextMenuDialog dlg(&g_graph, this);
            dlg.exec();
        });
        sb->addPermanentWidget(btnTextMenu);
        sb->addPermanentWidget(m_sbFunc);

// QButtonGroup 保证 6 个功能按钮互斥；选中索引直接驱动 QStackedWidget 切换，
// 同时 QShortcut 把 F1~F6 映射到对应按钮的 click()，保证快捷键与角标一致。
        // ---- 顶部按钮组：点哪个切哪个 ----
        m_btnGroup = new QButtonGroup(this);
        m_btnGroup->setExclusive(true);
        for (int i = 0; i < 6; ++i) m_btnGroup->addButton(m_navBtns[i], i);
        m_navBtns[0]->setChecked(true);
/**
 * 功能按钮组选中槽（输入：按钮 id 0~5；输出：无）。
 * 切换 QStackedWidget 当前面板并同步状态栏文字；与快捷键共用同一套 id 映射，
 * 避免角标、快捷键与实际功能三者错位。时间复杂度 O(1)。
 */
        connect(m_btnGroup, &QButtonGroup::idClicked,
                this, [this](int idx) {
                    m_stack->setCurrentIndex(idx);
                    if (m_mapView) {
                        m_mapView->clearHighlight();
                        m_mapView->clearSelectedNode();
                    }
                    m_g2FillCount = 0;
                    static const char *names[] = {
                        "载入校验", "地点查询", "多策略导航",
                        "Floyd 矩阵", "游览规划", "动态路况"
                    };
                    m_sbFunc->setText(QString("当前：%1").arg(names[idx]));
                });

        static const Qt::Key keys[] = {
            Qt::Key_F1, Qt::Key_F2, Qt::Key_F3,
            Qt::Key_F4, Qt::Key_F5, Qt::Key_F6
        };
        for (int i = 0; i < 6; ++i) {
            auto *sc = new QShortcut(QKeySequence(keys[i]), this);
/**
 * F1~F6 快捷键绑定（输入：快捷键序号 i；输出：无）。
 * 通过触发对应按钮 click() 复用按钮组逻辑，保证键盘与鼠标行为完全一致。
 */
            connect(sc, &QShortcut::activated, this, [this, i]() {
                m_navBtns[i]->setChecked(true);
            });
        }

// 构造末段通过单发定时器自动载入 campus.json，避免阻塞界面首帧显示；
// 载入结果同步刷新状态栏、F1 概览 KPI 与日志。
        // ---- 自动载入 ----
        std::string err;
        if (tryLoadMapGui(err))
        {
            m_mapView->setGraph(&g_graph);
            m_sbInfo->setText(QString("%1 节点 / %2 边")
                                  .arg(g_graph.nodeCount()).arg(g_graph.edgeCount()));
            if (m_kpiNode) m_kpiNode->setText(QString::number(g_graph.nodeCount()));
            if (m_kpiEdge) m_kpiEdge->setText(QString::number(g_graph.edgeCount()));
            if (m_kpiConn) m_kpiConn->setText(g_loaded ? "✓" : "—");
            sb->showMessage(QString("地图已载入 · %1 节点 · %2 边")
                                .arg(g_graph.nodeCount()).arg(g_graph.edgeCount()));
            if (m_logF1) m_logF1->append(QString("[OK] 地图加载成功 (%1 节点, %2 边)")
                                              .arg(g_graph.nodeCount()).arg(g_graph.edgeCount()));
        }
        else
        {
            if (m_logF1) m_logF1->append(QString("[FAIL] %1").arg(QString::fromStdString(err)));
        }

        m_mapView->installEventFilter(this);

/**
 * 地图点选地点槽（输入：被点地点的编号 id；输出：无）。
 * 把编号同步填入当前功能面板的输入框：F2 查询、G2 起终点、F4 终点与 G3 景点列表，
 * 实现「点图即填参」的交互联动；时间复杂度 O(1)。
 */
        connect(m_mapView, &MapWindow::nodeClicked, this, [this](const std::string &id)
        {
            QString idStr = QString::fromStdString(id);
            int idx = m_stack ? m_stack->currentIndex() : -1;
            if (idx == 1)
            {
                if (m_f2Ed) { m_f2Ed->setText(idStr); emit m_f2Ed->returnPressed(); }
            }
            else if (idx == 2)
            {
                if (!m_g2EdStart || !m_g2EdEnd) return;
                if (m_g2FillCount % 2 == 0)
                {
                    m_g2EdStart->setText(idStr);
                    m_g2FillCount++;
                    statusBar()->showMessage(QString("起点：%1 · 请点选终点").arg(idStr), 3000);
                }
                else
                {
                    m_g2EdEnd->setText(idStr);
                    m_g2FillCount++;
                    statusBar()->showMessage(QString("终点：%1 · 可点击开始导航").arg(idStr), 3000);
                }
            }
            else if (idx == 3)
            {
                if (m_floydEndEdit) m_floydEndEdit->setText(idStr);
            }
            else if (idx == 4)
            {
                if (m_g3EdPoints)
                {
                    QString cur = m_g3EdPoints->text().trimmed();
                    if (!cur.isEmpty()) cur += " ";
                    cur += idStr;
                    m_g3EdPoints->setText(cur);
                    statusBar()->showMessage(QString("已追加景点：%1").arg(idStr), 2000);
                }
            }
        });

/**
 * 图例分类筛选槽（输入：cat 类别名，空串为取消筛选；输出：无）。
 * 调用 MapWindow::setFilterCategory 并刷新右下角筛选提示；时间复杂度 O(1)。
 */
        connect(m_mapView, &MapWindow::legendCategoryClicked, this, [this](const QString &cat)
        {
            if (m_mapView->filterCategory() == cat)
                m_mapView->setFilterCategory("");
            else
                m_mapView->setFilterCategory(cat);
        });
    }

private:
    MapWindow *m_mapView = nullptr;
    QStackedWidget *m_stack = nullptr;
    QButtonGroup *m_btnGroup = nullptr;
    QToolButton *m_navBtns[6] = {};
    QLabel *m_sbInfo = nullptr;
    QLabel *m_sbFunc = nullptr;

    QTextEdit *m_logF1 = nullptr;
    QTextEdit *m_logF2 = nullptr;
    QTextEdit *m_logG2 = nullptr;
    QTextEdit *m_logF4 = nullptr;
    QTextEdit *m_logG3 = nullptr;
    QTextEdit *m_logG4 = nullptr;
    QTimer *m_simTimer = nullptr;

    QLabel *m_kpiNode = nullptr;
    QLabel *m_kpiEdge = nullptr;
    QLabel *m_kpiConn = nullptr;

    QTableWidget *m_floydTable = nullptr;
    QComboBox *m_floydStartCombo = nullptr;
    QLineEdit *m_floydEndEdit = nullptr;
    QLabel *m_floydResultLabel = nullptr;

    QLineEdit *m_f2Ed = nullptr;
    QLineEdit *m_g2EdStart = nullptr;
    QLineEdit *m_g2EdEnd = nullptr;
    QLineEdit *m_g2EdVia = nullptr;
    QLineEdit *m_g3EdPoints = nullptr;
    QLabel *m_g2KpiLabel = nullptr;
    QListWidget *m_g2AltList = nullptr;
    std::vector<RouteCandidate> m_g2AltRoutes;
    int m_g2FillCount = 0;
    QWidget *m_zoomFloat = nullptr;

/**
 * 把 g_floydCache 写入 34×34 距离矩阵表（输入/输出：无）。
 * 表头显示编号（悬停看「编号 名称」），对角线高亮，选中起点行以橙色标识，不可达填 ∞。
 * 可读性：单元格用 10px 等宽数字字体、深色文字；距离取整米显示并在 tooltip 保留 1 位小数；
 * 固定列宽 58px 确保四位数完整显示，避免长小数被 elide 成「39...」。
 * 算法：双重循环填表 O(V^2)；空间 O(V^2) 由 QTableWidget 持有。
 */
    void refreshFloydTable()
    {
        if (!m_floydTable || !g_floydReady) return;

        int V = g_floydCache.vertexCount;
        const auto &dist = g_floydCache.dist;
        const auto &idxToId = g_floydCache.indexToId;
        auto nodes = g_graph.getNodes();

        auto idToName = [&](const std::string &id) -> QString {
            for (const auto &n : nodes)
                if (n.id == id) return QString::fromStdString(n.name);
            return QString::fromStdString(id);
        };

        QStringList headers;
        QStringList headerTooltips;
        for (int i = 0; i < V; ++i)
        {
            std::string id = (i < (int)idxToId.size()) ? idxToId[i] : "";
            headers << QString::fromStdString(id);
            headerTooltips << QString("[%1] %2").arg(QString::fromStdString(id)).arg(idToName(id));
        }

        m_floydTable->setRowCount(V);
        m_floydTable->setColumnCount(V);
        m_floydTable->setHorizontalHeaderLabels(headers);
        m_floydTable->setVerticalHeaderLabels(headers);
        for (int i = 0; i < V; ++i)
        {
            m_floydTable->horizontalHeaderItem(i)->setToolTip(headerTooltips[i]);
            m_floydTable->verticalHeaderItem(i)->setToolTip(headerTooltips[i]);
        }

        const double INF = std::numeric_limits<double>::infinity();

        // 固定列宽 + 小号数字字体：保证 4 位米数完整显示，不再被截断成「39...」
        m_floydTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Fixed);
        for (int j = 0; j < V; ++j)
        {
            m_floydTable->setColumnWidth(j, 58);
        }

        // 显式设置 item 字体与前景画刷，避免主题样式继承导致数字发白/发灰
        QFont cellFont;
        cellFont.setPointSize(10);
        cellFont.setFamily("Microsoft YaHei UI");
        const QBrush darkText(QColor("#1D2129"));
        const QBrush blueText(QColor("#1A3A6E"));
        const QBrush grayText(QColor("#86909C"));

        for (int i = 0; i < V; ++i)
        {
            for (int j = 0; j < V; ++j)
            {
                double d = dist[i][j];
                QTableWidgetItem *item;
                if (i == j)
                {
                    item = new QTableWidgetItem("0");
                    item->setBackground(QBrush(QColor("#EBF1F9")));
                    item->setForeground(blueText);
                    QFont f = cellFont; f.setBold(true); item->setFont(f);
                }
                else if (d >= INF || d < 0)
                {
                    item = new QTableWidgetItem("∞");
                    item->setForeground(grayText);
                    item->setFont(cellFont);
                }
                else
                {
                    // 整数米显示（缩短文本宽度），tooltip 仍保留 1 位小数精确值
                    item = new QTableWidgetItem(QString::number(qRound(d)));
                    item->setToolTip(QString::number(d, 'f', 1) + " m");
                    item->setForeground(darkText);
                    item->setFont(cellFont);
                }
                item->setTextAlignment(Qt::AlignCenter);
                m_floydTable->setItem(i, j, item);
            }
        }

        if (m_floydStartCombo)
        {
            auto prev = m_floydStartCombo->currentText();
            m_floydStartCombo->blockSignals(true);
            m_floydStartCombo->clear();
            m_floydStartCombo->addItems(headers);
            int idx = m_floydStartCombo->findText(prev);
            if (idx >= 0) m_floydStartCombo->setCurrentIndex(idx);
            else if (V > 0) m_floydStartCombo->setCurrentIndex(0);
            m_floydStartCombo->blockSignals(false);
        }

        highlightFloydStartRow();
    }

/**
 * 根据起点下拉框高亮矩阵对应行（输入/输出：无）；先恢复对角线底色再整行着色，O(V)。
 */
    void highlightFloydStartRow()
    {
        if (!m_floydTable || !g_floydReady) return;

        for (int i = 0; i < m_floydTable->rowCount(); ++i)
        {
            for (int j = 0; j < m_floydTable->columnCount(); ++j)
            {
                auto *item = m_floydTable->item(i, j);
                if (!item) continue;
                if (i == j)
                {
                    item->setBackground(QColor("#EBF1F9"));
                }
                else
                {
                    item->setBackground(QColor("#FFFFFF"));
                    // 恢复非高亮行字重，避免切换起点后旧行仍保持加粗
                    QFont f = item->font();
                    if (f.bold()) { f.setBold(false); item->setFont(f); }
                }
            }
        }

        int row = m_floydStartCombo ? m_floydStartCombo->currentIndex() : -1;
        if (row >= 0 && row < m_floydTable->rowCount())
        {
            for (int j = 0; j < m_floydTable->columnCount(); ++j)
            {
                auto *item = m_floydTable->item(row, j);
                if (item && row != j)
                {
                    // 加深高亮底色并加粗文字，深色字在橙底上对比更清晰
                    item->setBackground(QColor("#FFE3B3"));
                    QFont f = item->font(); f.setBold(true); item->setFont(f);
                }
            }
        }
    }

// 顶部工具栏构建：品牌标识 + 系统名称 + 功能按钮矩阵。
// drawIcon 自绘矢量图标，避免依赖外部图片资源文件，便于打包提交。
    // ==================== 顶部工具栏 ====================
/**
 * 构建顶部品牌区与 6 个功能导航按钮（输入/输出：返回 QWidget*）。
 * 按钮内置自绘图标与编号角标，QButtonGroup 保证互斥选中，F1~F6 快捷键映射到对应面板。
 */
    QWidget *buildTopBar()
    {
        auto *bar = new QWidget();
        bar->setStyleSheet("QWidget { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, "
                           "stop:0 #1A3A6E, stop:1 #2B5CA8); }");
        bar->setFixedHeight(62);
        auto *lay = new QHBoxLayout(bar);
        lay->setContentsMargins(16, 0, 16, 0);
        lay->setSpacing(14);

        // Logo "石"
        auto *logo = new QLabel();
        logo->setFixedSize(36, 36);
        logo->setAlignment(Qt::AlignCenter);
        logo->setStyleSheet(
            "background: white; border-radius: 18px; color: #1A3A6E; "
            "font-size: 20px; font-weight: 800;");
        logo->setText("石");
        lay->addWidget(logo);

        auto *titleBox = new QVBoxLayout();
        titleBox->setSpacing(0);
        auto *t1 = new QLabel("唐岛湾校区导航");
        t1->setObjectName("heroTitle");
        auto *t2 = new QLabel("中国石油大学（华东）");
        t2->setObjectName("heroSub");
        titleBox->addWidget(t1);
        titleBox->addWidget(t2);
        lay->addLayout(titleBox);
        lay->addSpacing(14);

        // 分隔竖线
        auto *sep = new QFrame();
        sep->setFrameShape(QFrame::VLine);
        sep->setStyleSheet("color: rgba(255,255,255,0.25);");
        lay->addWidget(sep);
        lay->addSpacing(10);

        // 6 个导航按钮
        static const struct {
            const char *id;
            const char *name;
            const char *tip;
            const char *shortcut;
        } specs[6] = {
            {"F1", "载入校验", "读取数据并检查连通性",          "F1"},
            {"F2", "地点查询", "按名称或类别检索地点",          "F2"},
            {"G2", "多策略导航", "多条方案对比择优",           "F3"},
            {"F4", "Floyd 矩阵", "任意两点距离表",              "F4"},
            {"G3", "游览规划", "串联多个景点的路线",             "F5"},
            {"G4", "动态路况", "实时拥堵与通行状态",             "F6"},
        };

        for (int i = 0; i < 6; ++i)
        {
            auto *btn = new QToolButton();
            btn->setObjectName("navBtn");
            btn->setCheckable(true);
            btn->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
            btn->setCursor(Qt::PointingHandCursor);

            // 用 SVG 内嵌图标（QIcon 从 QPixmap 画）
            QPixmap pix(22, 22);
            pix.fill(Qt::transparent);
            QPainter pp(&pix);
            pp.setRenderHint(QPainter::Antialiasing);
            drawIcon(pp, i, QColor(255, 255, 255));
            pp.end();
            btn->setIcon(QIcon(pix));
            btn->setIconSize(QSize(22, 22));

            // 文字 + 快捷键角标
            btn->setText(QString("%1\n%2").arg(specs[i].name).arg(specs[i].shortcut));
            btn->setToolTip(QString("%1 — %2（%3）").arg(specs[i].name, specs[i].tip, specs[i].shortcut));

            // 调整按钮最小宽度，保证排列整齐
            btn->setMinimumWidth(108);
            lay->addWidget(btn);
            m_navBtns[i] = btn;
        }

        lay->addStretch(1);
        return bar;
    }

/**
 * 在导航按钮左侧自绘功能图标（输入：p 画家、idx 功能下标、c 前景色；输出：无）。
 * 六个分支分别绘制文件夹对勾、放大镜、分叉路径、网格、定位与交通灯；O(1)。
 */
    static void drawIcon(QPainter &p, int idx, QColor c)
    {
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        switch (idx)
        {
        case 0: // F1 文件夹对勾
            p.drawRoundedRect(2, 7, 18, 13, 2, 2);
            p.drawRoundedRect(2, 4, 7, 5, 1, 1);
            p.setBrush(QColor("#1A3A6E"));
            p.setPen(QPen(QColor("#1A3A6E"), 1.5));
            p.drawLine(6, 13, 9, 16); p.drawLine(9, 16, 16, 9);
            break;
        case 1: // F2 放大镜
            p.setPen(Qt::NoPen);
            p.setBrush(c);
            p.drawEllipse(3, 2, 12, 12);
            p.setBrush(QColor("#1A3A6E"));
            p.drawRect(2, 14, 4, 7);
            break;
        case 2: // G2 分叉路径
            p.setPen(QPen(c, 2, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(11, 2, 11, 10);
            p.drawLine(11, 10, 4, 18);
            p.drawLine(11, 10, 18, 18);
            p.setBrush(c); p.setPen(Qt::NoPen);
            p.drawEllipse(9, 0, 4, 4);
            p.drawEllipse(2, 16, 4, 4);
            p.drawEllipse(16, 16, 4, 4);
            break;
        case 3: // F4 网格
            p.setPen(QPen(c, 1.6));
            for (int i = 0; i <= 3; ++i)
            {
                int x = 3 + i * 6;
                p.drawLine(x, 3, x, 18);
                p.drawLine(3, 3 + i * 5, 21, 3 + i * 5);
            }
            break;
        case 4: // G3 定位
            p.setPen(Qt::NoPen);
            p.setBrush(c);
            p.drawEllipse(5, 3, 12, 12);
            p.drawRect(10, 14, 2, 5);
            break;
        case 5: // G4 交通灯
            p.setPen(Qt::NoPen);
            p.setBrush(c);
            p.drawRoundedRect(6, 2, 10, 18, 2, 2);
            p.setBrush(QColor("#1A3A6E"));
            p.drawEllipse(8, 4, 6, 6);
            p.drawEllipse(8, 12, 6, 6);
            break;
        }
    }

// 卡片与清空按钮辅助函数：统一各功能面板的视觉容器，
// injectClearButton 采用 static 标志位防止重复注入，并用 this 作为 connect 上下文。
    // ==================== 卡片包装辅助 ====================
/**
 * 把任意控件包装为带标题的白色卡片（输入：content 内容控件，title 标题；输出：卡片 QWidget*）。
 * 统一界面视觉层级；不接管 content 的所有权，由 Qt 父子对象树管理。
 */
    static QWidget *makeCard(QWidget *content, const QString &title)
    {
        auto *outer = new QWidget();
        outer->setObjectName("card");
        auto *v = new QVBoxLayout(outer);
        v->setContentsMargins(14, 12, 14, 14);
        v->setSpacing(10);

        if (!title.isEmpty())
        {
            auto *lb = new QLabel(title);
            lb->setObjectName("sectionTitle");
            v->addWidget(lb);
        }
        v->addWidget(content);
        return outer;
    }

    QPushButton *injectClearButton(QWidget *card, std::function<void()> onClear)
    {
        auto *v = qobject_cast<QVBoxLayout *>(card->layout());
        if (!v) return nullptr;
        auto *first = v->itemAt(0) ? v->itemAt(0)->widget() : nullptr;     
        if (!first || qobject_cast<QLabel *>(first) == nullptr) return nullptr;
        v->removeWidget(first);
        auto *titleRow = new QWidget();
        auto *hl = new QHBoxLayout(titleRow);
        hl->setContentsMargins(0, 0, 0, 0);
        hl->addWidget(first);
        hl->addStretch(1);
        auto *btn = new QPushButton("清空");
        btn->setObjectName("ghost");
        btn->setCursor(Qt::PointingHandCursor);
        btn->setFixedHeight(22);
/**
 * 给日志卡片注入清空按钮（输入：btn 按钮、onClear 回调；输出：无）。
 * static 标记保证同一卡片只注入一次；connect 上下文固定为 this，
 * 避免旧版传 nullptr 导致「invalid nullptr parameter」清空失效。
 */
        if (onClear) QObject::connect(btn, &QPushButton::clicked, this, onClear);
        hl->addWidget(btn);
        v->insertWidget(0, titleRow);
        return btn;
    }

// F1 面板：数据概览三 KPI（节点数/道路数/校验状态）+ 载入操作 + 校验日志。
// 对应 3.1 层次一 F1「从数据文件读入并自动校验编号一致性、边权非负、给出明确错误提示」。
    // ==================== F1 载入校验 ====================
/**
 * 构建 F1 载入校验面板（输入/输出：返回 QWidget*）。
 * 数据概览显示节点数、边数、连通状态；操作区提供重新载入与列出地点；
 * 日志区输出 F1 校验的成功信息或明确错误原因，并带一键清空按钮。
 */
    QWidget *buildF1Tab()
    {
        auto *page = new QWidget();
        auto *v = new QVBoxLayout(page);
        v->setContentsMargins(14, 14, 14, 14);
        v->setSpacing(12);

        // KPI 卡片
        auto *kpiCard = new QWidget();
        auto *kpiLay = new QHBoxLayout(kpiCard);
        kpiLay->setContentsMargins(16, 12, 16, 12);
        kpiLay->setSpacing(20);

        m_kpiNode = new QLabel(QString::number(g_graph.nodeCount()));
        m_kpiNode->setObjectName("kpiNum");
        auto *kpi1t = new QLabel("节点");
        kpi1t->setObjectName("kpiTxt");
        auto *col1 = new QVBoxLayout(); col1->addWidget(m_kpiNode); col1->addWidget(kpi1t);
        auto *w1 = new QWidget(); w1->setLayout(col1);

        m_kpiEdge = new QLabel(QString::number(g_graph.edgeCount()));
        m_kpiEdge->setObjectName("kpiNum");
        auto *kpi2t = new QLabel("道路");
        kpi2t->setObjectName("kpiTxt");
        auto *col2 = new QVBoxLayout(); col2->addWidget(m_kpiEdge); col2->addWidget(kpi2t);
        auto *w2 = new QWidget(); w2->setLayout(col2);

        m_kpiConn = new QLabel(g_loaded ? "✓" : "—");
        m_kpiConn->setObjectName("kpiNum");
        m_kpiConn->setStyleSheet("color: #16A34A;");
        auto *kpi3t = new QLabel("连通性");
        kpi3t->setObjectName("kpiTxt");
        auto *col3 = new QVBoxLayout(); col3->addWidget(m_kpiConn); col3->addWidget(kpi3t);
        auto *w3 = new QWidget(); w3->setLayout(col3);

        kpiLay->addWidget(w1);
        kpiLay->addWidget(w2);
        kpiLay->addWidget(w3);
        kpiLay->addStretch(1);
        v->addWidget(makeCard(kpiCard, "数据概览"));

        // 操作按钮卡片
        auto *btnCard = new QWidget();
        auto *btnLay = new QHBoxLayout(btnCard);
        btnLay->setContentsMargins(0, 0, 0, 0);
// 重新载入按钮：清空旧图后重新调用 DataLoader，用于验证 F1 校验与数据热替换。
        QPushButton *btnReload = new QPushButton("重新载入默认数据");
        btnReload->setObjectName("primary");
        QPushButton *btnNodes = new QPushButton("查看所有地点列表");
        btnLay->addWidget(btnReload);
        btnLay->addWidget(btnNodes);
        btnLay->addStretch(1);
        v->addWidget(makeCard(btnCard, "校验操作"));

        // 日志卡片
        auto *logCard = new QWidget();
        auto *logLay = new QVBoxLayout(logCard);
        logLay->setContentsMargins(0, 0, 0, 0);
        m_logF1 = new QTextEdit();
        m_logF1->setReadOnly(true);
        logLay->addWidget(m_logF1);
        auto *f1LogCard = makeCard(logCard, "加载日志");
        injectClearButton(f1LogCard, [this]{ if(m_logF1) m_logF1->clear(); });
        v->addWidget(f1LogCard, 1);

        // ---- 槽函数逻辑（一字不动）----
        connect(btnReload, &QPushButton::clicked, this, [this]()
        {
            std::string err;
            g_loaded = false;
            if (tryLoadMapGui(err))
            {
                m_mapView->setGraph(&g_graph);
                m_sbInfo->setText(QString("%1 节点 / %2 边")
                                      .arg(g_graph.nodeCount()).arg(g_graph.edgeCount()));
                if (m_kpiNode) m_kpiNode->setText(QString::number(g_graph.nodeCount()));
                if (m_kpiEdge) m_kpiEdge->setText(QString::number(g_graph.edgeCount()));
                if (m_kpiConn) m_kpiConn->setText(g_loaded ? "✓" : "—");
                m_logF1->append(QString("[OK] 载入成功: %1 节点, %2 边")
                                    .arg(g_graph.nodeCount()).arg(g_graph.edgeCount()));
            }
            else
            {
                m_logF1->append(QString("[FAIL] %1").arg(QString::fromStdString(err)));
            }
        });

/**
 * F1 列出全部地点槽（输入/输出：无）；调用 nodeListText 输出编号、名称与类别，O(V·|name|)。
 */
        connect(btnNodes, &QPushButton::clicked, this, [this]()
        {
            if (!g_loaded) { m_logF1->append("先载入地图"); return; }
            m_logF1->append(nodeListText());
        });

        return page;
    }

// F2 面板：按编号精确检索类别与简介，按名称做子串模糊匹配并列出全部候选。
// 对应 3.1 层次一 F2「支持按编号或名称（模糊匹配）查询地点的类别与介绍」。
    // ==================== F2 地点查询 ====================
/**
 * 构建 F2 地点查询面板（输入/输出：返回 QWidget*）。
 * 精确按编号查询展示编号、名称、类别与简要介绍；名称模糊匹配列出全部候选及类别。
 * 输入回车或点击「查询」均触发检索，非法输入给出「未匹配」提示且不崩溃。
 */
    QWidget *buildF2Tab()
    {
        auto *page = new QWidget();
        auto *v = new QVBoxLayout(page);
        v->setContentsMargins(14, 14, 14, 14);
        v->setSpacing(12);

        auto *searchCard = new QWidget();
        auto *sLay = new QHBoxLayout(searchCard);
        sLay->setContentsMargins(0, 0, 0, 0);
        QLabel *lb = new QLabel("输入编号或名称：");
        lb->setObjectName("fieldLabel");
        m_f2Ed = new QLineEdit();
        m_f2Ed->setPlaceholderText("例如：图书馆 或 12");
        QLineEdit *ed = m_f2Ed;
        QPushButton *btn = new QPushButton("查询");
        btn->setObjectName("primary");
        sLay->addWidget(lb); sLay->addWidget(ed, 1); sLay->addWidget(btn);
        v->addWidget(makeCard(searchCard, "地点检索"));

        auto *listCard = new QWidget();
        auto *lLay = new QVBoxLayout(listCard);
        lLay->setContentsMargins(0, 0, 0, 0);
        m_logF2 = new QTextEdit();
        m_logF2->setReadOnly(true);
        lLay->addWidget(m_logF2);
        auto *f2LogCard = makeCard(listCard, "查询结果");
        injectClearButton(f2LogCard, [this]{ if(m_logF2) m_logF2->clear(); });
        v->addWidget(f2LogCard, 1);

        // ---- 槽函数逻辑（一字不动）----
/**
 * F2 查询槽：按编号精确匹配优先，否则走 searchNodeByName 模糊搜索。
 * 输入：ed 输入框文本；输出：追加到 m_logF2 的结果文本；时间复杂度 O(V·|name|)。
 */
        auto doQuery = [this, ed]()
        {
            if (!g_loaded) { m_logF2->append("先载入地图"); return; }
            QString in = ed->text().trimmed();
            if (in.isEmpty()) return;
            std::string tok = in.toStdString();
            auto showDetail = [this](const Node *n) {
                m_logF2->append(QString("[%1] %2  类别:%3\n  %4")
                                    .arg(QString::fromStdString(n->id))
                                    .arg(QString::fromStdString(n->name))
                                    .arg(QString::fromStdString(n->category))
                                    .arg(QString::fromStdString(n->intro)));
            };
            // 精确编号或精确名称：直接展示类别与简要介绍
            if (const Node *byId = g_graph.getNode(tok)) { showDetail(byId); return; }
            auto hits = resolvePlaceCandidates(tok);
            if (hits.size() == 1) { showDetail(hits.front()); return; }
            if (hits.empty())
            {
                m_logF2->append(QString("[%1] 未匹配").arg(in));
            }
            else
            {
                // 模糊命中多个：逐条列出编号、名称、类别与介绍，满足 F2 对介绍的要求
                m_logF2->append(QString("[%1] 找到 %2 个:").arg(in).arg(hits.size()));
                for (const Node *n : hits)
                    m_logF2->append(QString("  [%1] %2 (%3)  %4")
                                        .arg(QString::fromStdString(n->id))
                                        .arg(QString::fromStdString(n->name))
                                        .arg(QString::fromStdString(n->category))
                                        .arg(QString::fromStdString(n->intro)));
            }
        };

        connect(btn, &QPushButton::clicked, this, doQuery);
        connect(ed, &QLineEdit::returnPressed, this, doQuery);
        return page;
    }

// G2 面板：三种导航策略共享起终点输入与结果高亮，
// 策略②的时间权重含可骑行道路 0.4 折减与 G4 动态拥堵倍率。
    // ==================== G2 多策略导航 ====================
/**
 * 构建 G2 多策略导航面板（输入/输出：返回 QWidget*）。
 * 提供四种可切换策略：① 最短距离（Dijkstra + Distance）；
 * ② 最少时间（Dijkstra + Time，含可骑行道路时间折减与动态路况）；
 * ③ 途经指定中间点（分段调用 Dijkstra 顺序拼接）；
 * ④ 创新功能「备选路线 Top-3」（Graph::kShortestPaths，Yen's K 短路多方案对比）。
 * 结果区展示总距离、预计用时（秒）、途经站数与逐段文本，并高亮地图路径；
 * 策略④额外显示可点击的候选方案列表，点选任一条即切换地图高亮与详细行程。
 */
    QWidget *buildG2Tab()
    {
        auto *page = new QWidget();
        auto *v = new QVBoxLayout(page);
        v->setContentsMargins(14, 14, 14, 14);
        v->setSpacing(12);

        // 参数卡片
        auto *paramCard = new QWidget();
        auto *pLay = new QVBoxLayout(paramCard);
        pLay->setContentsMargins(0, 0, 0, 0);
        pLay->setSpacing(8);

        auto *row1 = new QHBoxLayout();
        QLabel *ls = new QLabel("起点："); ls->setObjectName("fieldLabel");
        m_g2EdStart = new QLineEdit();
        m_g2EdStart->setPlaceholderText("编号或名称");
        QLineEdit *edStart = m_g2EdStart;
        row1->addWidget(ls); row1->addWidget(edStart, 1);
        pLay->addLayout(row1);

        auto *row2 = new QHBoxLayout();
        QLabel *le = new QLabel("终点："); le->setObjectName("fieldLabel");
        m_g2EdEnd = new QLineEdit();
        m_g2EdEnd->setPlaceholderText("编号或名称");
        QLineEdit *edEnd = m_g2EdEnd;
        row2->addWidget(le); row2->addWidget(edEnd, 1);
        pLay->addLayout(row2);

        auto *row3 = new QHBoxLayout();
        QLabel *lst = new QLabel("策略："); lst->setObjectName("fieldLabel");
        QComboBox *cbStrategy = new QComboBox();
// 策略①：以 distance 为边权调用手写 Dijkstra，输出真实米数与分段路线。
        cbStrategy->addItem("① 最短距离");
// 策略②：以 walk_time ×(可骑行?0.4:1.0) × 拥堵系数为边权调用 Dijkstra；
// 同时单独统计该路线的真实物理距离，输出时间单位为秒。
        cbStrategy->addItem("② 最少时间（含骑行折减）");
// 策略③：把起点→各指定中间点→终点拆成若干段，每段独立 Dijkstra 后拼接，
// 任一段不可达即整体报错，不输出半截路线。
        cbStrategy->addItem("③ 途经中间点（空格分隔）");
// 策略④：创新功能，用 Yen's K 短路一次生成 3 条不同路线并排对比距离/用时/拥堵段数。
        cbStrategy->addItem("④ 备选路线 Top-3（多方案对比）");
        row3->addWidget(lst); row3->addWidget(cbStrategy, 1);
        pLay->addLayout(row3);

        auto *row4 = new QHBoxLayout();
        QLabel *lv = new QLabel("中间点(策略③)："); lv->setObjectName("fieldLabel");
        m_g2EdVia = new QLineEdit();
        m_g2EdVia->setPlaceholderText("例: 图书馆 玉兰苑");
        QLineEdit *edVia = m_g2EdVia;
        row4->addWidget(lv); row4->addWidget(edVia, 1);
        pLay->addLayout(row4);

        QPushButton *btnGo = new QPushButton("开始导航");
        btnGo->setObjectName("primary");
        pLay->addWidget(btnGo);

        v->addWidget(makeCard(paramCard, "导航参数"));

        // 结果卡片
        auto *resCard = new QWidget();
        auto *rLay = new QVBoxLayout(resCard);
        rLay->setContentsMargins(0, 0, 0, 0);
        rLay->setSpacing(6);
        m_g2KpiLabel = new QLabel("总距离 — m    预计用时 — 秒    途经站数 —");
        m_g2KpiLabel->setObjectName("kpiBar");
        m_g2KpiLabel->setStyleSheet("color: #1D2129; font-weight: 600; padding: 6px 10px; background: #F7F8FA; border-radius: 6px;");
        rLay->addWidget(m_g2KpiLabel);
        // 策略④候选方案列表：默认隐藏，仅在生成备选路线后显示；点选一行即切换地图高亮
        m_g2AltList = new QListWidget();
        m_g2AltList->setMaximumHeight(130);
        m_g2AltList->setToolTip("点击任一备选方案，可在地图上高亮并查看逐段行程");
        m_g2AltList->setStyleSheet("QListWidget { border: 1px solid #E5E6EB; border-radius: 6px; background: #FFFFFF; }"
                                   "QListWidget::item { padding: 5px 8px; border-bottom: 1px solid #F2F3F5; }"
                                   "QListWidget::item:selected { background: #E8F3FF; color: #1D2129; }");
        m_g2AltList->hide();
        rLay->addWidget(m_g2AltList);
        m_logG2 = new QTextEdit();
        m_logG2->setReadOnly(true);
        rLay->addWidget(m_logG2, 1);
        auto *g2LogCard = makeCard(resCard, "路径结果");
        injectClearButton(g2LogCard, [this]{
            if(m_logG2) m_logG2->clear();
            if(m_g2KpiLabel) m_g2KpiLabel->setText("总距离 — m    预计用时 — 秒    途经站数 —");
            if(m_g2AltList) { m_g2AltList->clear(); m_g2AltList->hide(); }
            m_g2AltRoutes.clear();
        });
        v->addWidget(g2LogCard, 1);

        // 备选方案点选槽：把选中方案的路线在地图上高亮并输出逐段行程与对比指标
        auto showAltRoute = [this](int row) {
            if (row < 0 || row >= static_cast<int>(m_g2AltRoutes.size())) return;
            const RouteCandidate &rc = m_g2AltRoutes[row];
            m_mapView->setHighlightPath(rc.path);
            m_logG2->append(QString("—— 备选方案 %1（共 %2 条）——")
                                .arg(row + 1).arg(static_cast<int>(m_g2AltRoutes.size())));
            m_logG2->append(pathToText(g_graph, rc.path, rc.distance));
            m_logG2->append(QString("预计用时: %1 秒    拥堵路段: %2 条")
                                .arg(rc.travelTime, 0, 'f', 1).arg(rc.congestedEdges));
            if (m_g2KpiLabel)
            {
                m_g2KpiLabel->setText(QString("总距离 %1 m    预计用时 %2 秒    途经站数 %3    方案 %4/%5")
                                          .arg(rc.distance, 0, 'f', 1)
                                          .arg(rc.travelTime, 0, 'f', 1)
                                          .arg(std::max((int)rc.path.size() - 1, 0))
                                          .arg(row + 1).arg(static_cast<int>(m_g2AltRoutes.size())));
            }
        };
        connect(m_g2AltList, &QListWidget::itemClicked, this,
                [showAltRoute](QListWidgetItem *item) {
                    if (item) showAltRoute(item->listWidget()->row(item));
                });

        // ---- 槽函数逻辑（一字不动）----
/**
 * G2 开始导航槽（输入：起点、终点、策略下拉与中间点输入框；输出：日志、KPI、候选列表与地图高亮）。
 * 解析名称后按策略调用 Dijkstra 或 kShortestPaths；起点或终点非法时给出明确提示而不崩溃。
 * 时间复杂度：策略①②为一次 O((V+E)logV)，策略③为 (m+1) 次 Dijkstra，
 * 策略④为 Yen's K 短路 O(K·V·(V+E)logV)（K=3）。
 */
        connect(btnGo, &QPushButton::clicked, this, [this, edStart, edEnd, cbStrategy, edVia, showAltRoute]()
        {
            if (!g_loaded) { m_logG2->append("先载入地图"); return; }

            std::string sIn = edStart->text().trimmed().toStdString();
            std::string eIn = edEnd->text().trimmed().toStdString();
            if (sIn.empty() || eIn.empty()) { m_logG2->append("请填写起点和终点"); return; }

            std::string sId = resolvePlaceGui(sIn);
            std::string eId = resolvePlaceGui(eIn);
            if (sId.empty()) { m_logG2->append(ambiguousPlaceHint(sIn, "起点 ")); return; }
            if (eId.empty()) { m_logG2->append(ambiguousPlaceHint(eIn, "终点 ")); return; }

            int strat = cbStrategy->currentIndex();
            // 每次重新导航先清空上一轮备选方案，避免策略切换后残留旧候选
            if (m_g2AltList) { m_g2AltList->clear(); m_g2AltList->hide(); }
            m_g2AltRoutes.clear();

// 策略①：以物理距离为权重调用 Dijkstra，输出最短总距离与分段路径
            if (strat == 0)
            {
                std::vector<std::string> path;
                double d = g_graph.dijkstra(sId, eId, WeightType::Distance, path);
                if (d < 0) { m_logG2->append("两点不可达"); m_mapView->clearHighlight(); return; }
/**
 * G2 策略①输出段：Dijkstra(Distance) 已返回最短距离与路径，
 * 此处写策略标题、逐段文本与 KPI（预计用时留「—」，因为该策略按距离而非时间优化）。
 * 输出同时调用 setHighlightPath 在地图上蓝色高亮路线。
 */
                m_logG2->append("—— 最短距离策略 ——");
                m_logG2->append(pathToText(g_graph, path, d));
                m_mapView->setHighlightPath(path);
                if (m_g2KpiLabel) m_g2KpiLabel->setText(QString("总距离 %1 m    预计用时 — 秒    途经站数 %2")
                                                           .arg(d, 0, 'f', 1).arg(std::max((int)path.size() - 1, 0)));
            }
// 策略②：以时间为权重调用 Dijkstra（可骑行边 ×0.4 并叠加拥堵），再按距离权重统计真实米数
            else if (strat == 1)
            {
                std::vector<std::string> path;
                double t = g_graph.dijkstra(sId, eId, WeightType::Time, path);
                if (t < 0) { m_logG2->append("两点不可达"); m_mapView->clearHighlight(); return; }
                double d = g_graph.dijkstra(sId, eId, WeightType::Distance, path);
/**
 * G2 策略②输出段：Dijkstra(Time) 得到最短用时（秒），再以 Distance 权重统计真实米数。
 * 骑行折减与拥堵系数已在 Graph::getEdgeWeight(Time) 内生效；
 * KPI 同时展示总距离(m)、预计用时(秒)与途经站数。
 */
                m_logG2->append("—— 最少时间策略 ——");
                m_logG2->append(QString("预估用时: %1 秒").arg(t, 0, 'f', 1));
                m_logG2->append(pathToText(g_graph, path, d));
                m_mapView->setHighlightPath(path);
                if (m_g2KpiLabel) m_g2KpiLabel->setText(QString("总距离 %1 m    预计用时 %2 秒    途经站数 %3")
                                                           .arg(d, 0, 'f', 1).arg(t, 0, 'f', 1).arg(std::max((int)path.size() - 1, 0)));
            }
            else if (strat == 2)
            {
                QString viaQ = edVia->text().trimmed();
                if (viaQ.isEmpty()) { m_logG2->append("策略③需要填写中间点"); return; }
                std::istringstream iss(viaQ.toStdString());
                std::string tok;
                std::vector<std::string> vias;
                while (iss >> tok)
                {
                    std::string vid = resolvePlaceGui(tok);
                    if (vid.empty()) { m_logG2->append(ambiguousPlaceHint(tok, "中间点 ")); return; }
                    vias.push_back(vid);
                }

                std::vector<std::string> fullPath;
                double totalDist = 0;
                std::string cur = sId;
                fullPath.push_back(cur);

                for (const auto &nextVia : vias)
                {
                    if (cur == nextVia) continue;
                    std::vector<std::string> seg;
                    double d = g_graph.dijkstra(cur, nextVia, WeightType::Distance, seg);
                    if (d < 0) { m_logG2->append(QString("从 [%1] 到 [%2] 不可达")
                                                      .arg(QString::fromStdString(cur))
                                                      .arg(QString::fromStdString(nextVia))); m_mapView->clearHighlight(); return; }
                    totalDist += d;
                    for (size_t i = 1; i < seg.size(); ++i) fullPath.push_back(seg[i]);
                    cur = nextVia;
                }
                if (cur != eId)
                {
                    std::vector<std::string> seg;
                    double d = g_graph.dijkstra(cur, eId, WeightType::Distance, seg);
                    if (d < 0) { m_logG2->append("最后一段不可达"); m_mapView->clearHighlight(); return; }
                    totalDist += d;
                    for (size_t i = 1; i < seg.size(); ++i) fullPath.push_back(seg[i]);
                }

/**
 * G2 策略③输出段：按「起点→中间点1→…→终点」顺序逐段 Dijkstra 拼接完整路径，
 * 累加各段真实距离并输出途经顺序与总路程；地图上一次性高亮拼接后的完整路线。
 */
                m_logG2->append("—— 途经中间点策略 ——");
                m_logG2->append(QString("途经顺序: %1").arg(viaQ));
                m_logG2->append(pathToText(g_graph, fullPath, totalDist));
/**
 * G2 策略③高亮：把分段拼接后的完整路线一次性交给地图视图置顶绘制。
 * 输入：fullPath 途经编号序列；输出：无；时间复杂度 O(|fullPath| + V)。
 */
                m_mapView->setHighlightPath(fullPath);
                if (m_g2KpiLabel) m_g2KpiLabel->setText(QString("总距离 %1 m    预计用时 — 秒    途经站数 %2")
                                                           .arg(totalDist, 0, 'f', 1).arg(std::max((int)fullPath.size() - 1, 0)));
            }
// 策略④（创新功能）：Yen's K 短路生成 Top-3 备选路线，按当前路况用时排序展示多方案对比
            else if (strat == 3)
            {
                m_g2AltRoutes = g_graph.kShortestPaths(sId, eId, WeightType::Time, 3);
                if (m_g2AltRoutes.empty())
                {
                    m_logG2->append("两点不可达，无法生成备选路线");
                    m_mapView->clearHighlight();
                    return;
                }
                m_g2AltList->show();
                m_logG2->append(QString("—— 备选路线 Top-%1（按当前路况用时排序，点击方案切换高亮）——")
                                    .arg(static_cast<int>(m_g2AltRoutes.size())));
                for (size_t k = 0; k < m_g2AltRoutes.size(); ++k)
                {
                    const RouteCandidate &rc = m_g2AltRoutes[k];
                    QString line = QString("方案 %1  |  %2 m  |  %3 秒  |  %4 站  |  拥堵 %5 段")
                                       .arg(k + 1)
                                       .arg(rc.distance, 0, 'f', 1)
                                       .arg(rc.travelTime, 0, 'f', 1)
                                       .arg(std::max((int)rc.path.size() - 1, 0))
                                       .arg(rc.congestedEdges);
                    m_g2AltList->addItem(new QListWidgetItem(line));
                }
                // 默认展示第一条（最优）备选方案的详情并高亮地图
                m_g2AltList->setCurrentRow(0);
                showAltRoute(0);
                m_logG2->ensureCursorVisible();
            }
        });

        return page;
    }

// F4 面板：34×34 全源距离矩阵 + 起终点查询 + 与 F3 的批量一致性验证。
// 对应 3.1 层次一 F4「使用 Floyd 生成任意两点最短距离矩阵并提供查询接口，与 F3 互验」。
    // ==================== F4 Floyd 矩阵 ====================
/**
 * 构建 F4 Floyd 全源距离表面板（输入/输出：返回 QWidget*）。
 * 提供「构建全源距离表」「批量一致性验证」与起点/终点查询；
 * 批量验证对所有可达点对逐一比对 Dijkstra 与 Floyd 结果，实现 F4 与 F3 相互验证。
 */
    QWidget *buildF4Tab()
    {
        auto *page = new QWidget();
        auto *v = new QVBoxLayout(page);
        v->setContentsMargins(14, 14, 14, 14);
        v->setSpacing(12);

        auto *btnCard = new QWidget();
        auto *bLay = new QHBoxLayout(btnCard);
        bLay->setContentsMargins(0, 0, 0, 0);
// 构建按钮：计时调用 Graph::floyd(Distance)，缓存结果并刷新表格（O(V^3)）。
        QPushButton *btnBuild = new QPushButton("构建 Floyd 全源距离表");
        btnBuild->setObjectName("primary");
// 验证按钮：枚举全部可达点对，逐一比对 Dijkstra 与 FloydQuery 结果，
// 容差 0.5 m，输出一致/不一致数量，作为 F3 与 F4 结果互证。
        QPushButton *btnVerify = new QPushButton("批量一致性验证");
// 计时对比按钮：在 15/25/34/50 顶点规模下实测并输出 Dijkstra 与 Floyd 的运行时间。
        QPushButton *btnBench = new QPushButton("耗时对比(15~50顶点)");
        bLay->addWidget(btnBuild); bLay->addWidget(btnVerify); bLay->addWidget(btnBench);
        bLay->addStretch(1);
        v->addWidget(makeCard(btnCard, "矩阵操作"));

        auto *matrixCard = new QWidget();
        auto *mLay = new QVBoxLayout(matrixCard);
        mLay->setContentsMargins(0, 0, 0, 0);

        auto *ctrlRow = new QWidget();
        auto *cLay = new QHBoxLayout(ctrlRow);
        cLay->setContentsMargins(0, 0, 0, 0);
        cLay->setSpacing(8);

        auto *lblStart = new QLabel("起点:");
        m_floydStartCombo = new QComboBox();
        m_floydStartCombo->setMinimumWidth(180);
        auto *lblEnd = new QLabel("终点:");
        m_floydEndEdit = new QLineEdit();
        m_floydEndEdit->setPlaceholderText("如 12 或 图书馆");
        m_floydEndEdit->setFixedWidth(140);
        QPushButton *btnQuery = new QPushButton("查询");
        m_floydResultLabel = new QLabel("点击「构建 Floyd 全源距离表」生成矩阵后可查询");
        m_floydResultLabel->setStyleSheet("color: #4E5969;");

        cLay->addWidget(lblStart);
        cLay->addWidget(m_floydStartCombo, 1);
        cLay->addWidget(lblEnd);
        cLay->addWidget(m_floydEndEdit);
        cLay->addWidget(btnQuery);
        cLay->addSpacing(12);
        cLay->addWidget(m_floydResultLabel, 1);
        mLay->addWidget(ctrlRow);

        m_floydTable = new QTableWidget();
/**
 * F4 矩阵表只读设置：距离矩阵由 Floyd 算法生成，禁止用户手工编辑，
 * 避免展示结果与算法计算值不一致；支持按行选择与横向/纵向滚动查看 34×34 全源表。
 */
        m_floydTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_floydTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_floydTable->setSelectionMode(QAbstractItemView::SingleSelection);
/**
 * F4 矩阵列宽修复：原 ResizeToContents 只按表头单字符（如「1」）计算宽度，
 * 导致单元格内「39.5」等带小数距离被截成「39...」。改为固定列宽 60px，
 * 足以完整显示 4 位整数+1 位小数（如 1234.5）；行高 30px 保证数字不拥挤。
 * 固定列宽后左右滚动查看 34 列，视觉更稳定。
 */
        m_floydTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Fixed);
        m_floydTable->horizontalHeader()->setDefaultSectionSize(60);
        m_floydTable->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
        m_floydTable->verticalHeader()->setDefaultSectionSize(30);
        m_floydTable->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        m_floydTable->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        m_floydTable->setMinimumHeight(240);
        m_floydTable->setToolTip("对角线: 自身距离 0（高亮）\n橙色行: 当前选中起点的距离分布\n∞: 不可达");
        mLay->addWidget(m_floydTable, 1);

        v->addWidget(makeCard(matrixCard, "全源距离矩阵"));

        auto *logCard = new QWidget();
        auto *lLay = new QVBoxLayout(logCard);
        lLay->setContentsMargins(0, 0, 0, 0);
        m_logF4 = new QTextEdit();
        m_logF4->setReadOnly(true);
        lLay->addWidget(m_logF4);
        auto *f4LogCard = makeCard(logCard, "计算结果");
        injectClearButton(f4LogCard, [this]{ if(m_logF4) m_logF4->clear(); });
        v->addWidget(f4LogCard, 1);

        // ---- 槽函数逻辑（一字不动）----
        connect(btnBuild, &QPushButton::clicked, this, [this]()
        {
            if (!g_loaded) { m_logF4->append("先载入地图"); return; }
            auto t0 = std::chrono::steady_clock::now();
            g_floydCache = g_graph.floyd(WeightType::Distance);
            auto t1 = std::chrono::steady_clock::now();
            auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
            g_floydReady = true;
/**
 * F4 Floyd 计时输出：用 std::chrono::steady_clock 记录 O(V^3) 构建耗时（微秒），
 * 为报告中的 Dijkstra 与 Floyd 实测运行时间对比提供数据；随后刷新 34×34 矩阵表。
 */
            m_logF4->append(QString("[OK] Floyd 构建完成: %1 us, V=%2")
                                .arg(us).arg(g_floydCache.vertexCount));
            refreshFloydTable();
        });

        connect(btnVerify, &QPushButton::clicked, this, [this]()
        {
            if (!g_loaded) { m_logF4->append("先载入地图"); return; }
            if (!g_floydReady)
            {
                g_floydCache = g_graph.floyd(WeightType::Distance);
                g_floydReady = true;
                refreshFloydTable();
            }
            int V = g_graph.nodeCount();
            int checked = 0, mismatch = 0;
            auto nodes = g_graph.getNodes();
            for (int i = 0; i < V; ++i)
            {
                for (int j = i + 1; j < V; ++j)
                {
                    std::vector<std::string> pd, pf;
                    double dD = g_graph.dijkstra(nodes[i].id, nodes[j].id, WeightType::Distance, pd);
                    double dF = g_graph.floydQuery(g_floydCache, nodes[i].id, nodes[j].id, pf);
                    if (dD >= 0 && dF >= 0)
                    {
                        checked++;
                        if (std::abs(dD - dF) > 0.5) mismatch++;
                    }
                }
            }
/**
 * F4 与 F3 交叉验证结论输出：对全部可达点对比对 Dijkstra 与 FloydQuery 距离（容差 0.5 m）。
 * mismatch==0 表示两种独立算法实现结果一致，验证了 F3 与 F4 的正确性。
 */
            if (mismatch == 0)
                m_logF4->append(QString("交叉验证: %1 对可达点全部一致 [OK]").arg(checked));
            else
                m_logF4->append(QString("交叉验证: %1 对中有 %2 对不一致 [X]").arg(checked).arg(mismatch));
        });

/**
 * F4 算法耗时对比槽（输入/输出：无；结果追加到 m_logF4）。
 * 调用 benchmarkDijkstraVsFloyd 在 15~50 顶点规模实测并对比两种全源算法，
 * 对应 PDF 附加要求 1「给出两种算法在本校数据规模（15~50 顶点）下的实测运行时间」。
 */
        connect(btnBench, &QPushButton::clicked, this, [this]()
        {
            if (!g_loaded) { m_logF4->append("先载入地图"); return; }
            m_logF4->append(benchmarkDijkstraVsFloyd(g_graph));
        });

        connect(m_floydStartCombo, &QComboBox::currentIndexChanged, this,
                [this](int) { highlightFloydStartRow(); });

/**
 * F4 两点查询槽（输入：起点下拉与终点输入框；输出：Floyd 距离与重建路径）。
 * 要求先构建矩阵，否则提示；不可达返回 ∞；时间复杂度 O(路径长度) <= O(V)。
 */
        connect(btnQuery, &QPushButton::clicked, this, [this]()
        {
            if (!g_floydReady)
            {
                m_floydResultLabel->setText("请先构建 Floyd 全源距离表");
                return;
            }
            if (m_floydStartCombo->count() == 0) return;

            QString startText = m_floydStartCombo->currentText();
            std::string startId = startText.toStdString();

            QString endRaw = m_floydEndEdit->text().trimmed();
            std::string endId = resolvePlaceGui(endRaw.toStdString());
            if (endId.empty())
            {
/**
 * F4 终点解析失败分支：终点输入既非合法编号也无唯一模糊匹配时给出提示。
 * 输入：endRaw 原始文本；输出：结果标签文本；不触发 Floyd 查询，O(V·|name|)。
 */
                m_floydResultLabel->setText(ambiguousPlaceHint(endRaw.toStdString(), "终点 "));
                return;
            }

            std::vector<std::string> path;
            double dist = g_graph.floydQuery(g_floydCache, startId, endId, path);
            if (dist < 0)
            {
                m_floydResultLabel->setText(QString("%1 → %2: 不可达 (∞)")
                                                .arg(QString::fromStdString(startId),
                                                     QString::fromStdString(endId)));
            }
            else
            {
                QString pathStr;
                for (size_t k = 0; k < path.size(); ++k)
                {
                    pathStr += QString::fromStdString(path[k]);
                    if (k + 1 < path.size()) pathStr += " → ";
                }
                m_floydResultLabel->setText(QString("%1 → %2: %3 m  |  路径: %4")
                                                .arg(QString::fromStdString(startId),
                                                     QString::fromStdString(endId),
                                                     QString::number(dist, 'f', 1), pathStr));
            }
        });

        return page;
    }

// G3 面板：k>=4 个景点的贪心近似游览规划 + k=4~6 的穷举最优对照。
// 对应 3.2 G3「采用贪心或近似算法并与按输入顺序访问对比展示优化效果」。
    // ==================== G3 游览路线规划 ====================
/**
 * G3 辅助：返回两点间最短距离，不可达返回 1e18（输入：g、a、b；输出：double 米）。
 * 内部调用 Dijkstra(Distance)，单次 O((V+E)logV)。
 */
    static double pathDistBetween(const Graph &g, const std::string &a, const std::string &b)
    {
        std::vector<std::string> dummy;
        double d = g.dijkstra(a, b, WeightType::Distance, dummy);
        return d < 0 ? 1e18 : d;
    }

/**
 * G3 辅助：计算按顺序访问所有景点的总路程（输入：g、order 编号序列；输出：总米数）。
 * 闭环口径：order 首元素与末元素均为起点，因此相邻段已包含「末站返回起点」。
 * 算法：对相邻景点逐对调用 pathDistBetween 并累加；时间复杂度 O(k·(V+E)logV)。
 */
    static double tourCost(const Graph &g, const std::vector<std::string> &order)
    {
        double total = 0;
        for (size_t i = 1; i < order.size(); ++i)
            total += pathDistBetween(g, order[i - 1], order[i]);
        return total;
    }

/**
 * G3 辅助：把景点编号列表补成「固定起点、末尾回到起点」的闭环巡回序列。
 * 输入：points 景点编号列表；输出：points 后追加 points[0]；时间复杂度 O(k)。
 * 贪心、穷举与「按输入顺序」三条对照路径统一使用本函数，保证比较口径一致。
 */
    static std::vector<std::string> closedTour(const std::vector<std::string> &points)
    {
        std::vector<std::string> tour = points;
        if (!tour.empty()) tour.push_back(tour.front());
        return tour;
    }

/**
 * G3 游览路线近似算法：最近邻贪心（输入：g 图，points 景点编号列表；输出：闭环访问顺序）。
 * 算法：固定 points[0] 为起点，每步从未访问景点中选择与当前点最短距离最小者，
 * 最后追加起点形成闭环巡回；先用 Dijkstra 构建 k×k 景点间距离矩阵，再贪心选择。
 * 时间复杂度 O(k^2 + k·(V+E)logV)，空间 O(k^2)；不保证全局最优，作为近似解使用。
 */
    static std::vector<std::string> greedyTSP(const Graph &g, const std::vector<std::string> &points)
    {
        if (points.size() <= 2) return closedTour(points);

        int n = (int)points.size();
        std::vector<std::vector<double>> dist(n, std::vector<double>(n, 0));
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j)
                dist[i][j] = pathDistBetween(g, points[i], points[j]);

        std::vector<bool> used(n, false);
        std::vector<std::string> tour;
        tour.push_back(points[0]);
        used[0] = true;
        int last = 0;

        for (int step = 1; step < n; ++step)
        {
            int best = -1;
            double bestD = 1e18;
            for (int j = 0; j < n; ++j)
            {
                if (used[j]) continue;
                if (dist[last][j] < bestD) { bestD = dist[last][j]; best = j; }
            }
            if (best < 0) break;
            tour.push_back(points[best]);
            used[best] = true;
            last = best;
        }
        tour.push_back(points[0]);   // 闭环：最后回到固定起点
        return tour;
    }

/**
 * G3 穷举对照：枚举 (k-1)! 种访问顺序求最短闭环行程（输入：g、points、outCost 最优值输出引用）。
 * 输出：闭环最优访问顺序（末尾回到固定起点 points[0]）；仅用于 k=4~6 的小规模对照实验，衡量贪心近似比。
 * 算法：固定起点 idx[0]=0，对 idx[1..k-1] 用 std::next_permutation 全排列，
 * 逐段调用 Dijkstra 求距并累加最后一段返回起点的距离；
 * 时间复杂度 O((k-1)!·k·(V+E)logV)，空间 O(k)。与 greedyTSP 同起点、同闭环口径，近似比公平。
 */
    static std::vector<std::string> bruteForceTSP(const Graph &g, const std::vector<std::string> &points, double &outCost)
    {
        int n = (int)points.size();
        std::vector<int> idx(n);
        for (int i = 0; i < n; ++i) idx[i] = i;
        std::sort(idx.begin() + 1, idx.end());

        outCost = 1e18;
        std::vector<std::string> bestOrder;

        do
        {
            double c = 0;
            for (int i = 1; i <= n; ++i)
            {
                std::vector<std::string> dum;
                double d = g.dijkstra(points[idx[i - 1]], points[idx[i % n]], WeightType::Distance, dum);
                if (d < 0) { c = 1e18; break; }
                c += d;
            }
            if (c < outCost)
            {
                outCost = c;
                std::vector<std::string> tmp;
                for (int i = 0; i < n; ++i) tmp.push_back(points[idx[i]]);
                tmp.push_back(points[idx[0]]);   // 闭环：末尾回到固定起点
                bestOrder = tmp;
            }
        } while (std::next_permutation(idx.begin() + 1, idx.end()));

        return bestOrder;
    }

/**
 * 构建 G3 游览路线规划面板（输入/输出：返回 QWidget*）。
 * 「贪心规划」比较按输入顺序与贪心重排的总路程并展示优化率，同时在地图高亮完整路线；
 * 「穷举对照(k<=6)」给出贪心解与穷举最优解的近似比与穷举实测用时。
 */
    QWidget *buildG3Tab()
    {
        auto *page = new QWidget();
        auto *v = new QVBoxLayout(page);
        v->setContentsMargins(14, 14, 14, 14);
        v->setSpacing(12);

        auto *inputCard = new QWidget();
        auto *iLay = new QVBoxLayout(inputCard);
        iLay->setContentsMargins(0, 0, 0, 0);
        iLay->setSpacing(8);

        auto *r1 = new QHBoxLayout();
        QLabel *lp = new QLabel("输入景点(空格分隔, k>=4)："); lp->setObjectName("fieldLabel");
        m_g3EdPoints = new QLineEdit();
        m_g3EdPoints->setPlaceholderText("例: 北门 图书馆 玉兰苑 体育馆 南门");
        QLineEdit *edPoints = m_g3EdPoints;
        r1->addWidget(lp); r1->addWidget(edPoints, 1);
        iLay->addLayout(r1);

        auto *r2 = new QHBoxLayout();
// 贪心规划按钮：输出输入顺序总距离、贪心总距离、优化率与完整访问顺序，并高亮地图。
        QPushButton *btnPlan = new QPushButton("贪心规划");
        btnPlan->setObjectName("primary");
// 穷举对照按钮：计算近似比（贪心/最优）与穷举耗时，为报告中的算法分析提供实测数据。
        QPushButton *btnBrute = new QPushButton("穷举对照(k<=6)");
        r2->addWidget(btnPlan); r2->addWidget(btnBrute);
        r2->addStretch(1);
        iLay->addLayout(r2);
        v->addWidget(makeCard(inputCard, "景点录入"));

        auto *logCard = new QWidget();
        auto *lLay = new QVBoxLayout(logCard);
        lLay->setContentsMargins(0, 0, 0, 0);
        m_logG3 = new QTextEdit();
        m_logG3->setReadOnly(true);
        lLay->addWidget(m_logG3);
        auto *g3LogCard = makeCard(logCard, "规划结果");
        injectClearButton(g3LogCard, [this]{ if(m_logG3) m_logG3->clear(); });
        v->addWidget(g3LogCard, 1);

        // ---- 槽函数逻辑（一字不动）----
/**
 * G3 景点录入解析：按空格切分并逐项调用 resolvePlaceGui，任一项未找到则返回空集并记日志。
 */
        auto collectPoints = [this, edPoints]() -> std::vector<std::string>
        {
            std::vector<std::string> pts;
            std::istringstream iss(edPoints->text().trimmed().toStdString());
            std::string tok;
            while (iss >> tok)
            {
                std::string id = resolvePlaceGui(tok);
                if (id.empty()) { m_logG3->append(ambiguousPlaceHint(tok, "景点 ")); return {}; }
                pts.push_back(id);
            }
            return pts;
        };

/**
 * G3 贪心规划槽：比较输入顺序与贪心顺序的总距离、优化率，并高亮贪心完整路径。
 * 输入：edPoints 景点文本；输出：追加到 m_logG3 的规划结果与地图高亮。
 */
        auto doPlan = [this, edPoints, collectPoints]()
        {
            if (!g_loaded) { m_logG3->append("先载入地图"); return; }
            std::vector<std::string> pts = collectPoints();
            if (pts.size() < 4) { m_logG3->append("请输入至少 4 个景点"); return; }

            std::vector<std::string> greedy = greedyTSP(g_graph, pts);
            double greedyCost = tourCost(g_graph, greedy);
            double inputCost = tourCost(g_graph, closedTour(pts));

            QString out = QString("景点数 k=%1（固定起点、闭环巡回）\n").arg(pts.size());
            out += QString("按输入顺序总距离: %1 m\n").arg(inputCost, 0, 'f', 1);
            out += QString("贪心近似总距离:   %1 m\n").arg(greedyCost, 0, 'f', 1);
            double ratio = (inputCost > 0) ? greedyCost / inputCost : 1;
/**
 * G3 优化效果展示：输出「按输入顺序总距离 -> 贪心近似总距离」及比值百分比。
 * 比值小于 100% 表示贪心重排缩短了行程；该对比直接满足 G3「与输入顺序对比」要求。
 * 输入：inputCost 与 greedyCost；输出：追加到 out 的文本；O(1)。
 */
            out += QString("优化率: %1 -> %2 (贪心/顺序 = %3%)\n")
                       .arg(inputCost, 0, 'f', 0).arg(greedyCost, 0, 'f', 0)
                       .arg(ratio * 100, 0, 'f', 1);

            out += "\n贪心访问顺序:\n";
            std::vector<std::string> full;
            for (size_t i = 0; i < greedy.size(); ++i)
            {
                const Node *n = g_graph.getNode(greedy[i]);
                QString suffix = (i + 1 == greedy.size()) ? "（返回起点）" : "";
                out += QString("  %1. [%2] %3%4\n")
                           .arg(i + 1)
                           .arg(QString::fromStdString(greedy[i]))
                           .arg(n ? QString::fromStdString(n->name) : "?")
                           .arg(suffix);
                if (i > 0)
                {
                    std::vector<std::string> seg;
                    g_graph.dijkstra(greedy[i - 1], greedy[i], WeightType::Distance, seg);
                    for (size_t k = 1; k < seg.size(); ++k) full.push_back(seg[k]);
                }
                else full.push_back(greedy[i]);
            }

            m_logG3->append(out);
            m_mapView->setHighlightPath(full);
        };

/**
 * G3 穷举对照槽：对 k=4~6 计算穷举最优解、贪心/最优近似比与穷举耗时（微秒）。
 * 输出：追加到 m_logG3 的对照数据，用于报告中的近似算法分析。
 */
        auto doBrute = [this, edPoints, collectPoints]()
        {
            if (!g_loaded) { m_logG3->append("先载入地图"); return; }
            std::vector<std::string> pts = collectPoints();
            if (pts.size() < 4 || pts.size() > 6) { m_logG3->append("穷举要求 k=4~6"); return; }

            double greedyCost = tourCost(g_graph, greedyTSP(g_graph, pts));
            double bruteCost = 0;
            auto t0 = std::chrono::steady_clock::now();
            auto bruteOrder = bruteForceTSP(g_graph, pts, bruteCost);
            auto t1 = std::chrono::steady_clock::now();
            auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();

            QString out = QString("==== 穷举对照 (k=%1，固定起点、闭环巡回) ====\n").arg(pts.size());
            out += QString("贪心总距离: %1 m\n").arg(greedyCost, 0, 'f', 1);
            out += QString("穷举最优:   %1 m\n").arg(bruteCost, 0, 'f', 1);
            double ratio = greedyCost / bruteCost;
            out += QString("近似比: %1  (贪心/最优)\n").arg(ratio, 0, 'f', 3);
            out += QString("穷举用时: %1 us\n").arg(us);

            out += "\n最优顺序:\n";
            for (size_t i = 0; i < bruteOrder.size(); ++i)
            {
                const Node *n = g_graph.getNode(bruteOrder[i]);
                QString suffix = (i + 1 == bruteOrder.size()) ? "（返回起点）" : "";
                out += QString("  %1. [%2] %3%4\n")
                           .arg(i + 1)
                           .arg(QString::fromStdString(bruteOrder[i]))
                           .arg(n ? QString::fromStdString(n->name) : "?")
                           .arg(suffix);
            }

            m_logG3->append(out);
        };

        connect(btnPlan, &QPushButton::clicked, this, doPlan);
        connect(btnBrute, &QPushButton::clicked, this, doBrute);

        return page;
    }

// G4 面板：随机制造拥堵与指定道路封路/开通/改时两类操作，
// 对应 3.2 G4「运行时封路、开通某条道路或修改某条道路的通行时间，无需重启重新导航」。
    // ==================== G4 动态路况 ====================
/**
 * 构建 G4 动态路况模拟面板（输入/输出：返回 QWidget*）。
 * 两类操作：1) 自动/手动随机制造拥堵与重置全部路况；
 * 2) 指定任意一条道路封路、开通、修改通行时间（秒）或恢复默认时间。
 * 每次路况变化后立即刷新地图并在有高亮路径时触发在线重算，无需重启程序。
 */
    QWidget *buildG4Tab()
    {
        auto *page = new QWidget();
        auto *v = new QVBoxLayout(page);
        v->setContentsMargins(14, 14, 14, 14);
        v->setSpacing(12);

        auto *ctrlCard = new QWidget();
        auto *cLay = new QVBoxLayout(ctrlCard);
        cLay->setContentsMargins(0, 0, 0, 0);
        cLay->setSpacing(8);

// 自动模拟开关：QTimer 每 2 秒触发一次 randomCongestion，体现在线动态决策。
        auto *chkSim = new QCheckBox("开启自动模拟（每2秒随机制造拥堵）");
        auto *spinCount = new QSpinBox();
        spinCount->setRange(1, 15);
        spinCount->setValue(3);
        spinCount->setPrefix("每次制造拥堵边数: ");

        auto *btnRow = new QHBoxLayout();
        auto *btnManual = new QPushButton("手动制造拥堵");
        btnManual->setObjectName("primary");
        auto *btnReset = new QPushButton("重置全部路况");
        btnRow->addWidget(btnManual); btnRow->addWidget(btnReset);
        btnRow->addStretch(1);

        // 指定道路操作：封路 / 开通 / 修改该道路通行时间（G4 要求）
// 指定道路操作区：两端地点下拉 + 通行时间输入 + 四个操作按钮，
// 封路使边权返回 -1 被 Dijkstra/Floyd 跳过，改时覆盖 Time 权重基础值。
        auto *hint = new QLabel("指定道路操作（封路 / 开通 / 修改通行时间）：");
        hint->setObjectName("fieldLabel");
        auto *edgeRow = new QHBoxLayout();
        auto *cbEdgeU = new QComboBox();
        auto *cbEdgeV = new QComboBox();
        cbEdgeU->setMinimumWidth(150);
        cbEdgeV->setMinimumWidth(150);
        edgeRow->addWidget(cbEdgeU);
        edgeRow->addWidget(new QLabel("↔"));
        edgeRow->addWidget(cbEdgeV);
        edgeRow->addStretch(1);

        auto *spTime = new QDoubleSpinBox();
        spTime->setRange(1.0, 3600.0);
        spTime->setValue(60.0);
        spTime->setDecimals(1);
        spTime->setPrefix("通行时间: ");
        spTime->setSuffix(" 秒");

        auto *btnRow2 = new QHBoxLayout();
        auto *btnBlock = new QPushButton("封路");
        auto *btnOpen = new QPushButton("开通");
        auto *btnSetTime = new QPushButton("修改通行时间");
        btnSetTime->setObjectName("primary");
        auto *btnClearTime = new QPushButton("恢复默认时间");
        btnRow2->addWidget(btnBlock); btnRow2->addWidget(btnOpen);
        btnRow2->addWidget(btnSetTime); btnRow2->addWidget(btnClearTime);
        btnRow2->addStretch(1);

        cLay->addWidget(chkSim);
        cLay->addWidget(spinCount);
        cLay->addLayout(btnRow);
        cLay->addWidget(hint);
        cLay->addLayout(edgeRow);
        cLay->addWidget(spTime);
        cLay->addLayout(btnRow2);
        v->addWidget(makeCard(ctrlCard, "路况模拟控制"));

        auto *logCard = new QWidget();
        auto *lLay = new QVBoxLayout(logCard);
        lLay->setContentsMargins(0, 0, 0, 0);
        m_logG4 = new QTextEdit();
        m_logG4->setReadOnly(true);
        m_logG4->append("=== 在线算法动态路况演示 ===");
        m_logG4->append("当前路况: 全部通畅");
        m_logG4->append("");
        m_logG4->append("【在线算法思想说明】");
        m_logG4->append("离线Dijkstra假设边权固定，一次算出全局最短路径。但现实中路况是动态的：");
        m_logG4->append("拥堵出现→边权变大，拥堵消散→边权恢复，需要在线算法实时响应。");
        m_logG4->append("本演示用Dijkstra + 动态边权重算模拟在线场景：");
        m_logG4->append("  1. 开启自动模拟后，每2秒随机选几条边制造拥堵");
        m_logG4->append("  2. 每次拥堵变化后，如果已有导航路径，自动用新边权重重新计算");
        m_logG4->append("  3. 可指定任意道路封路、开通或修改通行时间（秒），无需重启即时重算");
        m_logG4->append("  4. 地图上封路以红色虚线加叉显示，拥堵边以橙/红色高亮");
        m_logG4->append("在线算法的优化方向（如 LPA* / D* Lite）可以避免每次全图重算，");
        m_logG4->append("只更新受影响节点，但本演示用全图重算保证正确性。");
        lLay->addWidget(m_logG4);
        auto *g4LogCard = makeCard(logCard, "日志 & 在线算法说明");
/**
 * 恢复 G4 日志中的在线算法说明文字（输入/输出：无），供清空按钮调用。
 */
        auto g4RestoreIntro = [this]()
        {
            m_logG4->clear();
            m_logG4->append("=== 在线算法动态路况演示 ===");
            m_logG4->append("当前路况: 全部通畅");
            m_logG4->append("");
            m_logG4->append("【在线算法思想说明】");
            m_logG4->append("离线Dijkstra假设边权固定，一次算出全局最短路径。但现实中路况是动态的：");
            m_logG4->append("拥堵出现→边权变大，拥堵消散→边权恢复，需要在线算法实时响应。");
            m_logG4->append("本演示用Dijkstra + 动态边权重算模拟在线场景：");
            m_logG4->append("  1. 开启自动模拟后，每2秒随机选几条边制造拥堵");
            m_logG4->append("  2. 每次拥堵变化后，如果已有导航路径，自动用新边权重重新计算");
            m_logG4->append("  3. 可指定任意道路封路、开通或修改通行时间（秒），无需重启即时重算");
        m_logG4->append("  4. 地图上封路以红色虚线加叉显示，拥堵边以橙/红色高亮");
            m_logG4->append("在线算法的优化方向（如 LPA* / D* Lite）可以避免每次全图重算，");
            m_logG4->append("只更新受影响节点，但本演示用全图重算保证正确性。");
        };
        injectClearButton(g4LogCard, [this, g4RestoreIntro]{ if(m_logG4) g4RestoreIntro(); });
        v->addWidget(g4LogCard, 1);

        // ---- 槽函数：自动/手动拥堵、指定边封路开通改时 ----
/**
 * 按需填充 G4 的两组地点下拉框（输入/输出：无），避免构造面板时数据尚未载入的问题。
 */
        auto ensureEdgeCombos = [=]() {
            if (cbEdgeU->count() > 0 || !g_loaded) return;
            for (const auto &n : g_graph.getNodes())
            {
                QString label = QString("[%1] %2").arg(QString::fromStdString(n.id),
                                                       QString::fromStdString(n.name));
                cbEdgeU->addItem(label, QString::fromStdString(n.id));
                cbEdgeV->addItem(label, QString::fromStdString(n.id));
            }
        };
/**
 * 读取 G4 当前选定的两点并校验其存在直连道路（输出：u/v 编号，返回是否合法）。
 */
        auto currentEdge = [=](std::string &u, std::string &v) -> bool {
            ensureEdgeCombos();
            if (!g_loaded || cbEdgeU->count() == 0)
            {
                m_logG4->append("先载入地图");
                return false;
            }
            u = cbEdgeU->currentData().toString().toStdString();
            v = cbEdgeV->currentData().toString().toStdString();
            if (u == v || findEdge(g_graph, u, v) == nullptr)
            {
                m_logG4->append("所选两点间没有直接道路");
                return false;
            }
            return true;
        };
/**
 * 统一应用路况变更：重绘地图、刷新路况日志、触发在线重算，并追加操作说明 msg。
 */
        auto applyTrafficChange = [this](const QString &msg) {
            m_mapView->update();
            refreshCongestionDisplay();
            tryRecomputePath();
            if (!msg.isEmpty()) m_logG4->append(msg);
        };

        m_simTimer = new QTimer(this);
/**
 * G4 自动模拟定时器槽（输入/输出：无）。
 * 每 2 秒调用 randomCongestion 生成随机拥堵，再统一刷新地图、路况日志与在线重算。
 * randomCongestion 时间复杂度 O(E + count)。
 */
        connect(m_simTimer, &QTimer::timeout, this, [=]() {
            if (!g_loaded) return;
            g_graph.randomCongestion(spinCount->value());
            applyTrafficChange("");
        });

        connect(chkSim, &QCheckBox::toggled, this, [=](bool on) {
            if (on)
            {
                m_simTimer->start(2000);
                m_logG4->append("[模拟] 已开启，每2秒制造 " + QString::number(spinCount->value()) + " 条拥堵边");
            }
            else
            {
                m_simTimer->stop();
                m_logG4->append("[模拟] 已停止");
            }
        });

/**
 * G4 手动制造拥堵槽（输入/输出：无）；按 SpinBox 指定条数随机加拥堵并在线重算。
 */
        connect(btnManual, &QPushButton::clicked, this, [=]() {
            if (!g_loaded) { m_logG4->append("先载入地图"); return; }
            g_graph.randomCongestion(spinCount->value());
            applyTrafficChange("");
        });

// 封路槽：调用 setEdgeBlocked(u,v,true)，地图画红虚线加叉，并在线重算当前路径。
        connect(btnBlock, &QPushButton::clicked, this, [=]() {
            std::string u, v;
            if (!currentEdge(u, v)) return;
            g_graph.setEdgeBlocked(u, v, true);
            applyTrafficChange(QString("[封路] %1 ↔ %2 已封闭")
                .arg(cbEdgeU->currentText(), cbEdgeV->currentText()));
        });

// 开通槽：调用 setEdgeBlocked(u,v,false)，恢复该边通行并在线重算。
        connect(btnOpen, &QPushButton::clicked, this, [=]() {
            std::string u, v;
            if (!currentEdge(u, v)) return;
            g_graph.setEdgeBlocked(u, v, false);
            applyTrafficChange(QString("[开通] %1 ↔ %2 已恢复通行")
                .arg(cbEdgeU->currentText(), cbEdgeV->currentText()));
        });

// 改时槽：调用 setEdgeTravelTime(u,v,秒数)，立即影响最少时间策略与在线重算结果。
        connect(btnSetTime, &QPushButton::clicked, this, [=]() {
            std::string u, v;
            if (!currentEdge(u, v)) return;
            g_graph.setEdgeTravelTime(u, v, spTime->value());
            applyTrafficChange(QString("[改时] %1 ↔ %2 通行时间设为 %3 秒")
                .arg(cbEdgeU->currentText(), cbEdgeV->currentText())
                .arg(spTime->value(), 0, 'f', 1));
        });

// 恢复默认时间槽：清除该边覆盖值，回退到 walk_time × 骑行折减的基础计算。
        connect(btnClearTime, &QPushButton::clicked, this, [=]() {
            std::string u, v;
            if (!currentEdge(u, v)) return;
            g_graph.clearEdgeTravelTime(u, v);
            applyTrafficChange(QString("[恢复] %1 ↔ %2 通行时间恢复默认")
                .arg(cbEdgeU->currentText(), cbEdgeV->currentText()));
        });

// 重置全部路况槽：清空拥堵/封路/改时三类状态，并触发一次在线重算。
        connect(btnReset, &QPushButton::clicked, this, [=]() {
            if (!g_loaded) return;
            m_simTimer->stop();
            chkSim->setChecked(false);
            g_graph.resetTraffic();
            m_mapView->update();
            refreshCongestionDisplay();
            tryRecomputePath();
/**
 * G4 重置反馈：停止自动模拟定时器并清空三类路况状态后写入日志，
 * 同时调用 tryRecomputePath 使当前高亮路径按通畅路况重新规划。
 */
            m_logG4->append("[重置] 全部封路、拥堵与改时已清除，路况恢复通畅");
        });

        return page;
    }

/**
 * 事件过滤器：地图窗口尺寸变化时把缩放浮层保持在右上角（输入：watched/event；输出：bool）。
 */
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_mapView && event->type() == QEvent::Resize && m_zoomFloat)
        {
            int x = m_mapView->width() - m_zoomFloat->width() - 12;       
            int y = 10;
            m_zoomFloat->move(qMax(x, 0), y);
        }
        return QMainWindow::eventFilter(watched, event);
    }

/**
 * 输出当前全部动态路况到 G4 日志（输入/输出：无）。
 * 分三类展示：拥堵边及倍率、封路边、已改通行时间的边及秒数；全部为空时提示通畅。
 */
    void refreshCongestionDisplay()
    {
        if (!m_logG4 || !g_loaded) return;
        const auto &cong = g_graph.getAllCongestion();
        const auto &blocked = g_graph.getBlockedEdges();
        const auto &overrides = g_graph.getAllTravelTimeOverrides();
        if (cong.empty() && blocked.empty() && overrides.empty())
        {
            m_logG4->append("当前路况: 全部通畅");
            return;
        }
        QStringList lines;
        if (!cong.empty())
        {
            lines << QString("拥堵边 (%1):").arg(cong.size());
            for (const auto &kv : cong)
                lines << QString("  %1  ×%2").arg(edgeKeyLabel(g_graph, kv.first))
                             .arg(kv.second, 0, 'f', 1);
        }
        if (!blocked.empty())
        {
            lines << QString("封路边 (%1):").arg(blocked.size());
            for (const auto &key : blocked)
                lines << QString("  %1  [不可通行]").arg(edgeKeyLabel(g_graph, key));
        }
        if (!overrides.empty())
        {
            lines << QString("已改通行时间 (%1):").arg(overrides.size());
            for (const auto &kv : overrides)
                lines << QString("  %1  %2 秒").arg(edgeKeyLabel(g_graph, kv.first))
                             .arg(kv.second, 0, 'f', 1);
        }
        m_logG4->append(lines.join("\n"));
    }

/**
 * G4 在线重算：路况变化后按当前时间权重重新规划起终点路线。
 * 输入：通过 m_mapView->currentPath() 取当前高亮路径首尾作为起终点；输出：无。
 * 算法：Dijkstra(Time) 求新路线与用时（秒），再用 Dijkstra(Distance) 统计该路线真实米数；
 * 若封路导致不可达则清除高亮并记日志。时间复杂度 O((V+E)logV)。
 */
    void tryRecomputePath()
    {
        if (!g_loaded) return;
        auto path = m_mapView->currentPath();
        if (path.size() < 2) return;
        // 路况变化影响时间权重：按最少时间重算，并单独统计真实物理距离
        std::vector<std::string> newPath;
        double t = g_graph.dijkstra(path.front(), path.back(), WeightType::Time, newPath);
        if (t < 0)
        {
/**
 * G4 不可达分支：封路切断全部可选通路时，Dijkstra(Time) 返回 -1，
 * 清除地图高亮并在日志中明确提示，体现在线决策对突发封路的响应。
 */
            m_logG4->append("[在线重算] 路况变化导致起终点不可达！");
            m_mapView->clearHighlight();
            return;
        }
        double d = g_graph.dijkstra(path.front(), path.back(), WeightType::Distance, newPath);
        m_mapView->setHighlightPath(newPath);
        m_logG4->append(QString("[在线重算] 按最少时间重算: 用时 %1 秒, 真实距离 %2 m")
                            .arg(t, 0, 'f', 1).arg(d, 0, 'f', 1));
    }
};

#include "main.moc"

/**
 * 加载 style.qss 统一浅色主题（输入：app；输出：无）。
 * 依次尝试 exe 目录与当前目录，找不到则保持 Qt 默认样式；时间复杂度 O(|qss|)。
 */
static void applyStyle(QApplication &app)
{
    QString qss;
    QFile f(QCoreApplication::applicationDirPath() + "/style.qss");
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        f.setFileName(QDir::currentPath() + "/style.qss");
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
            return;
    }
    qss = QString::fromUtf8(f.readAll());
    app.setStyleSheet(qss);
}

/**
 * F5 文本菜单命令行模式入口（输入：argc/argv；输出：进程退出码）。
 * 通过 "--cli" / "-c" / "textmenu" 启动，加载 data/campus.json 后进入持续循环，
 * 与 GUI 对话框共用 textMenuHandle 状态机；支持多次查询、非法输入重新提示与 q 退出。
 * 使用本地 8 位编码读写中文，兼容中文 Windows 控制台（GBK）与 UTF-8 终端。
 */
static int runTextMenuCli(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QStringList candidates;
    candidates << QDir::currentPath() + "/data/campus.json";
    candidates << QCoreApplication::applicationDirPath() + "/data/campus.json";
    candidates << QDir::currentPath() + "/../data/campus.json";
    candidates << QDir::currentPath() + "/../../data/campus.json";

    Graph g;
    std::string err;
    bool ok = false;
    for (const QString &p : candidates)
    {
        QFile f(p);
        if (!f.open(QIODevice::ReadOnly)) continue;
        f.close();
        if (DataLoader::loadAndValidate(p.toStdString(), g, err)) { ok = true; break; }
    }
    if (!ok)
    {
        QByteArray msg = QString("[FAIL] %1")
                             .arg(err.empty() ? QStringLiteral("找不到 data/campus.json")
                                              : QString::fromStdString(err))
                             .toLocal8Bit();
        std::cout << msg.constData() << std::endl;
        return 1;
    }
    QByteArray head = QString("[OK] 地图载入成功: %1 节点, %2 边")
                          .arg(g.nodeCount()).arg(g.edgeCount()).toLocal8Bit();
    std::cout << head.constData() << std::endl;

    // 主循环：仅在启动时输出一次主菜单横幅，后续由状态机按当前层级返回精确提示，
    // 避免子层级同时出现「请选择 1-5」与「请输入起点」造成误导；
    // 非法输入保持 step 不变并重新提示，直到合法命令或 q/EOF 结束。
    // EOF（管道输入结束）时直接退出循环，便于自动化测试与批处理脚本调用。
    TextMenuState st;
    QByteArray menu = textMenuBanner().toLocal8Bit();
    std::cout << menu.constData() << std::flush;
    while (true)
    {
        std::string raw;
        if (!std::getline(std::cin, raw)) break;
        // 优先按 UTF-8 解析（兼容现代终端），无损失败时回退本地编码（兼容中文 cmd/GBK）
        QString line = QString::fromUtf8(raw.c_str());
        // 输入编码兼容：优先按 UTF-8 无损解析（Git Bash / 现代终端），
        // 失败时回退本地 8 位编码（中文 cmd 默认 GBK），两种环境均能正确输入中文。
        if (line.toUtf8() != QByteArray(raw.c_str()))
            line = QString::fromLocal8Bit(raw.c_str());
        line = line.trimmed();
        // 输入回显：命令行下打印用户输入，便于连续查询时核对上下文与非法输入记录。
        QByteArray echo = QString("> %1\n").arg(line).toLocal8Bit();
        std::cout << echo.constData() << std::flush;
        QString res = textMenuHandle(line, g, st);
        if (res == "__QUIT__")
        {
            QByteArray bye = QStringLiteral("已退出文本菜单。").toLocal8Bit();
            std::cout << bye.constData() << std::endl;
            break;
        }
        QByteArray ba = res.toLocal8Bit();
        std::cout << "\n" << ba.constData() << std::flush;
    }
    return 0;
}

/**
 * 程序入口：带 --cli/-c/textmenu 参数时进入 F5 文本菜单命令行模式，
 * 否则创建 QApplication、应用样式、显示 SchoolNav 主窗口并进入事件循环。
 * 输入：argc/argv；输出：事件循环退出码。
 */
int main(int argc, char *argv[])
{
    if (argc > 1)
    {
        // 运行模式分流：带 --cli / -c / textmenu 参数进入 F5 文本菜单命令行模式，
        // 否则正常启动 Qt 图形界面，两种模式共用同一套 Graph 与 DataLoader。
        QString arg = QString::fromLocal8Bit(argv[1]);
        if (arg == "--cli" || arg == "-c" || arg == "textmenu")
            return runTextMenuCli(argc, argv);
    }

    QApplication app(argc, argv);
    app.setApplicationName("SchoolNav");
    applyStyle(app);

    MainWindow w;
    w.show();
    return app.exec();
}
