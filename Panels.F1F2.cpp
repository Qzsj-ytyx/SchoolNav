#include "AppUi.h"

/**
 * 构建 F1 载入校验面板（输入/输出：返回 QWidget*）。
 * 数据概览显示节点数、边数、连通状态；操作区提供重新载入与列出地点；
 * 日志区输出 F1 校验的成功信息或明确错误原因，并带一键清空按钮。
 */
QWidget *MainWindow::buildF1Tab()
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

/**
 * 构建 F2 地点查询面板（输入/输出：返回 QWidget*）。
 * 精确按编号查询展示编号、名称、类别与简要介绍；名称模糊匹配列出全部候选及类别。
 * 输入回车或点击「查询」均触发检索，非法输入给出「未匹配」提示且不崩溃。
 */
QWidget *MainWindow::buildF2Tab()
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
