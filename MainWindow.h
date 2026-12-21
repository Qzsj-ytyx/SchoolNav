#ifndef MAINWINDOW_H
#define MAINWINDOW_H
#include <QMainWindow>
#include <QWidget>
#include <QToolButton>
#include <QButtonGroup>
#include <QStackedWidget>
#include <QTableWidget>
#include <QComboBox>
#include <QLineEdit>
#include <QTextEdit>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QTimer>
#include <QPainter>
#include <QColor>
#include <QEvent>
#include <string>
#include <vector>
#include <functional>
#include "Graph.h"
#include "MapWindow.h"
#include "AppContext.h"

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    MainWindow(QWidget *parent = nullptr);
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
    QListWidget *m_g2AltList = nullptr;
    std::vector<RouteCandidate> m_g2AltRoutes;
    int m_g2FillCount = 0;
    QWidget *m_zoomFloat = nullptr;


    void refreshFloydTable();
    void highlightFloydStartRow();
    QWidget *buildTopBar();
    static void drawIcon(QPainter &p, int idx, QColor c);
    static QWidget *makeCard(QWidget *content, const QString &title);
    QPushButton *injectClearButton(QWidget *card, std::function<void()> onClear);
    QWidget *buildF1Tab();
    QWidget *buildF2Tab();
    QWidget *buildG2Tab();
    QWidget *buildF4Tab();
    static double pathDistBetween(const Graph &g, const std::string &a, const std::string &b);
    static double tourCost(const Graph &g, const std::vector<std::string> &order);
    static std::vector<std::string> closedTour(const std::vector<std::string> &points);
    static std::vector<std::string> greedyTSP(const Graph &g, const std::vector<std::string> &points);
    static std::vector<std::string> bruteForceTSP(const Graph &g, const std::vector<std::string> &points, double &outCost);
    QWidget *buildG3Tab();
    QWidget *buildG4Tab();
    bool eventFilter(QObject *watched, QEvent *event) override;
    void refreshCongestionDisplay();
    void tryRecomputePath();
};
#endif
