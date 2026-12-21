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

/**
 * 绑定图模型指针（输入：g 为外部 Graph 地址；输出：无）。
 * 调用 computeLayout() 重算全部顶点的屏幕坐标并触发重绘；不拥有该指针所有权。
 */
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

/**
 * 设置导航高亮路径（输入：path 为途经地点编号序列；输出：无）。
 * 地图绘制时将该路径的色块与连线置顶高亮，并调用 update() 刷新；
 * 供 G2 多策略导航、G3 游览规划与 G4 在线重算共用。
 */
void MapWindow::setHighlightPath(const std::vector<std::string> &path)
{
    m_highlightPath = path;
    update();
}

/**
 * 清除当前导航高亮路径并刷新画面（输入/输出：无）。
 */
void MapWindow::clearHighlight()
{
    m_highlightPath.clear();
    update();
}

/**
 * 返回当前高亮路径的编号序列（输入：无；输出：path 副本）。
 * 供 G4 在线重算读取当前起终点并生成新路线；时间复杂度 O(路径长度)。
 */
std::vector<std::string> MapWindow::currentPath() const
{
    return m_highlightPath;
}

/**
 * 清除点选状态并清空悬停提示，同时触发重绘（输入/输出：无）。
 */
void MapWindow::clearSelectedNode()
{
/**
 * 选中态渲染：对已点选地点绘制橙色光晕与橙色区域描边，便于与导航路径态区分。
 * 输入/输出：无；时间复杂度 O(1)。
 */
    if (!m_selectedNode.empty())
    {
        m_selectedNode.clear();
        update();
    }
}

/**
 * 设置图例分类筛选（输入：cat 类别名，空串表示显示全部；输出：无）。
 * 非命中地点与道路以低透明度淡化显示，触发重绘。
 */
void MapWindow::setFilterCategory(const QString &cat)
{
    m_filterCategory = cat;
    update();
}

/**
 * 复位视图缩放与平移到初始状态（输入/输出：无）；m_zoom=1、m_panX=m_panY=0。
 */
void MapWindow::resetView()
{
    m_zoom = 1.0;
    m_panX = 0.0;
    m_panY = 0.0;
    update();
}

/**
 * 以当前视图中心为基准放大地图（输入/输出：无）；缩放系数限幅于安全区间，防止坐标溢出。
 */
void MapWindow::zoomIn()
{
    m_zoom = std::min(4.0, m_zoom * 1.25);
    update();
}

/**
 * 以当前视图中心为基准缩小地图（输入/输出：无）；与 zoomIn 共用限幅与中心保持逻辑。
 */
void MapWindow::zoomOut()
{
    m_zoom = std::max(0.5, m_zoom / 1.25);
    update();
}

/**
 * 窗口尺寸变化事件（输入：QResizeEvent；输出：无）。
 * 先调用基类处理，再重算坐标布局并重绘，保证地点色块随窗口自适应缩放。
 */
void MapWindow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    computeLayout();
}

/**
 * 滚轮缩放事件（输入：QWheelEvent 含滚动角度与光标位置；输出：无）。
 * 以光标为锚点做缩放，保持缩放前后光标下的地图逻辑点不漂移，随后重算布局。
 */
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

/**
 * 屏幕点命中测试（输入：screenPt 窗口像素坐标；输出：命中顶点在 nodes 中的下标，未命中 -1）。
 * 算法：用当前缩放平移变换的逆矩阵把屏幕点映回逻辑坐标，按固定屏幕半径 11px 检索最近顶点；
 * 逆变换保证缩放/平移后点击精度不变；时间复杂度 O(V)，空间 O(1)。
 */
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

/**
 * 鼠标按下事件（输入：QMouseEvent；输出：无）。
 * 先判断是否点在图例标题（折叠切换）或图例分类项（筛选切换），否则记录拖拽起点；
 * 区分点击与拖拽靠 m_pressPos 与释放位置的距离阈值。
 */
void MapWindow::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) return;

    m_pressed = true;
    m_pressPos = event->pos();
    m_dragging = false;
    m_pressOnLegendTitle = false;

/**
 * 图例标题命中：切换 m_legendCollapsed 折叠状态并立即重绘；优先级高于地图平移。
 */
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

