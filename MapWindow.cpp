#include "MapWindow.h"
#include <QPainter>
#include <QPen>
#include <QBrush>
#include <QFont>
#include <QColor>
#include <QWheelEvent>
#include <QMouseEvent>
#include <QTransform>
#include <QToolTip>
#include <QHash>
#include <algorithm>
#include <cmath>

MapWindow::MapWindow(QWidget *parent)
    : QWidget(parent)
    , m_zoom(1.0)
    , m_panX(0.0)
    , m_panY(0.0)
    , m_dragging(false)
{
    setMinimumSize(600, 480);
    setMouseTracking(true);
}

void MapWindow::setGraph(const Graph *g)
{
    m_graph = g;
    m_nodeScreenPos.clear();
    m_selectedNode.clear();
    m_filterCategory.clear();
    m_legendCategoryRects.clear();
    computeLayout();
    update();
}

void MapWindow::setHighlightPath(const std::vector<std::string> &path)
{
    m_highlightPath = path;
    update();
}

void MapWindow::clearHighlight()
{
    m_highlightPath.clear();
    update();
}

std::vector<std::string> MapWindow::currentPath() const
{
    return m_highlightPath;
}

void MapWindow::clearSelectedNode()
{
    if (!m_selectedNode.empty())
    {
        m_selectedNode.clear();
        update();
    }
}

void MapWindow::setFilterCategory(const QString &cat)
{
    m_filterCategory = cat;
    update();
}

void MapWindow::resetView()
{
    m_zoom = 1.0;
    m_panX = 0.0;
    m_panY = 0.0;
    update();
}

void MapWindow::zoomIn()
{
    m_zoom = std::min(4.0, m_zoom * 1.25);
    update();
}

void MapWindow::zoomOut()
{
    m_zoom = std::max(0.5, m_zoom / 1.25);
    update();
}

void MapWindow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    computeLayout();
}

void MapWindow::wheelEvent(QWheelEvent *event)
{
    QPointF cursorPt = event->position();

    QTransform tBefore;
    tBefore.translate(width() / 2.0 + m_panX, height() / 2.0 + m_panY);
    tBefore.scale(m_zoom, m_zoom);
    tBefore.translate(-width() / 2.0, -height() / 2.0);
    QPointF logicalBefore = tBefore.inverted().map(cursorPt);

    double factor = event->angleDelta().y() > 0 ? 1.15 : 1.0 / 1.15;
    double newZoom = std::max(0.5, std::min(4.0, m_zoom * factor));

    QTransform tAfter;
    tAfter.translate(width() / 2.0 + m_panX, height() / 2.0 + m_panY);
    tAfter.scale(newZoom, newZoom);
    tAfter.translate(-width() / 2.0, -height() / 2.0);
    QPointF screenAfter = tAfter.map(logicalBefore);

    m_panX += (cursorPt.x() - screenAfter.x());
    m_panY += (cursorPt.y() - screenAfter.y());
    m_zoom = newZoom;

    update();
}

int MapWindow::hitTestNode(const QPointF &screenPt) const
{
    if (!m_graph || m_graph->nodeCount() == 0 || m_nodeScreenPos.size() != m_graph->nodeCount())
        return -1;

    QTransform t;
    t.translate(width() / 2.0 + m_panX, height() / 2.0 + m_panY);
    t.scale(m_zoom, m_zoom);
    t.translate(-width() / 2.0, -height() / 2.0);

    QPointF logicalPt = t.inverted().map(screenPt);

    double hitR = 11.0 / std::max(0.01, m_zoom);

    int best = -1;
    double bestD = 1e9;
    for (int i = 0; i < m_graph->nodeCount(); ++i)
    {
        QPointF pt = m_nodeScreenPos[i];
        double d = std::hypot(pt.x() - logicalPt.x(), pt.y() - logicalPt.y());
        if (d < hitR && d < bestD)
        {
            bestD = d;
            best = i;
        }
    }
    return best;
}

void MapWindow::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) return;

    m_pressed = true;
    m_pressPos = event->pos();
    m_dragging = false;
    m_pressOnLegendTitle = false;

    if (m_legendTitleRect.contains(event->pos()))
    {
        m_pressOnLegendTitle = true;
        return;
    }

    for (const auto &pair : m_legendCategoryRects)
    {
        if (pair.second.contains(event->pos()))
        {
            m_pressOnLegend = true;
            return;
        }
    }

    m_lastPan = event->pos();
}

