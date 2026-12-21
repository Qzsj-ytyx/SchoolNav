#include "AppUi.h"

/**
 * G3 辅助：返回两点间最短距离，不可达返回 1e18（输入：g、a、b；输出：double 米）。
 * 内部调用 Dijkstra(Distance)，单次 O((V+E)logV)。
 */
double MainWindow::pathDistBetween(const Graph &g, const std::string &a, const std::string &b)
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
double MainWindow::tourCost(const Graph &g, const std::vector<std::string> &order)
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
std::vector<std::string> MainWindow::closedTour(const std::vector<std::string> &points)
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
std::vector<std::string> MainWindow::greedyTSP(const Graph &g, const std::vector<std::string> &points)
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
std::vector<std::string> MainWindow::bruteForceTSP(const Graph &g, const std::vector<std::string> &points, double &outCost)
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
QWidget *MainWindow::buildG3Tab()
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
