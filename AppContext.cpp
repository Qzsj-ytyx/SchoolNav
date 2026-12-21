#include "AppContext.h"
#include <QCoreApplication>
#include <QStringList>
#include "DataLoader.h"
#include <QFile>
#include <QDir>
#include <QDebug>
#include <chrono>
#include <algorithm>
#include <sstream>
#include <iomanip>

Graph g_graph;
FloydResult g_floydCache;
bool g_floydReady = false;
bool g_loaded = false;

/**
 * 使 Floyd 缓存失效（输入/输出：无）。重新载入地图或路况变更时调用，避免展示过期矩阵；O(1)。
 */
void invalidateFloydCache() { g_floydReady = false; }


/**
 * GUI 启动时自动定位并载入 campus.json（输入：errMsg 错误串；输出：成功 true / 失败 false）。
 * 算法：依次尝试 exe 目录、当前目录及其上两级目录下的 data/campus.json，
 * 先读入临时 Graph 再调用 DataLoader::loadAndValidate，校验通过才替换全局 g_graph。
 * 这样做保证 F1 校验失败时不会污染已有图状态；时间复杂度 O(V + E)。
 */
bool tryLoadMapGui(std::string &errMsg)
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
QString benchmarkDijkstraVsFloyd(const Graph &g)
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
std::vector<const Node *> resolvePlaceCandidates(const std::string &input)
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


std::string resolvePlaceGui(const std::string &input)
{
    auto hits = resolvePlaceCandidates(input);
    if (hits.size() == 1) return hits.front()->id;
    return "";
}


// 名称未找到或存在多义时，向用户列出全部候选编号与名称，避免只报「未找到」
QString ambiguousPlaceHint(const std::string &input, const QString &prefix)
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
const Edge *findEdge(const Graph &g, const std::string &u, const std::string &v)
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
QString edgeKeyLabel(const Graph &g, const std::string &key)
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
std::vector<const Node *> menuResolve(const Graph &g, const std::string &s)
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
QString menuPlaceError(const Graph &g, const QString &label, const QString &line)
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
 * 把导航路径格式化为可读文本（输入：g 图、path 编号序列、totalDist 总距离米数；输出：QString）。
 * 逐段列出距离、到达编号与名称，统计累计距离与全程骑行可行性，并输出 via 途经点。
 * 算法：单次遍历路径，每段调用 getEdgeWeight(Distance) 与 findEdge；
 * 时间复杂度 O(|path|·E)，空间 O(|path|)。
 */
QString pathToText(const Graph &g, const std::vector<std::string> &path, double totalDist)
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
QString nodeListText()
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