void MapWindow::mouseMoveEvent(QMouseEvent *event)
{
    QPointF pos = event->pos();

    if (m_pressed && !m_pressOnLegend)
    {
        QPoint curPt = event->pos();
        double moved = std::hypot(curPt.x() - m_pressPos.x(), curPt.y() - m_pressPos.y());
        if (!m_dragging && moved > 5.0)
        {
            m_dragging = true;
        }
        if (m_dragging)
        {
            QPointF delta = curPt - m_lastPan;
            m_panX += delta.x();
            m_panY += delta.y();
            m_lastPan = curPt;
            update();
            QToolTip::hideText();
            return;
        }
    }

    if (!m_dragging)
    {
        int idx = hitTestNode(pos);
        if (idx >= 0)
        {
            const Node &n = m_graph->getNodes()[idx];
            QString tip = QString("[%1] %2\n类别: %3\n%4")
                              .arg(QString::fromStdString(n.id))
                              .arg(QString::fromStdString(n.name))
                              .arg(QString::fromStdString(n.category))
                              .arg(QString::fromStdString(n.intro));
            if (tip != m_hoveredNodeTip)
            {
                m_hoveredNodeTip = tip;
                QToolTip::showText(event->globalPosition().toPoint(), tip, this);
            }
            emit nodeHovered(n.id);
        }
        else
        {
            if (!m_hoveredNodeTip.isEmpty())
            {
                m_hoveredNodeTip.clear();
                QToolTip::hideText();
            }
        }
    }
}

void MapWindow::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) return;

    QPoint curPt = event->pos();

    if (m_pressed)
    {
        if (m_pressOnLegendTitle && !m_dragging)
        {
            m_legendCollapsed = !m_legendCollapsed;
            update();
        }
        else if (m_pressOnLegend && !m_dragging)
        {
            for (const auto &pair : m_legendCategoryRects)
            {
                if (pair.second.contains(curPt))
                {
                    emit legendCategoryClicked(pair.first);
                    break;
                }
            }
        }
        else if (!m_dragging)
        {
            double moved = std::hypot(curPt.x() - m_pressPos.x(), curPt.y() - m_pressPos.y());
            if (moved < 5.0 && !m_pressOnLegend && !m_pressOnLegendTitle)
            {
                int idx = hitTestNode(curPt);
                if (idx >= 0)
                {
                    const Node &n = m_graph->getNodes()[idx];
                    m_selectedNode = n.id;
                    update();
                    emit nodeClicked(n.id);
                }
            }
        }
    }

    m_pressed = false;
    m_dragging = false;
    m_pressOnLegend = false;
    m_pressOnLegendTitle = false;
}

void MapWindow::leaveEvent(QEvent *event)
{
    QWidget::leaveEvent(event);
    QToolTip::hideText();
    m_hoveredNodeTip.clear();
}

void MapWindow::computeLayout()
{
    if (!m_graph || m_graph->nodeCount() == 0)
    {
        m_nodeScreenPos.clear();
        return;
    }

    int W = width();
    int H = height();
    if (W < 20 || H < 20) return;

    double minX = 1e9, maxX = -1e9, minY = 1e9, maxY = -1e9;
    for (const auto &n : m_graph->getNodes())
    {
        minX = std::min(minX, (double)n.x);
        maxX = std::max(maxX, (double)n.x);
        minY = std::min(minY, (double)n.y);
        maxY = std::max(maxY, (double)n.y);
    }

    double rangeX = maxX - minX;
    double rangeY = maxY - minY;
    if (rangeX < 1) rangeX = 1;
    if (rangeY < 1) rangeY = 1;

    double pad = 60;
    double scaleX = (W - 2 * pad) / rangeX;
    double scaleY = (H - 2 * pad) / rangeY;
    double scale = std::min(scaleX, scaleY);

    double offsetX = (W - rangeX * scale) / 2.0 - minX * scale;
    double offsetY = (H - rangeY * scale) / 2.0 - minY * scale;

    m_nodeScreenPos.resize(m_graph->nodeCount());
    for (int i = 0; i < m_graph->nodeCount(); ++i)
    {
        const Node &n = m_graph->getNodes()[i];
        double sx = n.x * scale + offsetX;
        double sy = n.y * scale + offsetY;
        m_nodeScreenPos[i] = QPointF(sx, sy);
    }
}

QPointF MapWindow::nodeToScreen(int x, int y) const
{
    if (m_graph && m_graph->nodeCount() > 0 && m_nodeScreenPos.size() == m_graph->nodeCount())
    {
        for (int i = 0; i < m_graph->nodeCount(); ++i)
        {
            const Node &n = m_graph->getNodes()[i];
            if (n.x == x && n.y == y)
                return m_nodeScreenPos[i];
        }
    }
    return QPointF(x, y);
}

