#include "mainwindow.h"
#include "DataLoader.h"
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QPointF>
#include <QToolTip>
#include <QPen>
#include <QBrush>
#include <QFont>
#include <QString>
#include <QMessageBox>
#include <QDir>
#include <QFile>
#include <QCoreApplication>
#include <QFontMetrics>
#include <QRect>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(tr("校园导航系统"));
    resize(1280, 780);

    QStringList candidates;
    candidates << QCoreApplication::applicationDirPath() + "/data/campus.json";
    candidates << QDir::currentPath() + "/data/campus.json";
    candidates << QDir::currentPath() + "/../data/campus.json";
    candidates << QDir::currentPath() + "/../../data/campus.json";
    candidates << "qrc:/data/campus.json";

    bool ok = false;
    for (const QString &p : candidates)
    {
        QFile f(p);
        if (f.open(QIODevice::ReadOnly))
        {
            f.close();
            ok = DataLoader::loadFromJson(p.toStdString(), m_graph);
            if (ok) break;
        }
    }

    if (!ok)
    {
        QString msg = tr("无法加载地图数据文件");
        QMessageBox::critical(this, tr("错误"), msg);
        return;
    }

    m_startId = "E1";
    m_endId = "E3";

    QWidget::setMouseTracking(true);

    recomputePath();
}

MainWindow::~MainWindow() {}

void MainWindow::recomputePath()
{
    m_path.clear();
    m_totalDist = -1;
    m_totalTime = -1;

    if (m_startId.empty() || m_endId.empty())
    {
        update();
        return;
    }

    m_totalDist = m_graph.dijkstra(m_startId, m_endId, WeightType::Distance, m_path);

    std::vector<std::string> dummy;
    m_totalTime = m_graph.dijkstra(m_startId, m_endId, WeightType::Time, dummy);

    update();
}

QPoint MainWindow::toScreen(int x, int y) const
{
    return QPoint(static_cast<int>(x * m_scale + m_offset.x()),
                  static_cast<int>(y * m_scale + m_offset.y()));
}

const Node *MainWindow::nodeAt(const QPoint &screenPos) const
{
    int hitR = qMax(6, static_cast<int>(12 * m_scale));
    for (const Node &n : m_graph.getNodes())
    {
        if (n.category.find("路口") != std::string::npos) continue;
        QPoint p = toScreen(n.x, n.y);
        if ((p - screenPos).manhattanLength() <= hitR)
            return &n;
    }
    return nullptr;
}

QColor MainWindow::colorForCategory(const std::string &cat) const
{
    if (cat == "校门")     return QColor(220, 60, 60);
    if (cat == "教学")     return QColor(70, 130, 200);
    if (cat == "宿舍区")   return QColor(230, 140, 50);
    if (cat == "公寓")     return QColor(230, 170, 60);
    if (cat == "体育")     return QColor(80, 180, 90);
    if (cat == "体育场馆") return QColor(60, 160, 70);
    if (cat == "食堂")     return QColor(220, 180, 50);
    if (cat == "图书")     return QColor(50, 110, 170);
    if (cat == "医疗")     return QColor(220, 130, 150);
    if (cat == "地标")     return QColor(160, 90, 200);
    if (cat == "景点")     return QColor(100, 190, 150);
    if (cat == "广场")     return QColor(180, 160, 60);
    if (cat == "活动")     return QColor(200, 120, 180);
    if (cat == "办公")     return QColor(120, 140, 170);
    if (cat == "礼堂")     return QColor(140, 100, 160);
    if (cat == "绿地")     return QColor(140, 200, 120);
    return QColor(160, 160, 160);
}

QString MainWindow::labelForCategory(const std::string &cat) const
{
    if (cat == "校门") return tr("校门");
    if (cat == "教学")                   return tr("教学建筑");
    if (cat == "宿舍区" || cat == "公寓") return tr("宿舍公寓");
    if (cat == "体育" || cat == "体育场馆") return tr("体育场馆");
    if (cat == "食堂" || cat == "广场" || cat == "活动") return tr("生活服务");
    if (cat == "地标" || cat == "景点" || cat == "绿地") return tr("地标景点");
    return tr("其他");
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    update();
}

