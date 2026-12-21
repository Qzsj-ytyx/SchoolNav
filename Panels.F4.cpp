#include "AppUi.h"

/**
 * 把 g_floydCache 写入 34×34 距离矩阵表（输入/输出：无）。
 * 表头显示编号（悬停看「编号 名称」），对角线高亮，选中起点行以橙色标识，不可达填 ∞。
 * 可读性：单元格用 10px 等宽数字字体、深色文字；距离取整米显示并在 tooltip 保留 1 位小数；
 * 固定列宽 58px 确保四位数完整显示，避免长小数被 elide 成「39...」。
 * 算法：双重循环填表 O(V^2)；空间 O(V^2) 由 QTableWidget 持有。
 */
void MainWindow::refreshFloydTable()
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
void MainWindow::highlightFloydStartRow()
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

/**
 * 构建 F4 Floyd 全源距离表面板（输入/输出：返回 QWidget*）。
 * 提供「构建全源距离表」「批量一致性验证」与起点/终点查询；
 * 批量验证对所有可达点对逐一比对 Dijkstra 与 Floyd 结果，实现 F4 与 F3 相互验证。
 */
QWidget *MainWindow::buildF4Tab()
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