static QColor categoryColor(const QString &cat)
{
    if (cat.contains("门"))     return QColor(220, 50, 50);
    if (cat.contains("食堂"))   return QColor(230, 140, 30);
    if (cat.contains("教学"))   return QColor(60, 120, 220);
    if (cat.contains("宿舍"))   return QColor(100, 180, 80);
    if (cat.contains("实验"))   return QColor(120, 60, 190);
    if (cat.contains("体育") || cat.contains("运动")) return QColor(220, 200, 40);
    if (cat.contains("医疗"))   return QColor(230, 120, 170);
    if (cat.contains("广场"))   return QColor(200, 160, 100);
    if (cat.contains("图书"))   return QColor(120, 170, 220);
    if (cat.contains("办公"))   return QColor(160, 160, 200);
    if (cat.contains("活动"))   return QColor(230, 130, 160);
    if (cat.contains("礼堂"))   return QColor(190, 80, 210);
    if (cat.contains("景点") || cat.contains("地标") || cat.contains("绿地")) return QColor(80, 190, 130);
    return QColor(80, 80, 80);
}

// 地块形状与配色：严格参照真实校园地图的四色系与几何形状
//   绿=植被/广场  蓝=教学/图书/场馆  黄=活动场地/球场  粉=食堂/景观湖  白=校门/公寓  红=地标
enum class ShapeKind { Rect, Ellipse, Gate, Hospital, Dorm, FieldGroup, TeachingRow };

struct RegionBox {
    double hw = 16, hh = 14;          // 半宽/半高（基准窗口 730x700，像素）
    ShapeKind shape = ShapeKind::Rect;
    QColor fill = QColor(234, 238, 242);
    QColor stroke = QColor(180, 188, 196);
    int cells = 0;                    // 公寓区横向格数 / 球场条数
};

static RegionBox regionBox(const std::string &id)
{
    static const QColor C_GRN_F(198, 239, 224), C_GRN_S(70, 194, 150);
    static const QColor C_BLU_F(203, 226, 250), C_BLU_S(91, 155, 224);
    static const QColor C_YEL_F(253, 239, 184), C_YEL_S(227, 189, 63);
    static const QColor C_PNK_F(250, 217, 229), C_PNK_S(232, 124, 160);
    static const QColor C_WHT_F(255, 255, 255), C_WHT_S(128, 138, 152);
    static const QColor C_DRM_F(242, 245, 250), C_DRM_S(154, 168, 188);
    static const QColor C_RED_F(251, 213, 213), C_RED_S(222, 68, 68);

    static const QHash<QString, RegionBox> table = {
        // 校门：白色横牌
        {"1",  {24,  8, ShapeKind::Gate,       C_WHT_F, C_WHT_S, 0}},
        {"2",  {24,  8, ShapeKind::Gate,       C_WHT_F, C_WHT_S, 0}},
        {"3",  {24,  8, ShapeKind::Gate,       C_WHT_F, C_WHT_S, 0}},
        // 校医院：白底红十字矩形
        {"4",  {30, 15, ShapeKind::Hospital,   C_WHT_F, C_WHT_S, 0}},
        // 体育馆：大蓝圆
        {"5",  {36, 32, ShapeKind::Ellipse,    C_BLU_F, C_BLU_S, 0}},
        // 荟萃苑 粉圆 / 荟萃广场 绿竖块
        {"6",  {17, 17, ShapeKind::Ellipse,    C_PNK_F, C_PNK_S, 0}},
        {"7",  {18, 26, ShapeKind::Rect,       C_GRN_F, C_GRN_S, 0}},
        // 玉兰苑 粉小圆 / 大学生活动中心 蓝小方
        {"8",  {13, 13, ShapeKind::Ellipse,    C_PNK_F, C_PNK_S, 0}},
        {"9",  {14, 14, ShapeKind::Rect,       C_BLU_F, C_BLU_S, 0}},
        // 图书馆 蓝竖条 / 行政楼 蓝竖块 / 多媒体中心 蓝小方 / 基础实验楼 蓝横条
        {"10", {10, 25, ShapeKind::Rect,       C_BLU_F, C_BLU_S, 0}},
        {"11", {12, 18, ShapeKind::Rect,       C_BLU_F, C_BLU_S, 0}},
        {"12", {16, 12, ShapeKind::Rect,       C_BLU_F, C_BLU_S, 0}},
        {"13", {32, 11, ShapeKind::Rect,       C_BLU_F, C_BLU_S, 0}},
        // 求索园 大绿块 / 新图书馆 大蓝圆
        {"14", {40, 34, ShapeKind::Rect,       C_GRN_F, C_GRN_S, 0}},
        {"15", {36, 36, ShapeKind::Ellipse,    C_BLU_F, C_BLU_S, 0}},
        // 南堂 蓝横条 / 西廊 东廊 蓝竖块
        {"16", {32, 12, ShapeKind::Rect,       C_BLU_F, C_BLU_S, 0}},
        {"17", {18, 26, ShapeKind::Rect,       C_BLU_F, C_BLU_S, 0}},
        {"18", {18, 26, ShapeKind::Rect,       C_BLU_F, C_BLU_S, 0}},
        // 运动场区：一组黄色球场竖条
        {"19", {44, 30, ShapeKind::FieldGroup, C_YEL_F, C_YEL_S, 5}},
        // 小黄山 大绿块
        {"20", {38, 32, ShapeKind::Rect,       C_GRN_F, C_GRN_S, 0}},
        // 创造太阳 红圆
        {"21", {15, 15, ShapeKind::Ellipse,    C_RED_F, C_RED_S, 0}},
        // 南教楼 文理楼 蓝竖块 / 综合实验楼 逸夫礼堂 蓝横条
        {"22", {22, 26, ShapeKind::Rect,       C_BLU_F, C_BLU_S, 0}},
        {"23", {22, 26, ShapeKind::Rect,       C_BLU_F, C_BLU_S, 0}},
        {"24", {34, 17, ShapeKind::Rect,       C_BLU_F, C_BLU_S, 0}},
        {"25", {26, 13, ShapeKind::Rect,       C_BLU_F, C_BLU_S, 0}},
        // 工科楼：一排四个蓝色横条
        {"26", {40, 14, ShapeKind::TeachingRow,C_BLU_F, C_BLU_S, 4}},
        // 唐岛湾 粉圆
        {"27", {17, 17, ShapeKind::Ellipse,    C_PNK_F, C_PNK_S, 0}},
        // 沙滩排球场 / 体育场：黄色竖条
        {"28", {10, 32, ShapeKind::Rect,       C_YEL_F, C_YEL_S, 0}},
        {"29", {14, 40, ShapeKind::Rect,       C_YEL_F, C_YEL_S, 0}},
        // 公寓区：白色带横格的楼栋块
        {"32", {18, 28, ShapeKind::Dorm,       C_DRM_F, C_DRM_S, 3}},
        {"33", {18, 34, ShapeKind::Dorm,       C_DRM_F, C_DRM_S, 6}},
        {"34", {18, 22, ShapeKind::Dorm,       C_DRM_F, C_DRM_S, 2}},
        {"35", {18, 22, ShapeKind::Dorm,       C_DRM_F, C_DRM_S, 2}},
        {"36", {18, 36, ShapeKind::Dorm,       C_DRM_F, C_DRM_S, 6}}
    };
    QString q = QString::fromStdString(id);
    if (table.contains(q)) return table.value(q);
    return {16, 14, ShapeKind::Rect, QColor(234, 238, 242), QColor(180, 188, 196), 0};
}