void MainWindow::wheelEvent(QWheelEvent *event)
{
    const double factor = event->angleDelta().y() > 0 ? 1.15 : 1.0 / 1.15;
    QPointF center = event->position();
    m_offset = center - (center - m_offset) * factor;
    m_scale *= factor;
    m_scale = qBound(0.3, m_scale, 8.0);
    update();
}

void MainWindow::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
    {
        const Node *n = nodeAt(event->pos());
        if (n)
        {
            m_startId = n->id;
            recomputePath();
        }
        else
        {
            m_dragging = true;
            m_lastMouse = event->position();
        }
    }
    else if (event->button() == Qt::RightButton)
    {
        const Node *n = nodeAt(event->pos());
        if (n)
        {
            m_endId = n->id;
            recomputePath();
        }
    }
}

void MainWindow::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragging)
    {
        m_offset += event->position() - m_lastMouse;
        m_lastMouse = event->position();
        update();
    }
    else
    {
        const Node *n = nodeAt(event->pos());
        if (n)
        {
            QString tip = QString::fromStdString(n->name);
            if (!n->intro.empty())
                tip += "\n" + QString::fromStdString(n->intro);
            QToolTip::showText(event->globalPosition().toPoint(), tip, this);
        }
    }
}

void MainWindow::mouseReleaseEvent(QMouseEvent *event)
{
    QMainWindow::mouseReleaseEvent(event);
    m_dragging = false;
}

