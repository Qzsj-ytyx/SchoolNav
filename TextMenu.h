#ifndef TEXTMENU_H
#define TEXTMENU_H
#include "Graph.h"
#include <QDialog>
#include <QStringList>
#include <QWidget>
class QTextEdit;
class QLineEdit;
#include <QString>

struct TextMenuState
{
    // 状态编码说明：0 为主菜单，1 为 F2 连续地点查询，2~4 为 F3 起点/终点/策略，
    // 5~6 为 F4 Floyd 起点/终点；args 暂存已确认的编号，floyd 缓存矩阵。
    int step = 0;   // 0主菜单 1地点查询 2F3起点 3F3终点 4F3策略 5F4起点 6F4终点
    QStringList args;
    FloydResult floyd;
};

QString textMenuBanner();
QString textMenuHandle(const QString &raw, const Graph &g, TextMenuState &st);

class TextMenuDialog : public QDialog
{
public:
    explicit TextMenuDialog(const Graph *g, QWidget *parent = nullptr);
private:
    const Graph *m_graph = nullptr;
    TextMenuState m_state;
    QTextEdit *m_log = nullptr;
    QLineEdit *m_input = nullptr;
};
#endif