// 按地块形状绘制：圆形/横条/竖条/校门牌/红十字/球场群/公寓格/工科楼排
static void drawRegionShape(QPainter &p, const QRectF &r, const RegionBox &rb, double lw)
{
    p.setBrush(rb.fill);
    p.setPen(QPen(rb.stroke, lw));
    switch (rb.shape)
    {
    case ShapeKind::Ellipse:
        p.drawEllipse(r);
        break;
    case ShapeKind::Gate:
        p.drawRoundedRect(r, 2, 2);
        break;
    case ShapeKind::Hospital:
        p.drawRoundedRect(r, 3, 3);
        break;
    case ShapeKind::FieldGroup: {
        p.drawRoundedRect(r, 3, 3);
        int n = std::max(1, rb.cells);
        double gap = 2.5, pad = 3.5;
        double cw = (r.width() - 2 * pad - (n - 1) * gap) / n;
        for (int k = 0; k < n; ++k)
        {
            QRectF cr(r.left() + pad + k * (cw + gap), r.top() + pad, cw, r.height() - 2 * pad);
            p.setBrush(QColor(248, 214, 96));
            p.setPen(QPen(QColor(214, 174, 48), 0.8));
            p.drawRoundedRect(cr, 1.5, 1.5);
        }
        break;
    }
    case ShapeKind::TeachingRow: {
        p.drawRoundedRect(r, 3, 3);
        int n = std::max(1, rb.cells);
        double gap = 2.5, pad = 3.0;
        double cw = (r.width() - 2 * pad - (n - 1) * gap) / n;
        for (int k = 0; k < n; ++k)
        {
            QRectF cr(r.left() + pad + k * (cw + gap), r.top() + pad, cw, r.height() - 2 * pad);
            p.setBrush(QColor(186, 216, 250));
            p.setPen(QPen(rb.stroke, 0.9));
            p.drawRoundedRect(cr, 2, 2);
        }
        break;
    }
    case ShapeKind::Dorm: {
        p.drawRoundedRect(r, 3, 3);
        int n = std::max(1, rb.cells);
        p.setPen(QPen(rb.stroke, 0.9));
        for (int k = 1; k < n; ++k)
        {
            double y = r.top() + r.height() * k / n;
            p.drawLine(QPointF(r.left() + 2, y), QPointF(r.right() - 2, y));
        }
        break;
    }
    case ShapeKind::Rect:
    default:
        p.drawRoundedRect(r, 5, 5);
        break;
    }
}