/**
 * 鼠标移动事件（输入：QMouseEvent；输出：无）。
 * 按住左键拖拽时更新 m_panX/m_panY 实现地图平移；未拖拽时做地点命中并发 nodeHovered 信号，
 * 生成"编号/名称/类别/简介"悬停提示。
 */
void MapWindow::mouseMoveEvent(QMouseEvent *event)
{
    QPointF pos = event->pos();

/**
 * 拖拽判定：位移超过 5px 才进入平移模式，防止轻微手抖把点击误判为拖动。
 */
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

/**
 * 未拖拽时执行地点命中测试，更新悬停提示并发 nodeHovered 信号；O(V)。
 */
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

/**
 * 鼠标释放事件（输入：QMouseEvent；输出：无）。
 * 若位移小于拖动阈值则视为点击：命中地点发 nodeClicked 信号并更新选中态；
 * 命中图例分类则切换筛选；否则清除选中态。
 */
void MapWindow::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) return;

    QPoint curPt = event->pos();

/**
 * 鼠标释放判定：区分图例标题切换、图例分类筛选、地点点选与空白取消四种情况。
 */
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

/**
 * 鼠标离开窗口事件（输入：QEvent；输出：无）；清除悬停提示与高亮状态并重绘。
 */
void MapWindow::leaveEvent(QEvent *event)
{
    QWidget::leaveEvent(event);
    QToolTip::hideText();
    m_hoveredNodeTip.clear();
}

/**
 * 重算所有顶点从逻辑坐标到窗口像素坐标的映射并缓存到 m_nodeScreenPos。
 * 输入：无；输出：无；同时按可绘制区域计算自适应留白。
 * 算法：先求节点坐标包围盒，再按窗口尺寸统一比例缩放居中；时间复杂度 O(V)，空间 O(V)。
 */
