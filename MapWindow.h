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

class MapWindow : public QWidget
{
    Q_OBJECT

public:
    explicit MapWindow(QWidget *parent = nullptr);

    void setGraph(const Graph *g);
    void setHighlightPath(const std::vector<std::string> &path);
    void clearHighlight();
    std::vector<std::string> currentPath() const;

    void resetView();
    void zoomIn();
    void zoomOut();
    double zoomLevel() const { return m_zoom; }

    void setFilterCategory(const QString &cat);
    QString filterCategory() const { return m_filterCategory; }

    std::string selectedNode() const { return m_selectedNode; }
    void clearSelectedNode();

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

    void computeLayout();
    QPointF nodeToScreen(int x, int y) const;
    int hitTestNode(const QPointF &screenPt) const;
};

#endif // MAPWINDOW_H
