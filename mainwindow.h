#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <vector>
#include <string>
#include "Graph.h"

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    Graph m_graph;
    std::vector<std::string> m_path;
    std::string m_startId;
    std::string m_endId;
    double m_totalDist = 0;
    double m_totalTime = 0;

    double m_scale = 1.0;
    QPointF m_offset;
    bool m_dragging = false;
    QPointF m_lastMouse;

    void recomputePath();
    QPoint toScreen(int x, int y) const;
    const Node *nodeAt(const QPoint &screenPos) const;
    QColor colorForCategory(const std::string &cat) const;
    QString labelForCategory(const std::string &cat) const;
};

#endif // MAINWINDOW_H
