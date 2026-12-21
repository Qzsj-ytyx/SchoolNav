#ifndef MAPWINDOW_H
#define MAPWINDOW_H

#include <QWidget>
#include <QPaintEvent>
#include <QWheelEvent>
#include <QMouseEvent>
#include <QVector>
#include <QString>
#include <QSet>
#include <QPoint>
#include <QRect>
#include <QList>
#include <utility>
#include <string>
#include <vector>
#include "Graph.h"

/**
 * G1 图形化地图视图：基于 QPainter 完全自主绘制校园地图，不依赖第三方地图控件。
 * 绘制内容包括浅色地点区域块、道路连线、拥堵/封路状态、地点名称与导航高亮路径。
 * 交互支持滚轮缩放、拖拽平移、点选地点、悬停提示与图例分类筛选。
 * 坐标系：campus.json 的逻辑坐标经 m_zoom/m_panX/m_panY 变换到窗口像素坐标。
 */
class MapWindow : public QWidget
{
    Q_OBJECT

public:
// 构造函数：初始化缩放/平移参数并启用鼠标追踪以支持悬停提示。
    explicit MapWindow(QWidget *parent = nullptr);

// 绑定 Graph 指针（不拥有所有权），触发布局重算。
    void setGraph(const Graph *g);
// 设置导航高亮路径并刷新画面；空路径等价于清除高亮。
    void setHighlightPath(const std::vector<std::string> &path);
// 清除高亮路径，恢复普通道路与地块配色。
    void clearHighlight();
// 返回当前高亮路径副本，供 G4 在线重算读取起终点。
    std::vector<std::string> currentPath() const;

// 把缩放与平移恢复到初始状态。
    void resetView();
// 放大一档，保持视图中心不变。
    void zoomIn();
// 缩小一档，保持视图中心不变。
    void zoomOut();
// 返回当前缩放倍数。
    double zoomLevel() const { return m_zoom; }

// 设置图例分类筛选条件，空串表示全部显示。
    void setFilterCategory(const QString &cat);
// 返回当前筛选类别。
    QString filterCategory() const { return m_filterCategory; }

// 返回当前点选地点编号，空串表示未选中。
    std::string selectedNode() const { return m_selectedNode; }
// 清除点选状态并刷新画面。
    void clearSelectedNode();

// 信号：点选地点、悬停地点、点击图例分类，均由 MainWindow 连接至业务面板
signals:
    void nodeClicked(const std::string &id);
    void nodeHovered(const std::string &id);
    void legendCategoryClicked(const QString &cat);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

// 私有状态：图指针、高亮路径、屏幕坐标缓存、缩放平移参数、图例与筛选状态
private:
    const Graph *m_graph = nullptr;
    std::vector<std::string> m_highlightPath;

    QVector<QPointF> m_nodeScreenPos;

    double m_zoom;
    double m_panX;
    double m_panY;
    bool m_dragging;
    QPoint m_lastPan;

    QPoint m_pressPos;
    bool m_pressed = false;
    bool m_pressOnLegend = false;
    bool m_pressOnLegendTitle = false;
    QString m_filterCategory;
    std::string m_selectedNode;
    QString m_hoveredNodeTip;

    QList<std::pair<QString, QRect>> m_legendCategoryRects;
    bool m_legendCollapsed = false;
    QRect m_legendTitleRect;

// 按窗口尺寸与节点坐标包围盒重算所有顶点的屏幕坐标缓存。
    void computeLayout();
// 把 campus.json 逻辑坐标转换为当前窗口像素坐标。
    QPointF nodeToScreen(int x, int y) const;
// 用逆变换实现缩放/平移不变的地点命中测试，返回节点下标或 -1。
    int hitTestNode(const QPointF &screenPt) const;
};

#endif // MAPWINDOW_H