static bool isDenseNode(const std::string &id)
{
    static const QSet<QString> dense = {
        "9", "11", "12", "13", "14", "15", "17", "18",
        "21", "22", "24", "25", "26", "32"
    };
    return dense.contains(QString::fromStdString(id));
}

static bool matchesCategoryFilter(const QString &filter, const Node &n)
{
    if (filter.isEmpty()) return true;
    QString cat = QString::fromStdString(n.category);
    if (filter == "校门" && cat.contains("门")) return true;
    if (filter == "教学楼" && cat.contains("教学")) return true;
    if (filter == "食堂" && cat.contains("食堂")) return true;
    if (filter == "宿舍" && cat.contains("宿舍")) return true;
    if (filter == "实验" && cat.contains("实验")) return true;
    if (filter == "体育" && (cat.contains("体育") || cat.contains("运动"))) return true;
    if (filter == "医疗" && cat.contains("医疗")) return true;
    if (filter == "图书" && cat.contains("图书")) return true;
    if (filter == "活动" && cat.contains("活动")) return true;
    if (filter == "礼堂" && cat.contains("礼堂")) return true;
    if (filter == "景点" && (cat.contains("景点") || cat.contains("地标") || cat.contains("绿地"))) return true;
    if (filter == "广场" && cat.contains("广场")) return true;
    return false;
}

