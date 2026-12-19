#include <QApplication>
#include <QMainWindow>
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

#include <string>
#include <vector>
#include <sstream>
#include <iomanip>
#include <chrono>
#include <cmath>
#include <algorithm>
#include <limits>
#include <random>

#include "Graph.h"
#include "DataLoader.h"
#include "MapWindow.h"

static Graph g_graph;
static FloydResult g_floydCache;
static bool g_floydReady = false;
static bool g_loaded = false;

static void invalidateFloydCache() { g_floydReady = false; }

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

static std::string resolvePlaceGui(const std::string &input)
{
    const Node *byId = g_graph.getNode(input);
    if (byId) return byId->id;
    auto hits = g_graph.searchNodeByName(input);
    if (hits.size() == 1) return hits.front()->id;
    return "";
}

static const Edge *findEdge(const Graph &g, const std::string &u, const std::string &v)
{
    for (const auto &e : g.getEdges())
    {
        if ((e.u == u && e.v == v) || (e.u == v && e.v == u))
            return &e;
    }
    return nullptr;
}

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

// ==================== 主窗口 ====================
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

        // ---- 顶部工具栏 ----
        rootLay->addWidget(buildTopBar());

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
        connect(btnZoomIn, &QPushButton::clicked, this, [this]() { if(m_mapView) m_mapView->zoomIn(); });
        connect(btnZoomOut, &QPushButton::clicked, this, [this]() { if(m_mapView) m_mapView->zoomOut(); });
        connect(btnResetView, &QPushButton::clicked, this, [this]() { if(m_mapView) m_mapView->resetView(); });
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

        // ---- 底部状态栏 ----
        auto *sb = statusBar();
        sb->showMessage(QString("欢迎使用校园导航系统"));
        m_sbInfo = new QLabel("— 节点 / — 边");
        m_sbFunc = new QLabel("当前：—");
        sb->addWidget(m_sbInfo, 1);
        sb->addPermanentWidget(m_sbFunc);

        // ---- 顶部按钮组：点哪个切哪个 ----
        m_btnGroup = new QButtonGroup(this);
        m_btnGroup->setExclusive(true);
        for (int i = 0; i < 6; ++i) m_btnGroup->addButton(m_navBtns[i], i);
        m_navBtns[0]->setChecked(true);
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
            connect(sc, &QShortcut::activated, this, [this, i]() {
                m_navBtns[i]->setChecked(true);
            });
        }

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
    int m_g2FillCount = 0;
    QWidget *m_zoomFloat = nullptr;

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

        for (int i = 0; i < V; ++i)
        {
            for (int j = 0; j < V; ++j)
            {
                double d = dist[i][j];
                QTableWidgetItem *item;
                if (i == j)
                {
                    item = new QTableWidgetItem("0");
                    item->setBackground(QColor("#EBF1F9"));
                }
                else if (d >= INF || d < 0)
                {
                    item = new QTableWidgetItem("∞");
                    item->setForeground(QColor("#86909C"));
                }
                else
                {
                    item = new QTableWidgetItem(QString::number(d, 'f', 1));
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

    void highlightFloydStartRow()
    {
        if (!m_floydTable || !g_floydReady) return;

        for (int i = 0; i < m_floydTable->rowCount(); ++i)
        {
            for (int j = 0; j < m_floydTable->columnCount(); ++j)
            {
                auto *item = m_floydTable->item(i, j);
                if (!item) continue;
                if (i == j) item->setBackground(QColor("#EBF1F9"));
                else item->setBackground(QColor("#FFFFFF"));
            }
        }

        int row = m_floydStartCombo ? m_floydStartCombo->currentIndex() : -1;
        if (row >= 0 && row < m_floydTable->rowCount())
        {
            for (int j = 0; j < m_floydTable->columnCount(); ++j)
            {
                auto *item = m_floydTable->item(row, j);
                if (item && row != j)
                    item->setBackground(QColor("#FFF7E6"));
            }
        }
    }

    // ==================== 顶部工具栏 ====================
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

    // ==================== 卡片包装辅助 ====================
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
        if (onClear) QObject::connect(btn, &QPushButton::clicked, this, onClear);
        hl->addWidget(btn);
        v->insertWidget(0, titleRow);
        return btn;
    }

    // ==================== F1 载入校验 ====================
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

        connect(btnNodes, &QPushButton::clicked, this, [this]()
        {
            if (!g_loaded) { m_logF1->append("先载入地图"); return; }
            m_logF1->append(nodeListText());
        });

        return page;
    }

    // ==================== F2 地点查询 ====================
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
        auto doQuery = [this, ed]()
        {
            if (!g_loaded) { m_logF2->append("先载入地图"); return; }
            QString in = ed->text().trimmed();
            if (in.isEmpty()) return;
            std::string tok = in.toStdString();
            const Node *byId = g_graph.getNode(tok);
            if (byId)
            {
                m_logF2->append(QString("[%1] %2  类别:%3\n  %4")
                                    .arg(QString::fromStdString(byId->id))
                                    .arg(QString::fromStdString(byId->name))
                                    .arg(QString::fromStdString(byId->category))
                                    .arg(QString::fromStdString(byId->intro)));
            }
            else
            {
                auto hits = g_graph.searchNodeByName(tok);
                if (hits.empty())
                    m_logF2->append(QString("[%1] 未匹配").arg(in));
                else
                {
                    m_logF2->append(QString("[%1] 找到 %2 个:").arg(in).arg(hits.size()));
                    for (const Node *n : hits)
                        m_logF2->append(QString("  [%1] %2 (%3)")
                                            .arg(QString::fromStdString(n->id))
                                            .arg(QString::fromStdString(n->name))
                                            .arg(QString::fromStdString(n->category)));
                }
            }
        };

        connect(btn, &QPushButton::clicked, this, doQuery);
        connect(ed, &QLineEdit::returnPressed, this, doQuery);
        return page;
    }

    // ==================== G2 多策略导航 ====================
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
        cbStrategy->addItem("① 最短距离");
        cbStrategy->addItem("② 最少时间（含骑行折减）");
        cbStrategy->addItem("③ 途经中间点（空格分隔）");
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
        m_g2KpiLabel = new QLabel("总距离 — m    预计用时 — 分钟    途经站数 —");
        m_g2KpiLabel->setObjectName("kpiBar");
        m_g2KpiLabel->setStyleSheet("color: #1D2129; font-weight: 600; padding: 6px 10px; background: #F7F8FA; border-radius: 6px;");
        rLay->addWidget(m_g2KpiLabel);
        m_logG2 = new QTextEdit();
        m_logG2->setReadOnly(true);
        rLay->addWidget(m_logG2, 1);
        auto *g2LogCard = makeCard(resCard, "路径结果");
        injectClearButton(g2LogCard, [this]{ if(m_logG2) m_logG2->clear(); if(m_g2KpiLabel) m_g2KpiLabel->setText("总距离 — m    预计用时 — 分钟    途经站数 —"); });
        v->addWidget(g2LogCard, 1);

        // ---- 槽函数逻辑（一字不动）----
        connect(btnGo, &QPushButton::clicked, this, [this, edStart, edEnd, cbStrategy, edVia]()
        {
            if (!g_loaded) { m_logG2->append("先载入地图"); return; }

            std::string sIn = edStart->text().trimmed().toStdString();
            std::string eIn = edEnd->text().trimmed().toStdString();
            if (sIn.empty() || eIn.empty()) { m_logG2->append("请填写起点和终点"); return; }

            std::string sId = resolvePlaceGui(sIn);
            std::string eId = resolvePlaceGui(eIn);
            if (sId.empty()) { m_logG2->append(QString("起点 [%1] 未找到").arg(edStart->text())); return; }
            if (eId.empty()) { m_logG2->append(QString("终点 [%1] 未找到").arg(edEnd->text())); return; }

            int strat = cbStrategy->currentIndex();

            if (strat == 0)
            {
                std::vector<std::string> path;
                double d = g_graph.dijkstra(sId, eId, WeightType::Distance, path);
                if (d < 0) { m_logG2->append("两点不可达"); m_mapView->clearHighlight(); return; }
                m_logG2->append("—— 最短距离策略 ——");
                m_logG2->append(pathToText(g_graph, path, d));
                m_mapView->setHighlightPath(path);
                if (m_g2KpiLabel) m_g2KpiLabel->setText(QString("总距离 %1 m    预计用时 — 分钟    途经站数 %2")
                                                           .arg(d, 0, 'f', 1).arg(std::max((int)path.size() - 1, 0)));
            }
            else if (strat == 1)
            {
                std::vector<std::string> path;
                double t = g_graph.dijkstra(sId, eId, WeightType::Time, path);
                if (t < 0) { m_logG2->append("两点不可达"); m_mapView->clearHighlight(); return; }
                double d = g_graph.dijkstra(sId, eId, WeightType::Distance, path);
                m_logG2->append("—— 最少时间策略 ——");
                m_logG2->append(QString("预估用时: %1 分钟").arg(t, 0, 'f', 1));
                m_logG2->append(pathToText(g_graph, path, d));
                m_mapView->setHighlightPath(path);
                if (m_g2KpiLabel) m_g2KpiLabel->setText(QString("总距离 %1 m    预计用时 %2 分钟    途经站数 %3")
                                                           .arg(d, 0, 'f', 1).arg(t, 0, 'f', 1).arg(std::max((int)path.size() - 1, 0)));
            }
            else
            {
                QString viaQ = edVia->text().trimmed();
                if (viaQ.isEmpty()) { m_logG2->append("策略③需要填写中间点"); return; }
                std::istringstream iss(viaQ.toStdString());
                std::string tok;
                std::vector<std::string> vias;
                while (iss >> tok)
                {
                    std::string vid = resolvePlaceGui(tok);
                    if (vid.empty()) { m_logG2->append(QString("中间点 [%1] 未找到").arg(QString::fromStdString(tok))); return; }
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

                m_logG2->append("—— 途经中间点策略 ——");
                m_logG2->append(QString("途经顺序: %1").arg(viaQ));
                m_logG2->append(pathToText(g_graph, fullPath, totalDist));
                m_mapView->setHighlightPath(fullPath);
                if (m_g2KpiLabel) m_g2KpiLabel->setText(QString("总距离 %1 m    预计用时 — 分钟    途经站数 %2")
                                                           .arg(totalDist, 0, 'f', 1).arg(std::max((int)fullPath.size() - 1, 0)));
            }
        });

        return page;
    }

    // ==================== F4 Floyd 矩阵 ====================
    QWidget *buildF4Tab()
    {
        auto *page = new QWidget();
        auto *v = new QVBoxLayout(page);
        v->setContentsMargins(14, 14, 14, 14);
        v->setSpacing(12);

        auto *btnCard = new QWidget();
        auto *bLay = new QHBoxLayout(btnCard);
        bLay->setContentsMargins(0, 0, 0, 0);
        QPushButton *btnBuild = new QPushButton("构建 Floyd 全源距离表");
        btnBuild->setObjectName("primary");
        QPushButton *btnVerify = new QPushButton("批量一致性验证");
        bLay->addWidget(btnBuild); bLay->addWidget(btnVerify);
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
        m_floydTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_floydTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_floydTable->setSelectionMode(QAbstractItemView::SingleSelection);
        m_floydTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        m_floydTable->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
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
            if (mismatch == 0)
                m_logF4->append(QString("交叉验证: %1 对可达点全部一致 [OK]").arg(checked));
            else
                m_logF4->append(QString("交叉验证: %1 对中有 %2 对不一致 [X]").arg(checked).arg(mismatch));
        });

        connect(m_floydStartCombo, &QComboBox::currentIndexChanged, this,
                [this](int) { highlightFloydStartRow(); });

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
                m_floydResultLabel->setText(QString("终点「%1」未找到").arg(endRaw));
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

    // ==================== G3 游览路线规划 ====================
    static double pathDistBetween(const Graph &g, const std::string &a, const std::string &b)
    {
        std::vector<std::string> dummy;
        double d = g.dijkstra(a, b, WeightType::Distance, dummy);
        return d < 0 ? 1e18 : d;
    }

    static double tourCost(const Graph &g, const std::vector<std::string> &order)
    {
        double total = 0;
        for (size_t i = 1; i < order.size(); ++i)
            total += pathDistBetween(g, order[i - 1], order[i]);
        return total;
    }

    static std::vector<std::string> greedyTSP(const Graph &g, const std::vector<std::string> &points)
    {
        if (points.size() <= 2) return points;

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
        return tour;
    }

    static std::vector<std::string> bruteForceTSP(const Graph &g, const std::vector<std::string> &points, double &outCost)
    {
        int n = (int)points.size();
        std::vector<int> idx(n);
        for (int i = 0; i < n; ++i) idx[i] = i;

        outCost = 1e18;
        std::vector<std::string> bestOrder;

        do
        {
            double c = 0;
            for (int i = 1; i < n; ++i)
            {
                std::vector<std::string> dum;
                double d = g.dijkstra(points[idx[i - 1]], points[idx[i]], WeightType::Distance, dum);
                if (d < 0) { c = 1e18; break; }
                c += d;
            }
            if (c < outCost)
            {
                outCost = c;
                bestOrder = points;
                std::vector<std::string> tmp(n);
                for (int i = 0; i < n; ++i) tmp[i] = points[idx[i]];
                bestOrder = tmp;
            }
        } while (std::next_permutation(idx.begin(), idx.end()));

        return bestOrder;
    }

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
        QPushButton *btnPlan = new QPushButton("贪心规划");
        btnPlan->setObjectName("primary");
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
        auto collectPoints = [this, edPoints]() -> std::vector<std::string>
        {
            std::vector<std::string> pts;
            std::istringstream iss(edPoints->text().trimmed().toStdString());
            std::string tok;
            while (iss >> tok)
            {
                std::string id = resolvePlaceGui(tok);
                if (id.empty()) { m_logG3->append(QString("[%1] 未找到").arg(QString::fromStdString(tok))); return {}; }
                pts.push_back(id);
            }
            return pts;
        };

        auto doPlan = [this, edPoints, collectPoints]()
        {
            if (!g_loaded) { m_logG3->append("先载入地图"); return; }
            std::vector<std::string> pts = collectPoints();
            if (pts.size() < 4) { m_logG3->append("请输入至少 4 个景点"); return; }

            std::vector<std::string> greedy = greedyTSP(g_graph, pts);
            double greedyCost = tourCost(g_graph, greedy);
            double inputCost = tourCost(g_graph, pts);

            QString out = QString("景点数 k=%1\n").arg(pts.size());
            out += QString("按输入顺序总距离: %1 m\n").arg(inputCost, 0, 'f', 1);
            out += QString("贪心近似总距离:   %1 m\n").arg(greedyCost, 0, 'f', 1);
            double ratio = (inputCost > 0) ? greedyCost / inputCost : 1;
            out += QString("优化率: %1 -> %2 (贪心/顺序 = %3%)\n")
                       .arg(inputCost, 0, 'f', 0).arg(greedyCost, 0, 'f', 0)
                       .arg(ratio * 100, 0, 'f', 1);

            out += "\n贪心访问顺序:\n";
            std::vector<std::string> full;
            for (size_t i = 0; i < greedy.size(); ++i)
            {
                const Node *n = g_graph.getNode(greedy[i]);
                out += QString("  %1. [%2] %3\n")
                           .arg(i + 1)
                           .arg(QString::fromStdString(greedy[i]))
                           .arg(n ? QString::fromStdString(n->name) : "?");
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

            QString out = QString("==== 穷举对照 (k=%1) ====\n").arg(pts.size());
            out += QString("贪心总距离: %1 m\n").arg(greedyCost, 0, 'f', 1);
            out += QString("穷举最优:   %1 m\n").arg(bruteCost, 0, 'f', 1);
            double ratio = greedyCost / bruteCost;
            out += QString("近似比: %1  (贪心/最优)\n").arg(ratio, 0, 'f', 3);
            out += QString("穷举用时: %1 us\n").arg(us);

            out += "\n最优顺序:\n";
            for (size_t i = 0; i < bruteOrder.size(); ++i)
            {
                const Node *n = g_graph.getNode(bruteOrder[i]);
                out += QString("  %1. [%2] %3\n")
                           .arg(i + 1)
                           .arg(QString::fromStdString(bruteOrder[i]))
                           .arg(n ? QString::fromStdString(n->name) : "?");
            }

            m_logG3->append(out);
        };

        connect(btnPlan, &QPushButton::clicked, this, doPlan);
        connect(btnBrute, &QPushButton::clicked, this, doBrute);

        return page;
    }

    // ==================== G4 动态路况 ====================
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

        auto *chkSim = new QCheckBox("开启自动模拟（每2秒随机制造拥堵）");
        auto *spinCount = new QSpinBox();
        spinCount->setRange(1, 15);
        spinCount->setValue(3);
        spinCount->setPrefix("每次制造拥堵边数: ");

        auto *btnRow = new QHBoxLayout();
        auto *btnManual = new QPushButton("手动制造拥堵");
        btnManual->setObjectName("primary");
        auto *btnReset = new QPushButton("重置所有拥堵");
        btnRow->addWidget(btnManual); btnRow->addWidget(btnReset);
        btnRow->addStretch(1);

        cLay->addWidget(chkSim);
        cLay->addWidget(spinCount);
        cLay->addLayout(btnRow);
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
        m_logG4->append("  3. 地图上拥堵边以橙/红色高亮，正常边为绿色");
        m_logG4->append("在线算法的优化方向（如 LPA* / D* Lite）可以避免每次全图重算，");
        m_logG4->append("只更新受影响节点，但本演示用全图重算保证正确性。");
        lLay->addWidget(m_logG4);
        auto *g4LogCard = makeCard(logCard, "日志 & 在线算法说明");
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
            m_logG4->append("  3. 地图上拥堵边以橙/红色高亮，正常边为绿色");
            m_logG4->append("在线算法的优化方向（如 LPA* / D* Lite）可以避免每次全图重算，");
            m_logG4->append("只更新受影响节点，但本演示用全图重算保证正确性。");
        };
        injectClearButton(g4LogCard, [this, g4RestoreIntro]{ if(m_logG4) g4RestoreIntro(); });
        v->addWidget(g4LogCard, 1);

        // ---- 槽函数逻辑（一字不动）----
        m_simTimer = new QTimer(this);
        connect(m_simTimer, &QTimer::timeout, this, [=]() {
            if (!g_loaded) return;
            g_graph.randomCongestion(spinCount->value());
            m_mapView->update();
            refreshCongestionDisplay();
            tryRecomputePath();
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

        connect(btnManual, &QPushButton::clicked, this, [=]() {
            if (!g_loaded) { m_logG4->append("先载入地图"); return; }
            g_graph.randomCongestion(spinCount->value());
            m_mapView->update();
            refreshCongestionDisplay();
            tryRecomputePath();
        });

        connect(btnReset, &QPushButton::clicked, this, [=]() {
            if (!g_loaded) return;
            m_simTimer->stop();
            chkSim->setChecked(false);
            g_graph.resetCongestion();
            m_mapView->update();
            refreshCongestionDisplay();
            m_logG4->append("[重置] 所有拥堵已清除，路况恢复通畅");
        });

        return page;
    }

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

    void refreshCongestionDisplay()
    {
        if (!m_logG4 || !g_loaded) return;
        const auto &cong = g_graph.getAllCongestion();
        if (cong.empty())
        {
            m_logG4->append("当前路况: 全部通畅");
            return;
        }
        QStringList lines;
        lines << QString("当前拥堵边数: %1").arg(cong.size());
        for (const auto &kv : cong)
        {
            std::string u = kv.first.substr(0, kv.first.find('-'));
            std::string v = kv.first.substr(kv.first.find('-') + 1);
            const Node *nu = g_graph.getNode(u);
            const Node *nv = g_graph.getNode(v);
            QString uname = nu ? QString::fromStdString(nu->name) : QString::fromStdString(u);
            QString vname = nv ? QString::fromStdString(nv->name) : QString::fromStdString(v);
            lines << QString("  [%1 ↔ %2] 拥堵系数 ×%3")
                         .arg(uname, vname)
                         .arg(kv.second, 0, 'f', 1);
        }
        m_logG4->append(lines.join("\n"));
    }

    void tryRecomputePath()
    {
        if (!g_loaded) return;
        auto path = m_mapView->currentPath();
        if (path.empty()) return;
        if (path.size() < 2) return;
        double d = g_graph.dijkstra(path.front(), path.back(), WeightType::Distance, path);
        if (d < 0)
        {
            m_logG4->append("[在线重算] 拥堵导致原路径不可达！");
            m_mapView->clearHighlight();
            return;
        }
        m_mapView->setHighlightPath(path);
        m_logG4->append(QString("[在线重算] 拥堵更新！新最短距离: %1").arg(d, 0, 'f', 1));
    }
};

#include "main.moc"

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

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName("SchoolNav");
    applyStyle(app);

    MainWindow w;
    w.show();
    return app.exec();
}