void MapWindow::computeLayout()
{
/**
 * 布局前置检查：图未载入或为空时直接返回，避免除零与越界访问。
 */
    if (!m_graph || m_graph->nodeCount() == 0)
    {
        m_nodeScreenPos.clear();
        return;
    }

    int W = width();
    int H = height();
/**
 * 有效绘图区保护：窗口过小（小于 20px）时跳过布局计算，防止缩放系数异常。
 */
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
/**
 * 包围盒下界保护：所有节点重合时把跨度钳制为 1，保证比例缩放不出现除零。
 */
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

/**
 * 单个逻辑坐标到屏幕坐标的变换（输入：x/y 为 campus.json 平面坐标；输出：QPointF 像素坐标）。
 * 变换式：screen = (logical - 包围盒中心) × 缩放 × m_zoom + 窗口中心 + 平移量；O(1)。
 */
QPointF MapWindow::nodeToScreen(int x, int y) const
{
/**
 * 坐标变换入口：先确认缓存与图规模一致，再把节点逻辑坐标逐一映射到屏幕坐标。
 */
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

/**
 * 图例分类筛选用的类别配色（输入：cat 类别字符串；输出：对应 QColor）。
 * 按关键词匹配校门/食堂/教学/宿舍/体育等类别，用于交互反馈。
 */
static QColor categoryColor(const QString &cat)
{
/**
 * 类别配色映射：按中文关键词匹配 13 类地点，返回高饱和色供图例交互高亮使用。
 * 按顺序短路匹配，时间复杂度 O(规则数)；该配色仅用于筛选反馈，与浅色地块色系分离。
 */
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

// 区域块配色按真实校园图归纳：绿=植被广场、蓝=教学场馆、黄=运动场地、
// 粉=食堂景观湖、白=校门公寓、红=地标；描边色比填充色深一档以保持边界清晰。
// 地块形状与配色：严格参照真实校园地图的四色系与几何形状
//   绿=植被/广场  蓝=教学/图书/场馆  黄=活动场地/球场  粉=食堂/景观湖  白=校门/公寓  红=地标
enum class ShapeKind { Rect, Ellipse, Gate, Hospital, Dorm, FieldGroup, TeachingRow };

/**
 * 单个地点的区域块描述：形状枚举、填充色、描边色与基准半宽/半高。
 * 基准尺寸对应 730×700 参考窗口，绘制时乘 winRatio 自适应当前窗口。
 */
struct RegionBox {
    double hw = 16, hh = 14;          // 半宽/半高（基准窗口 730x700，像素）
    ShapeKind shape = ShapeKind::Rect;
    QColor fill = QColor(234, 238, 242);
    QColor stroke = QColor(180, 188, 196);
    int cells = 0;                    // 公寓区横向格数 / 球场条数
};

/**
 * 按地点编号返回贴合参考校园图片的区域块形状与尺寸。
 * 输入：id 地点编号；输出：RegionBox（圆形/矩形/校门横牌/红十字/球场群/公寓分格/工科楼连排等）。
 * 算法：静态哈希表 O(1) 查询，未列出的地点回退默认矩形；空间 O(V)。
 */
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
        {"30", {18, 28, ShapeKind::Dorm,       C_DRM_F, C_DRM_S, 3}},
        {"31", {18, 34, ShapeKind::Dorm,       C_DRM_F, C_DRM_S, 6}},
        {"32", {18, 22, ShapeKind::Dorm,       C_DRM_F, C_DRM_S, 2}},
        {"33", {18, 22, ShapeKind::Dorm,       C_DRM_F, C_DRM_S, 2}},
        {"34", {18, 36, ShapeKind::Dorm,       C_DRM_F, C_DRM_S, 6}}
    };
    QString q = QString::fromStdString(id);
    if (table.contains(q)) return table.value(q);
    return {16, 14, ShapeKind::Rect, QColor(234, 238, 242), QColor(180, 188, 196), 0};
}

/**
 * 按地点类别给地图色块着色，使建筑点颜色与图例颜色一致。
 * 输入：id 地点编号（决定形状与尺寸）、cat 类别字符串（决定配色）；
 * 输出：RegionBox（形状尺寸沿用 regionBox，fill/stroke 改为图例同款）。
 * 配色与图例色块画法完全相同：填充 = 图例色×0.32 + 白×0.68（浅色版），描边 = 图例原色，
 * 这样图例里看到的色块与地图上建筑点一一对应，同时浅色填充保证深色文字可读。
 * 时间复杂度 O(1)；空间复杂度 O(1)。
 */
static RegionBox themedRegionBox(const std::string &id, const QString &cat)
{
    RegionBox rb = regionBox(id);
    QColor c = categoryColor(cat);
    rb.fill = QColor(int(c.red()   * 0.32 + 255 * 0.68),
                     int(c.green() * 0.32 + 255 * 0.68),
                     int(c.blue()  * 0.32 + 255 * 0.68));
    rb.stroke = c;
    return rb;
}

// ShapeKind 枚举覆盖 8 类几何形态，使每个地点色块尽量贴近参考图片中的实际轮廓；
// 内部格线（公寓楼层、工科楼连排、球场群）在文字绘制时由同色底衬遮盖。
// 按地块形状绘制：圆形/横条/竖条/校门牌/红十字/球场群/公寓格/工科楼排
/**
 * 按 RegionBox 的形状枚举在矩形 r 内绘制地点区域块。
 * 输入：p 画家、r 屏幕矩形、rb 形状与配色、lw 描边宽度；输出：无。
 * 对 Dorm/TeachingRow/FieldGroup 等形状额外绘制内部分格线，对 Hospital 绘制医疗标识。
 * 时间复杂度 O(1)；空间 O(1)。
 */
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

/**
 * 判断地点是否位于标签/文字密集区（输入：id；输出：bool）。
 * 保留为历史布局参考，当前名称直接写入色块，已不参与绘制。
 */
[[maybe_unused]] static bool isDenseNode(const std::string &id)
{
    static const QSet<QString> dense = {
        "9", "11", "12", "13", "14", "15", "17", "18",
        "21", "22", "24", "25", "26", "30"
    };
    return dense.contains(QString::fromStdString(id));
}

/**
 * 判断地点是否命中图例分类筛选（输入：filter 类别关键字，n 地点；输出：bool）。
 * filter 为空时全部命中；否则检查 n.category 是否包含 filter 关键词；O(|category|)。
 */
static bool matchesCategoryFilter(const QString &filter, const Node &n)
{
/**
 * 图例筛选谓词：filter 为空表示全显示；否则把图例类别名映射到 campus.json 的 category 关键词。
 * 例如「教学楼」对应 category 含「教学」，「景点」覆盖景点/地标/绿地，「办公」对应行政楼；O(|category|)。
 */
    if (filter.isEmpty()) return true;
    QString cat = QString::fromStdString(n.category);
    if (filter == "校门" && cat.contains("门")) return true;
    if (filter == "教学楼" && cat.contains("教学")) return true;
    if (filter == "办公" && cat.contains("办公")) return true;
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

/**
 * G1 地图主绘制入口（输入：QPaintEvent 忽略；输出：无，直接写入窗口绘图设备）。
 * 分层绘制顺序：浅绿校园底 -> 道路（灰/拥堵着色/封路红虚线加叉）-> 浅色地点区域块 ->
 * 蓝色高亮导航路径置顶 -> 名称自适应写入色块 -> 左上角图例与分类筛选提示。
 * 算法：道路与顶点各遍历一次，名称按色块可用宽高自适应字号与折行；
 * 时间复杂度 O(V + E + 文字排版)，空间复杂度 O(V)。
 */
void MapWindow::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    p.fillRect(rect(), QColor(238, 242, 246));

/**
 * paintEvent 前置检查：图未绑定时仅清空背景，避免访问空指针。
 */
    if (!m_graph)
    {
        p.setPen(QColor(180, 50, 50));
        p.setFont(QFont("Microsoft YaHei", 14));
        p.drawText(rect(), Qt::AlignCenter, "尚未载入地图数据");
        return;
    }

/**
 * 缓存一致性检查：顶点数量变化时先重算布局，保证绘制循环不越界。
 */
    if (m_nodeScreenPos.size() != m_graph->nodeCount())
        computeLayout();

    QTransform t;
    t.translate(width() / 2.0 + m_panX, height() / 2.0 + m_panY);
    t.scale(m_zoom, m_zoom);
    t.translate(-width() / 2.0, -height() / 2.0);
    p.setTransform(t);

    int N = m_graph->nodeCount();

// 底层背景：浅绿圆角矩形表示校园范围，为道路与地块提供柔和对比。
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

// 道路层按状态分色：可骑行灰实线、禁骑灰虚线、拥堵橙/红实线、封路红虚线加叉；
// 分类筛选时非命中道路以 0.22 透明度淡化。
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

        // 封路：红色虚线 + 中点红叉，直观提示不可通行
        if (m_graph->isEdgeBlocked(e.u, e.v))
        {
            p.setOpacity(1.0);
            p.setPen(QPen(QColor(200, 40, 40), 3.0, Qt::DashLine));
            p.drawLine(pu, pv);
            QPointF mid = (pu + pv) / 2.0;
            p.setPen(QPen(QColor(200, 30, 30), 2.2));
            p.drawLine(mid + QPointF(-4.5, -4.5), mid + QPointF(4.5, 4.5));
            p.drawLine(mid + QPointF(-4.5, 4.5), mid + QPointF(4.5, -4.5));
            continue;
        }

        double cf = m_graph->getEdgeCongestionFactor(e.u, e.v);
        if (cf > 3.0)       p.setPen(QPen(QColor(180, 20, 20), 3.4, Qt::SolidLine));
        else if (cf > 2.0)  p.setPen(QPen(QColor(230, 80, 30), 3.0, Qt::SolidLine));
        else if (cf > 1.2)  p.setPen(QPen(QColor(240, 160, 40), 2.6, Qt::SolidLine));
        else if (e.bike_allowed) p.setPen(QPen(QColor(196, 204, 210), 3.0, Qt::SolidLine));
        else                p.setPen(QPen(QColor(178, 184, 190), 2.4, Qt::DashLine));
        p.drawLine(pu, pv);
    }

// 地点层按 regionBox(id) 与 winRatio 绘制每个地点的浅色区域块，
// 选中态橙色描边、路径经过态浅蓝填充加蓝描边。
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

        // 地图色块按地点类别取图例同款配色，保证地图与图例颜色一致
        RegionBox rb = themedRegionBox(n.id, cat);
        double hw = rb.hw * winRatio;
        double hh = rb.hh * winRatio;
        QRectF r(pt.x() - hw, pt.y() - hh, 2 * hw, 2 * hh);

/**
 * 高亮路径地块：路径经过的地点改用浅蓝填充与蓝色描边，与默认四色系区分。
 */
        if (onPath)
        {
            rb.fill = QColor(226, 240, 255);
            rb.stroke = QColor(20, 120, 220);
        }
/**
 * 选中地块：用橙色描边强调当前点选地点，优先级高于路径蓝描边。
 */
        if (isSelected)
            rb.stroke = QColor(255, 140, 0);
        drawRegionShape(p, r, rb, isSelected ? 2.4 : (onPath ? 2.0 : 1.3));
    }

