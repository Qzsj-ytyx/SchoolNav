#include "AppUi.h"

/**
 * 构建 G2 多策略导航面板（输入/输出：返回 QWidget*）。
 * 提供四种可切换策略：① 最短距离（Dijkstra + Distance）；
 * ② 最少时间（Dijkstra + Time，含可骑行道路时间折减与动态路况）；
 * ③ 途经指定中间点（分段调用 Dijkstra 顺序拼接）；
 * ④ 创新功能「备选路线 Top-3」（Graph::kShortestPaths，Yen's K 短路多方案对比）。
 * 结果区展示总距离、预计用时（秒）、途经站数与逐段文本，并高亮地图路径；
 * 策略④额外显示可点击的候选方案列表，点选任一条即切换地图高亮与详细行程。
 */
QWidget *MainWindow::buildG2Tab()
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
