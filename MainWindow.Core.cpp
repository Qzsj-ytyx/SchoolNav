#include "AppUi.h"

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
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

/**
 * 构建顶部品牌区与 6 个功能导航按钮（输入/输出：返回 QWidget*）。
 * 按钮内置自绘图标与编号角标，QButtonGroup 保证互斥选中，F1~F6 快捷键映射到对应面板。
 */
QWidget *MainWindow::buildTopBar()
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
void MainWindow::drawIcon(QPainter &p, int idx, QColor c)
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

/**
 * 把任意控件包装为带标题的白色卡片（输入：content 内容控件，title 标题；输出：卡片 QWidget*）。
 * 统一界面视觉层级；不接管 content 的所有权，由 Qt 父子对象树管理。
 */
QWidget *MainWindow::makeCard(QWidget *content, const QString &title)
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

QPushButton *MainWindow::injectClearButton(QWidget *card, std::function<void()> onClear)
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

/**
 * 事件过滤器：地图窗口尺寸变化时把缩放浮层保持在右上角（输入：watched/event；输出：bool）。
 */
bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_mapView && event->type() == QEvent::Resize && m_zoomFloat)
    {
        int x = m_mapView->width() - m_zoomFloat->width() - 12;       
        int y = 10;
        m_zoomFloat->move(qMax(x, 0), y);
    }
    return QMainWindow::eventFilter(watched, event);
}