// 路径层单独后置绘制，避免被地块色块遮挡，保证导航结果在地图上始终醒目。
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

// 文字排版策略：摒弃旧版白底浮动标签，地名直接居中印在对应浅色区域内；
// 选中时橙字、在路径上时蓝字加粗，保持高亮状态可辨且不产生额外视觉杂乱。
    // 名称直接写进色块（像参考图片一样，色块即标签），不另加白底方块与编号
    // 自适应字号与折行，让文字完整落在对应色块内
/**
 * 名称自适应排版 lambda：把地点名称完整写入自身色块，取代旧版白底浮动标签。
 * 输入：box 色块矩形、text 名称、color 字色、bold 是否加粗、backdrop 格线底衬色；输出：无。
 * 算法：字号 8→4 逐档尝试，按词/数字区间贪心折行（连续数字含 "-" 不拆断，保证 10-15 等完整），
 * 取首个宽高均满足的方案；带内部格线的色块先垫同色底衬再绘制文字，避免格线穿字。
 */
    auto drawFittedText = [&](const QRectF &box, const QString &text, const QColor &color,
                              bool bold, const QColor &backdrop = QColor()) {
        if (text.isEmpty() || box.width() < 10 || box.height() < 8) return;
        double availW = box.width() - 6.0;
        double availH = box.height() - 4.0;

// 分词规则：把 "10-15"、"1-9"、"16-17" 这类数字区间视作原子 token，
// 防止折行把区间劈断造成误读（如 "10-1 / 5号公寓区"）。
/**
 * 分词阶段：将连续数字（含连字符）作为原子 token，其余汉字逐字切分；
 * 保证 "10-15号公寓区" 折行时不把 "10-15" 拆断。时间复杂度 O(|text|)。
 */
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
/**
 * 折行可行性判定：按当前字号把 token 逐行装入可用宽度，统计所需行数。
 * 若行数或总高度超出色块内接矩形，则降低字号重试（8→4）；O(|tokens|)。
 */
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
// 底衬处理：公寓分格、工科楼连排与球场群内部有横线，先用同色圆角矩形覆盖文字区，
// 再恢复文字画笔绘制，避免格线穿过笔画影响可读性。
/**
 * 格线遮盖：对公寓分格、工科楼连排、球场群先画同色圆角底衬，再恢复文字画笔；
 * 注意底衬设置 NoPen 后必须重设 QPen(color)，否则文字会被底衬同色画笔吞掉。
 */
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
        // 文字底衬与色块保持同一配色，避免格线遮盖色与色块不一致
        RegionBox rb = themedRegionBox(n.id, QString::fromStdString(n.category));
        double hw = rb.hw * winRatio, hh = rb.hh * winRatio;
        QPointF pt = m_nodeScreenPos[i];
        QRectF box(pt.x() - hw, pt.y() - hh, 2 * hw, 2 * hh);
// 圆形区域（体育馆、新图书馆、创造太阳等）按内接矩形收紧可用文字宽度，
// 让多行文字均匀落在圆内而不贴弧边。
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

/**
 * 左上角图例尺寸：148×210（折叠时仅 24 高），在完整显示全部 13 项内容的前提下尽量紧凑，
 * 减少对左上角体育馆、校医院与西北门区域的遮挡；字号 8，分类两列排布。
 */
    int boxW = 148;
    int boxH = m_legendCollapsed ? 24 : 210;
    int lx = 8;
    int ly = 8;

    m_legendCategoryRects.clear();

    p.setPen(QPen(QColor(200, 205, 213), 1));
    p.setBrush(QColor(255, 255, 255, 235));
    p.drawRoundedRect(lx, ly, boxW, boxH, 7, 7);

    m_legendTitleRect = QRect(lx, ly, boxW, 20);

    p.setPen(QColor(26, 58, 110));
    p.setFont(QFont("Microsoft YaHei", 8, QFont::Bold));
// 左上角图例：标题可点击折叠，下方 6 条线型说明与 13 个可点击分类色块；
// 分类项边框高亮表示当前仅显示该类别，再次点击取消筛选。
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
// 办公：行政楼（灰紫，与 categoryColor("办公") 同色），补上图例缺失的第 13 类。
    cy += rowH;
    clickableDot(10, cy,       QColor(160, 160, 200),  QString::fromUtf8("办公"));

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