void MapWindow::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    p.fillRect(rect(), QColor(238, 242, 246));

    if (!m_graph)
    {
        p.setPen(QColor(180, 50, 50));
        p.setFont(QFont("Microsoft YaHei", 14));
        p.drawText(rect(), Qt::AlignCenter, "尚未载入地图数据");
        return;
    }

    if (m_nodeScreenPos.size() != m_graph->nodeCount())
        computeLayout();

    QTransform t;
    t.translate(width() / 2.0 + m_panX, height() / 2.0 + m_panY);
    t.scale(m_zoom, m_zoom);
    t.translate(-width() / 2.0, -height() / 2.0);
    p.setTransform(t);

    int N = m_graph->nodeCount();

    // 校园浅绿底：模拟真实地图的植被底色 + 灰色道路框架
    if (N > 0)
    {
        double minX = 1e9, maxX = -1e9, minY = 1e9, maxY = -1e9;
        for (int i = 0; i < N; ++i)
        {
            minX = std::min(minX, m_nodeScreenPos[i].x());
            maxX = std::max(maxX, m_nodeScreenPos[i].x());
            minY = std::min(minY, m_nodeScreenPos[i].y());
            maxY = std::max(maxY, m_nodeScreenPos[i].y());
        }
        QRectF campus(minX - 46, minY - 46, (maxX - minX) + 92, (maxY - minY) + 92);
        p.setPen(QPen(QColor(196, 214, 202), 2));
        p.setBrush(QColor(224, 240, 230));
        p.drawRoundedRect(campus, 18, 18);
    }

    // 第一层：道路（灰色路面 + 拥堵着色）；导航路径留到地块之上单独绘制
    for (const auto &e : m_graph->getEdges())
    {
        const Node *nu = m_graph->getNode(e.u);
        const Node *nv = m_graph->getNode(e.v);
        if (!nu || !nv) continue;

        bool onPath = false;
        if (m_highlightPath.size() >= 2)
        {
            for (size_t i = 0; i + 1 < m_highlightPath.size(); ++i)
            {
                const std::string &a = m_highlightPath[i];
                const std::string &b = m_highlightPath[i + 1];
                if ((a == e.u && b == e.v) || (a == e.v && b == e.u))
                {
                    onPath = true;
                    break;
                }
            }
        }
        if (onPath) continue;

        p.setOpacity(1.0);
        if (!m_filterCategory.isEmpty())
        {
            bool uHit = matchesCategoryFilter(m_filterCategory, *nu);
            bool vHit = matchesCategoryFilter(m_filterCategory, *nv);
            p.setOpacity(uHit || vHit ? 1.0 : 0.22);
        }

        QPointF pu = nodeToScreen(nu->x, nu->y);
        QPointF pv = nodeToScreen(nv->x, nv->y);
        double cf = m_graph->getEdgeCongestionFactor(e.u, e.v);

        if (cf > 3.0)       p.setPen(QPen(QColor(180, 20, 20), 3.4, Qt::SolidLine));
        else if (cf > 2.0)  p.setPen(QPen(QColor(230, 80, 30), 3.0, Qt::SolidLine));
        else if (cf > 1.2)  p.setPen(QPen(QColor(240, 160, 40), 2.6, Qt::SolidLine));
        else if (e.bike_allowed) p.setPen(QPen(QColor(196, 204, 210), 3.0, Qt::SolidLine));
        else                p.setPen(QPen(QColor(178, 184, 190), 2.4, Qt::DashLine));
        p.drawLine(pu, pv);
    }

    // 第二层：浅色地块色块（一个地点一块区域），形状与尺寸贴合真实校园地图
    double winRatio = std::max(0.75, std::min(1.5, std::min(width() / 730.0, height() / 700.0)));
    for (int i = 0; i < N; ++i)
    {
        const Node &n = m_graph->getNodes()[i];
        QPointF pt = m_nodeScreenPos[i];
        QString cat = QString::fromStdString(n.category);
        bool filterHit = matchesCategoryFilter(m_filterCategory, n);
        bool isSelected = (m_selectedNode == n.id);
        bool onPath = false;
        for (size_t j = 0; j < m_highlightPath.size(); ++j)
            if (m_highlightPath[j] == n.id) { onPath = true; break; }

        p.setOpacity(filterHit ? 1.0 : (m_filterCategory.isEmpty() ? 1.0 : 0.18));

        RegionBox rb = regionBox(n.id);
        double hw = rb.hw * winRatio;
        double hh = rb.hh * winRatio;
        QRectF r(pt.x() - hw, pt.y() - hh, 2 * hw, 2 * hh);

        if (onPath)
        {
            rb.fill = QColor(226, 240, 255);
            rb.stroke = QColor(20, 120, 220);
        }
        if (isSelected)
            rb.stroke = QColor(255, 140, 0);
        drawRegionShape(p, r, rb, isSelected ? 2.4 : (onPath ? 2.0 : 1.3));
    }

    // 第三层：导航高亮路径置顶，保证蓝色路线连贯清晰
    if (m_highlightPath.size() >= 2)
    {
        p.setOpacity(1.0);
        for (const auto &e : m_graph->getEdges())
        {
            bool onPath = false;
            for (size_t i = 0; i + 1 < m_highlightPath.size(); ++i)
            {
                const std::string &a = m_highlightPath[i];
                const std::string &b = m_highlightPath[i + 1];
                if ((a == e.u && b == e.v) || (a == e.v && b == e.u))
                {
                    onPath = true;
                    break;
                }
            }
            if (!onPath) continue;
            const Node *nu = m_graph->getNode(e.u);
            const Node *nv = m_graph->getNode(e.v);
            if (!nu || !nv) continue;
            p.setPen(QPen(QColor(20, 120, 220), 4.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(nodeToScreen(nu->x, nu->y), nodeToScreen(nv->x, nv->y));
        }
    }

    p.setOpacity(1.0);

    // 名称直接写进色块（像参考图片一样，色块即标签），不另加白底方块与编号
    // 自适应字号与折行，让文字完整落在对应色块内
    auto drawFittedText = [&](const QRectF &box, const QString &text, const QColor &color,
                              bool bold, const QColor &backdrop = QColor()) {
        if (text.isEmpty() || box.width() < 10 || box.height() < 8) return;
        double availW = box.width() - 6.0;
        double availH = box.height() - 4.0;

        // 切成不可拆分的 token：连续数字(含连字符)为一个整体，其余每字一个
        QStringList tokens;
        QString num;
        auto flushNum = [&]() { if (!num.isEmpty()) { tokens.append(num); num.clear(); } };
        for (QChar ch : text)
        {
            if (ch.isDigit() || ch == '-') num += ch;
            else { flushNum(); tokens.append(QString(ch)); }
        }
        flushNum();

        int bestPt = 0;
        QStringList bestRows;
        // 字号从 8 向下：按 token 贪心折行，绝不拆断数字区间；行数与高度都装得下即采用
        for (int pt = 8; pt >= 4 && bestPt == 0; --pt)
        {
            QFont f("Microsoft YaHei", pt);
            if (bold) f.setBold(true);
            QFontMetrics fm(f);
            QStringList rows;
            QString cur;
            for (const QString &tk : tokens)
            {
                QString next = cur + tk;
                if (!cur.isEmpty() && fm.horizontalAdvance(next) > availW)
                {
                    rows.append(cur);
                    cur = tk;
                }
                else
                    cur = next;
            }
            if (!cur.isEmpty()) rows.append(cur);
            bool tokenFits = true;
            for (const QString &row : rows)
                if (fm.horizontalAdvance(row) > availW + 2) { tokenFits = false; break; }
            if (tokenFits && rows.size() <= 5 && fm.height() * rows.size() <= availH + 2)
            {
                bestPt = pt;
                bestRows = rows;
            }
        }
        if (bestPt == 0)
        {
            bestPt = 4;
            bestRows = QStringList() << text;
        }

        QFont f("Microsoft YaHei", bestPt);
        if (bold) f.setBold(true);
        QFontMetrics fm(f);
        p.setFont(f);
        p.setPen(color);
        double lh = fm.height();
        double totalH = lh * bestRows.size();
        double maxW = 0;
        for (const QString &row : bestRows)
            maxW = std::max(maxW, (double)fm.horizontalAdvance(row));
        // 带内部格线的色块，先垫一块同色底衬盖住穿过文字的线条
        if (backdrop.isValid())
        {
            QRectF pad(box.center().x() - maxW / 2.0 - 3,
                       box.center().y() - totalH / 2.0 - 1, maxW + 6, totalH + 2);
            p.setPen(Qt::NoPen);
            p.setBrush(backdrop);
            p.drawRoundedRect(pad, 2, 2);
            p.setPen(color);
        }
        double y = box.center().y() - totalH / 2.0 + fm.ascent();
        for (const QString &row : bestRows)
        {
            p.drawText(QPointF(box.center().x() - fm.horizontalAdvance(row) / 2.0, y), row);
            y += lh;
        }
    };

    for (int i = 0; i < N; ++i)
    {
        const Node &n = m_graph->getNodes()[i];
        RegionBox rb = regionBox(n.id);
        double hw = rb.hw * winRatio, hh = rb.hh * winRatio;
        QPointF pt = m_nodeScreenPos[i];
        QRectF box(pt.x() - hw, pt.y() - hh, 2 * hw, 2 * hh);
        // 圆形色块用内接矩形，避免文字贴到弧边
        if (rb.shape == ShapeKind::Ellipse)
            box.adjust(box.width() * 0.10, box.height() * 0.10, -box.width() * 0.10, -box.height() * 0.10);

        bool filterHit = matchesCategoryFilter(m_filterCategory, n);
        bool isSelected = (m_selectedNode == n.id);
        bool onPath = false;
        for (size_t j = 0; j < m_highlightPath.size(); ++j)
            if (m_highlightPath[j] == n.id) { onPath = true; break; }

        p.setOpacity(filterHit ? 1.0 : (m_filterCategory.isEmpty() ? 1.0 : 0.22));
        QColor textColor = isSelected ? QColor(170, 75, 0)
                         : onPath ? QColor(12, 90, 190)
                         : QColor(38, 52, 78);
        bool lined = (rb.shape == ShapeKind::Dorm || rb.shape == ShapeKind::TeachingRow ||
                      rb.shape == ShapeKind::FieldGroup);
        QColor backdrop = lined ? (onPath ? QColor(226, 240, 255) : rb.fill) : QColor();
        drawFittedText(box, QString::fromStdString(n.name), textColor, isSelected || onPath, backdrop);
    }

    p.setOpacity(1.0);

    p.setTransform(QTransform());
    p.setClipRect(rect());

    QFont legendFont("Microsoft YaHei", 8);
    p.setFont(legendFont);

    int boxW = 148;
    int boxH = m_legendCollapsed ? 24 : 196;
    int lx = 8;
    int ly = 8;

    m_legendCategoryRects.clear();

    p.setPen(QPen(QColor(200, 205, 213), 1));
    p.setBrush(QColor(255, 255, 255, 235));
    p.drawRoundedRect(lx, ly, boxW, boxH, 7, 7);

    m_legendTitleRect = QRect(lx, ly, boxW, 20);

    p.setPen(QColor(26, 58, 110));
    p.setFont(QFont("Microsoft YaHei", 8, QFont::Bold));
    QString titleText = m_legendCollapsed ? QString::fromUtf8("▶ 图例") : QString::fromUtf8("▼ 图例");
    p.drawText(lx + 8, ly + 13, titleText);

    if (m_legendCollapsed)
    {
        if (!m_filterCategory.isEmpty())
        {
            QFont tagFont("Microsoft YaHei", 9);
            p.setFont(tagFont);
            QString text = QString::fromUtf8("仅显示: %1 (点图例取消)").arg(m_filterCategory);
            QFontMetrics fm(tagFont);
            int tw = fm.horizontalAdvance(text) + 20;
            int th = fm.height() + 8;
            int bx = width() - tw - 14;
            int by = height() - th - 14;
            p.setPen(QPen(QColor(20, 120, 220), 1));
            p.setBrush(QColor(235, 244, 255, 240));
            p.drawRoundedRect(bx, by, tw, th, 6, 6);
            p.setPen(QColor(20, 120, 220));
            p.drawText(bx + 10, by + th - 6, text);
        }
        return;
    }

    p.setFont(legendFont);
    int lineStart = 25;
    int lineStep = 11;
    auto legendLine = [&](int row, QPen pen, const QString &txt) {
        int y = ly + lineStart + row * lineStep;
        p.setPen(pen);
        p.drawLine(lx + 8, y, lx + 36, y);
        p.setPen(QColor(30, 30, 30));
        p.drawText(lx + 42, y + 3, txt);
    };
    legendLine(0, QPen(QColor(120, 170, 120), 2),           QString::fromUtf8("通畅"));
    legendLine(1, QPen(QColor(240, 160, 40), 2),            QString::fromUtf8("拥堵 ×1.2"));
    legendLine(2, QPen(QColor(230, 80, 30), 2.4),           QString::fromUtf8("拥堵 ×2.0"));
    legendLine(3, QPen(QColor(180, 20, 20), 2.8),           QString::fromUtf8("拥堵 ×3.0"));
    legendLine(4, QPen(QColor(180, 180, 180), 1.5, Qt::DashLine), QString::fromUtf8("不可骑行"));
    legendLine(5, QPen(QColor(20, 120, 220), 3, Qt::SolidLine, Qt::RoundCap), QString::fromUtf8("导航路径"));

    auto dot = [&](int x, int y, QColor c, const QString &txt) {
        QColor soft(int(c.red() * 0.32 + 255 * 0.68),
                    int(c.green() * 0.32 + 255 * 0.68),
                    int(c.blue() * 0.32 + 255 * 0.68));
        p.setBrush(soft);
        p.setPen(QPen(c, 1.1));
        p.drawRoundedRect(lx + x - 1, ly + y - 1, 10, 9, 2, 2);
        p.setPen(QColor(30, 30, 30));
        p.setFont(legendFont);
        p.drawText(lx + x + 11, ly + y + 7, txt);
    };

    int cy = 99;    // 相对 ly 的偏移（dot 内部会再加 ly）
    int rowH = 14;
    int col2 = 78;

    auto clickableDot = [&](int x, int y, QColor c, const QString &txt) {
        dot(x, y, c, txt);
        QRect r(lx + x - 2, ly + y - 3, 52, 15);
        m_legendCategoryRects.append(qMakePair(txt, r));
        bool active = (m_filterCategory == txt);
        p.setPen(QPen(active ? QColor(20, 120, 220) : QColor(200, 205, 213), active ? 2 : 1));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 3, 3);
    };

    clickableDot(10, cy,       QColor(220, 50, 50),    QString::fromUtf8("校门"));
    clickableDot(col2, cy,      QColor(60, 120, 220),   QString::fromUtf8("教学楼"));
    cy += rowH;
    clickableDot(10, cy,       QColor(230, 140, 30),   QString::fromUtf8("食堂"));
    clickableDot(col2, cy,      QColor(100, 180, 80),   QString::fromUtf8("宿舍"));
    cy += rowH;
    clickableDot(10, cy,       QColor(220, 200, 40),   QString::fromUtf8("体育"));
    clickableDot(col2, cy,      QColor(230, 120, 170),  QString::fromUtf8("医疗"));
    cy += rowH;
    clickableDot(10, cy,       QColor(120, 60, 190),   QString::fromUtf8("实验"));
    clickableDot(col2, cy,      QColor(120, 170, 220),  QString::fromUtf8("图书"));
    cy += rowH;
    clickableDot(10, cy,       QColor(230, 130, 160),  QString::fromUtf8("活动"));
    clickableDot(col2, cy,      QColor(190, 80, 210),   QString::fromUtf8("礼堂"));
    cy += rowH;
    clickableDot(10, cy,       QColor(80, 190, 130),   QString::fromUtf8("景点"));
    clickableDot(col2, cy,      QColor(200, 160, 100),  QString::fromUtf8("广场"));

    if (!m_filterCategory.isEmpty())
    {
        QFont tagFont("Microsoft YaHei", 9);
        p.setFont(tagFont);
        QString text = QString::fromUtf8("仅显示: %1 (点图例取消)").arg(m_filterCategory);
        QFontMetrics fm(tagFont);
        int tw = fm.horizontalAdvance(text) + 20;
        int th = fm.height() + 8;
        int bx = width() - tw - 14;
        int by = height() - th - 14;
        p.setPen(QPen(QColor(20, 120, 220), 1));
        p.setBrush(QColor(235, 244, 255, 240));
        p.drawRoundedRect(bx, by, tw, th, 6, 6);
        p.setPen(QColor(20, 120, 220));
        p.drawText(bx + 10, by + th - 6, text);
    }
}