void MainWindow::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    painter.fillRect(rect(), QColor(248, 246, 240));

    const auto &nodes = m_graph.getNodes();
    if (nodes.empty()) return;

    if (m_scale == 1.0)
    {
        int minX = nodes[0].x, maxX = nodes[0].x;
        int minY = nodes[0].y, maxY = nodes[0].y;
        for (const Node &n : nodes)
        {
            minX = qMin(minX, n.x); maxX = qMax(maxX, n.x);
            minY = qMin(minY, n.y); maxY = qMax(maxY, n.y);
        }
        int mapW = qMax(1, maxX - minX);
        int mapH = qMax(1, maxY - minY);
        double s = qMin(static_cast<double>(width()) / mapW,
                        static_cast<double>(height()) / mapH) * 0.92;
        m_scale = s;
        m_offset = QPointF((width() - mapW * s) / 2.0 - minX * s,
                           (height() - mapH * s) / 2.0 - minY * s);
    }

    int rNode = qMax(4, static_cast<int>(8 * m_scale));
    int rBig = qMax(6, static_cast<int>(12 * m_scale));

    // ---- 道路白描边底 ----
    QPen roadWhitePen(QColor(255, 255, 255), qMax(4, static_cast<int>(6 * m_scale)));
    roadWhitePen.setCapStyle(Qt::RoundCap);
    roadWhitePen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(roadWhitePen);
    for (const Edge &e : m_graph.getEdges())
    {
        const Node *u = m_graph.getNode(e.u);
        const Node *v = m_graph.getNode(e.v);
        if (!u || !v) continue;
        painter.drawLine(toScreen(u->x, u->y), toScreen(v->x, v->y));
    }

    // ---- 道路灰色 ----
    QPen roadPen(QColor(180, 180, 185), qMax(2, static_cast<int>(3.5 * m_scale)));
    roadPen.setCapStyle(Qt::RoundCap);
    roadPen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(roadPen);
    for (const Edge &e : m_graph.getEdges())
    {
        const Node *u = m_graph.getNode(e.u);
        const Node *v = m_graph.getNode(e.v);
        if (!u || !v) continue;
        painter.drawLine(toScreen(u->x, u->y), toScreen(v->x, v->y));
    }

    // ---- 红色路径：圆角折线 ----
    if (!m_path.empty())
    {
        QPainterPath path;
        bool first = true;
        for (const std::string &id : m_path)
        {
            const Node *n = m_graph.getNode(id);
            if (!n) continue;
            QPoint p = toScreen(n->x, n->y);
            if (first) { path.moveTo(p); first = false; }
            else path.lineTo(p);
        }
        QPen pathWhitePen(QColor(255, 255, 255), qMax(6, static_cast<int>(10 * m_scale)));
        pathWhitePen.setCapStyle(Qt::RoundCap);
        pathWhitePen.setJoinStyle(Qt::RoundJoin);
        painter.setPen(pathWhitePen);
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(path);

        QPen pathPen(QColor(220, 40, 50), qMax(3, static_cast<int>(5 * m_scale)));
        pathPen.setCapStyle(Qt::RoundCap);
        pathPen.setJoinStyle(Qt::RoundJoin);
        painter.setPen(pathPen);
        painter.drawPath(path);

        // 起点 / 终点标记
        if (!m_path.empty())
        {
            const Node *sn = m_graph.getNode(m_path.front());
            const Node *en = m_graph.getNode(m_path.back());
            if (sn)
            {
                QPoint sp = toScreen(sn->x, sn->y);
                painter.setBrush(QColor(255, 255, 255));
                painter.setPen(QPen(QColor(30, 140, 50), 3));
                painter.drawEllipse(sp, rBig + 2, rBig + 2);
                painter.setPen(QColor(30, 140, 50));
                painter.setFont(QFont("Microsoft YaHei", 10, QFont::Bold));
                painter.drawText(sp.x() - 14, sp.y() - rBig - 6, tr("起"));
            }
            if (en)
            {
                QPoint ep = toScreen(en->x, en->y);
                painter.setBrush(QColor(255, 255, 255));
                painter.setPen(QPen(QColor(200, 40, 50), 3));
                painter.drawEllipse(ep, rBig + 2, rBig + 2);
                painter.setPen(QColor(200, 40, 50));
                painter.drawText(ep.x() - 14, ep.y() - rBig - 6, tr("终"));
            }
        }
    }

    // ---- 绘制地点节点 ----
    painter.setBrush(Qt::NoBrush);
    for (const Node &n : nodes)
    {
        if (n.category.find("路口") != std::string::npos) continue;
        QPoint p = toScreen(n.x, n.y);
        bool isOnPath = false;
        for (const std::string &pid : m_path)
            if (pid == n.id) { isOnPath = true; break; }
        int rr = (n.category == "校门" || isOnPath) ? rBig : rNode;

        painter.setBrush(colorForCategory(n.category));
        painter.setPen(QPen(QColor(255, 255, 255), 2));
        painter.drawEllipse(p, rr, rr);

        if (isOnPath)
        {
            painter.setPen(QPen(QColor(200, 40, 50), 2, Qt::DashLine));
            painter.drawEllipse(p, rr + 4, rr + 4);
        }
    }

    // ---- 路口节点：小灰点 ----
    painter.setBrush(QColor(210, 210, 215));
    painter.setPen(QPen(QColor(160, 160, 165), 1));
    for (const Node &n : nodes)
    {
        if (n.category.find("路口") == std::string::npos) continue;
        QPoint p = toScreen(n.x, n.y);
        int rr = qMax(2, static_cast<int>(3.5 * m_scale));
        painter.drawEllipse(p, rr, rr);
    }

    // ---- 标签 ----
    painter.setFont(QFont("Microsoft YaHei", 9));
    painter.setPen(QColor(40, 40, 40));
    QFontMetrics fm = painter.fontMetrics();
    std::vector<QRect> labelRects;

    for (const Node &n : nodes)
    {
        if (n.category.find("路口") != std::string::npos) continue;
        QPoint p = toScreen(n.x, n.y);
        int rr = (n.category == "校门") ? rBig : rNode;

        QString name = QString::fromStdString(n.name);
        int tw = fm.horizontalAdvance(name);
        int th = fm.height();

        int lx = p.x() + rr + 5;
        int ly = p.y() + th / 2;
        QRect rect(lx, ly - th, tw + 4, th + 2);

        for (const QRect &other : labelRects)
        {
            if (rect.intersects(other))
            {
                rect.moveTop(other.bottom() + 2);
            }
        }
        labelRects.push_back(rect);

        painter.fillRect(rect.adjusted(-1, -1, 1, 1), QColor(248, 246, 240, 200));
        painter.drawText(rect, Qt::AlignLeft | Qt::AlignVCenter, name);
    }

    // ---- 指北针 ----
    int compassSize = 40;
    int compX = width() - compassSize - 20;
    int compY = 20;
    painter.setBrush(QColor(255, 255, 255, 220));
    painter.setPen(QPen(QColor(100, 100, 100), 1));
    painter.drawEllipse(compX + compassSize / 2, compY + compassSize / 2, compassSize, compassSize);

    QPen arrowPen(QColor(220, 60, 60), 2);
    arrowPen.setCapStyle(Qt::RoundCap);
    painter.setPen(arrowPen);
    painter.setBrush(Qt::NoBrush);
    QPoint c(compX + compassSize, compY + compassSize);
    painter.drawLine(c, QPoint(c.x(), c.y() - compassSize + 4));

    painter.setPen(QColor(40, 40, 40));
    painter.setFont(QFont("Microsoft YaHei", 10, QFont::Bold));
    painter.drawText(QRect(compX, compY + compassSize / 2 - 10, compassSize * 2, 20),
                     Qt::AlignCenter, tr("N"));

    // ---- 图例 ----
    std::vector<std::pair<QColor, QString>> legendItems = {
        {QColor(220, 60, 60),  tr("校门")},
        {QColor(70, 130, 200), tr("教学建筑")},
        {QColor(230, 170, 60), tr("宿舍公寓")},
        {QColor(80, 180, 90),  tr("体育场馆")},
        {QColor(200, 120, 180),tr("生活服务")},
        {QColor(160, 90, 200), tr("地标景点")},
    };

    int legendW = 160;
    int legendItemH = 20;
    int legendH = legendItems.size() * legendItemH + 30;
    int legendX = 20;
    int legendY = height() - legendH - 20;

    painter.setBrush(QColor(255, 255, 255, 230));
    painter.setPen(QPen(QColor(200, 200, 200), 1));
    painter.drawRoundedRect(legendX, legendY, legendW, legendH, 6, 6);

    painter.setPen(QColor(40, 40, 40));
    painter.setFont(QFont("Microsoft YaHei", 10, QFont::Bold));
    painter.drawText(QRect(legendX + 10, legendY + 6, legendW - 20, 18),
                     Qt::AlignLeft, tr("图例"));

    painter.setFont(QFont("Microsoft YaHei", 9));
    for (size_t i = 0; i < legendItems.size(); ++i)
    {
        int y = legendY + 26 + static_cast<int>(i) * legendItemH;
        painter.setBrush(legendItems[i].first);
        painter.setPen(QPen(QColor(255, 255, 255), 1));
        painter.drawEllipse(legendX + 12, y + 2, 10, 10);
        painter.setPen(QColor(60, 60, 60));
        painter.drawText(QRect(legendX + 30, y, legendW - 40, legendItemH),
                         Qt::AlignLeft | Qt::AlignVCenter, legendItems[i].second);
    }

    // ---- 底部信息栏 ----
    int infoX = 20;
    int infoH = 60;
    int infoY = 20;
    int infoW = 360;

    painter.setBrush(QColor(255, 255, 255, 230));
    painter.setPen(QPen(QColor(200, 200, 200), 1));
    painter.drawRoundedRect(infoX, infoY, infoW, infoH, 6, 6);

    painter.setPen(QColor(40, 40, 40));
    painter.setFont(QFont("Microsoft YaHei", 10, QFont::Bold));
    painter.drawText(QRect(infoX + 10, infoY + 6, infoW - 20, 20),
                     Qt::AlignLeft, tr("导航信息"));

    painter.setFont(QFont("Microsoft YaHei", 9));
    QString startName, endName;
    const Node *sNode = m_graph.getNode(m_startId);
    const Node *eNode = m_graph.getNode(m_endId);
    if (sNode) startName = QString::fromStdString(sNode->name);
    if (eNode) endName = QString::fromStdString(eNode->name);

    QString text = tr("点击地点开始导航  右键切换终点");
    if (!m_path.empty() && m_totalDist > 0)
    {
        text = QString(tr("起点: %1   终点: %2\n距离: %3 m   步行: %4 分钟"))
                   .arg(startName)
                   .arg(endName)
                   .arg(m_totalDist, 0, 'f', 0)
                   .arg(m_totalTime / 60.0, 0, 'f', 1);
    }
    painter.drawText(QRect(infoX + 10, infoY + 26, infoW - 20, infoH - 30),
                     Qt::AlignLeft, text);
}
