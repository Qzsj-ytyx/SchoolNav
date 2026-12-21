#include "AppUi.h"

/**
 * 构建 G4 动态路况模拟面板（输入/输出：返回 QWidget*）。
 * 两类操作：1) 自动/手动随机制造拥堵与重置全部路况；
 * 2) 指定任意一条道路封路、开通、修改通行时间（秒）或恢复默认时间。
 * 每次路况变化后立即刷新地图并在有高亮路径时触发在线重算，无需重启程序。
 */
QWidget *MainWindow::buildG4Tab()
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
 * 输出当前全部动态路况到 G4 日志（输入/输出：无）。
 * 分三类展示：拥堵边及倍率、封路边、已改通行时间的边及秒数；全部为空时提示通畅。
 */
void MainWindow::refreshCongestionDisplay()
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
void MainWindow::tryRecomputePath()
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
