#include "TextMenu.h"
#include "AppContext.h"
#include <QTextEdit>
#include <QLineEdit>
#include <QVBoxLayout>
#include <string>
#include <vector>


/**
 * F5 文本菜单横幅（输入/输出：返回菜单文本）。
 * 列出全部选项与「@ 返回 / q 退出」规则，供 GUI 对话框与命令行模式共用。
 * 选项映射（对应层次一 F1~F5 核心功能）：
 *   1 -> 全部地点清单（F2 列表）        2 -> 地点类别与介绍（F2，可连续查）
 *   3 -> Dijkstra 最短路径/最少时间（F3） 4 -> Floyd 全源距离查询（F4）
 *   5 -> 数据校验与统计（F1）            h -> 重显菜单，q -> 退出
 * 任何子层级输入 @ 或 0 均退回主菜单，避免用户被困在某一级输入中。
 */
QString textMenuBanner()
{
    return QStringLiteral(
        "\n========== F5 校园导航文本菜单 ==========\n"
        " 1  显示全部地点\n"
        " 2  查询地点类别与介绍（支持连续查询）\n"
        " 3  最短路径规划（F3 Dijkstra：距离 / 时间）\n"
        " 4  Floyd 全源距离表查询（F4）\n"
        " 5  图数据校验与统计（F1）\n"
        " h  显示本菜单      q  退出文本菜单\n"
        "提示：任意层级输入 @ 返回主菜单，非法输入会重新提示。\n"
        "请选择 [1-5/h/q]: ");
}


/**
 * F5 文本菜单单步处理（输入：line 用户输入、g 当前图、st 菜单状态）。
 * 输出：本步应答文本；返回哨兵 "__QUIT__" 表示用户请求退出。
 * 算法：有限状态机，逐层读取起点/终点/策略并调用 Dijkstra 或 FloydQuery；
 * 每个层级对非法输入均给出明确提示并保持当前状态重新等待，不崩溃、不退出。
 * 时间复杂度：地点解析 O(V·|name|)，路径计算 O((V+E)logV)，Floyd O(V^3)。
 */
QString textMenuHandle(const QString &raw, const Graph &g, TextMenuState &st)
{
    QString line = raw.trimmed();
    std::string s = line.toStdString();

    // 退出命令识别：q / quit / exit 均返回哨兵 "__QUIT__"，
    // 由 GUI 对话框关闭窗口或由 CLI 循环结束进程。
    if (line.compare("q", Qt::CaseInsensitive) == 0 ||
        line.compare("quit", Qt::CaseInsensitive) == 0 ||
        line.compare("exit", Qt::CaseInsensitive) == 0)
        return QStringLiteral("__QUIT__");
    // 返回主菜单：清空暂存参数并把 step 复位为 0，
    // 用户在任意子层级都可用 @ 或 0 退回，不必逐级退出。
    if (line == "@" || line == "0")
    {
        st.step = 0;
        st.args.clear();
        return QStringLiteral("已返回主菜单。\n") + textMenuBanner();
    }

    QString out;
    switch (st.step)
    {
    // 主菜单分支：1 列全部地点、2 连续查地点、3 F3 导航、
    // 4 F4 Floyd 查询、5 F1 校验、h 重显菜单；其余输入视为非法并重打菜单。
    case 0:
    {
        if (line.isEmpty() || line.compare("h", Qt::CaseInsensitive) == 0)
            return textMenuBanner();
        if (line == "1")
        {
            out = QString("---- 全部地点（共 %1 个）----\n").arg(g.nodeCount());
            for (const auto &n : g.getNodes())
                out += QString("  [%1] %2  (%3)\n")
                           .arg(QString::fromStdString(n.id),
                                QString::fromStdString(n.name),
                                QString::fromStdString(n.category));
            return out + textMenuBanner();
        }
        if (line == "2")
        {
            st.step = 1;
            return QStringLiteral("请输入地点编号或名称（@ 返回主菜单）：");
        }
        if (line == "3")
        {
            st.step = 2;
            st.args.clear();
            return QStringLiteral("请输入起点编号或名称（@ 返回主菜单）：");
        }
        if (line == "4")
        {
            st.step = 5;
            st.args.clear();
            return QStringLiteral("请输入起点编号或名称（@ 返回主菜单）：");
        }
        if (line == "5")
        {
            std::string err;
            bool ok = g.validate(err);
            out = QString("---- 数据校验与统计（F1）----\n节点数: %1, 道路数: %2\n")
                      .arg(g.nodeCount()).arg(g.edgeCount());
            out += ok ? QStringLiteral("校验结果: 通过 [OK]\n")
                      : QString("校验结果: 失败 [X] %1\n").arg(QString::fromStdString(err));
            return out + textMenuBanner();
        }
        return QString("无效选项「%1」，请输入 1~5、h 或 q。\n").arg(line) + textMenuBanner();
    }
    // F2 连续地点查询：精确命中输出类别与简介，多义结果逐条列出全部候选；
    // 成功后保持 step=1，可连续输入下一个地点，@ 返回主菜单。
    case 1:
    {
        auto hits = menuResolve(g, s);
        if (hits.empty())
            // 未匹配提示：保持当前状态并重新等待，符合 F5「非法输入不崩溃并重新提示」。
            return QString("未找到地点「%1」，请重新输入（@ 返回主菜单）：").arg(line);
        if (hits.size() == 1)
        {
            const Node *n = hits.front();
            out += QString("[%1] %2\n  类别: %3\n  介绍: %4\n")
                       .arg(QString::fromStdString(n->id),
                            QString::fromStdString(n->name),
                            QString::fromStdString(n->category),
                            QString::fromStdString(n->intro));
        }
        else
        {
            out += QString("「%1」匹配 %2 个地点：\n").arg(line).arg(hits.size());
            for (const Node *n : hits)
                out += QString("  [%1] %2  类别:%3\n    介绍:%4\n")
                           .arg(QString::fromStdString(n->id),
                                QString::fromStdString(n->name),
                                QString::fromStdString(n->category),
                                QString::fromStdString(n->intro));
        }
        return out + QStringLiteral("可继续输入地点查询，@ 返回主菜单：");
    }
    // F3 起点解析：必须唯一命中，否则调用 menuPlaceError 列出候选编号并重新提示；
    // 确认后把编号压入 args 并进入终点输入层。
    case 2:
    {
        auto hits = menuResolve(g, s);
        if (hits.size() != 1) return menuPlaceError(g, QStringLiteral("起点"), line);
        st.args << QString::fromStdString(hits.front()->id);
        st.step = 3;
        return QStringLiteral("请输入终点编号或名称（@ 返回主菜单）：");
    }
    // F3 终点解析：校验逻辑与起点一致；确认后进入策略选择层。
    case 3:
    {
        auto hits = menuResolve(g, s);
        if (hits.size() != 1) return menuPlaceError(g, QStringLiteral("终点"), line);
        st.args << QString::fromStdString(hits.front()->id);
        st.step = 4;
        return QStringLiteral("请选择策略：1=最短距离(米)，2=最少时间(秒，含骑行折减)（@ 返回主菜单）：");
    }
    // F3 策略层：1=最短距离(Distance)，2=最少时间(Time，含骑行折减)；
    // 完成 Dijkstra 后同时输出真实总距离(米)与预计用时(秒)及完整路径。
    case 4:
    {
        WeightType wt;
        if (line == "1") wt = WeightType::Distance;
        else if (line == "2") wt = WeightType::Time;
        else return QStringLiteral("无效策略，请输入 1 或 2（@ 返回主菜单）：");

        std::vector<std::string> path;
        double w = g.dijkstra(st.args[0].toStdString(), st.args[1].toStdString(), wt, path);
        out = QString("==== F3 Dijkstra 导航（策略：%1）====\n")
                  .arg(wt == WeightType::Distance ? QStringLiteral("最短距离") : QStringLiteral("最少时间"));
        if (w < 0 || path.empty())
        {
            out += QStringLiteral("两地点不可达（可能已封路）\n");
        }
        else
        {
            double dist = 0, secs = 0;
            for (size_t i = 1; i < path.size(); ++i)
            {
                dist += g.getEdgeWeight(path[i - 1], path[i], WeightType::Distance);
                secs += g.getEdgeWeight(path[i - 1], path[i], WeightType::Time);
            }
            out += QString("总距离: %1 m    预计用时: %2 秒\n")
                       .arg(dist, 0, 'f', 1).arg(secs, 0, 'f', 1);
            out += QStringLiteral("路径: ");
            QStringList names;
            for (const auto &id : path)
            {
                const Node *n = g.getNode(id);
                names << QString("%1(%2)").arg(QString::fromStdString(n ? n->name : id),
                                               QString::fromStdString(id));
            }
            out += names.join(" -> ") + "\n";
        }
        st.args.clear();
        st.step = 0;
        return out + textMenuBanner();
    }
    // F4 起点解析：确认起点后按 Distance 权重构建一次 Floyd 矩阵并缓存到 state，
    // 避免同一次查询重复 O(V^3) 计算。
    case 5:
    {
        auto hits = menuResolve(g, s);
        if (hits.size() != 1) return menuPlaceError(g, QStringLiteral("起点"), line);
        st.args << QString::fromStdString(hits.front()->id);
        st.floyd = g.floyd(WeightType::Distance);
        st.step = 6;
        return QStringLiteral("请输入终点编号或名称（@ 返回主菜单）：");
    }
    // F4 终点解析：基于缓存矩阵调用 floydQuery 取最短距离并重建路径；
    // 不可达时输出「无穷大」提示而非崩溃，随后复位状态返回主菜单。
    case 6:
    {
        auto hits = menuResolve(g, s);
        if (hits.size() != 1) return menuPlaceError(g, QStringLiteral("终点"), line);
        std::vector<std::string> path;
        double d = g.floydQuery(st.floyd, st.args[0].toStdString(), hits.front()->id, path);
        out = QStringLiteral("==== F4 Floyd 全源距离查询 ====\n");
        if (d >= 1e17 || path.empty())
            out += QStringLiteral("两地点不可达（无穷大）\n");
        else
        {
            out += QString("最短距离: %1 m\n路径: ").arg(d, 0, 'f', 1);
            QStringList names;
            for (const auto &id : path)
            {
                const Node *n = g.getNode(id);
                names << QString("%1(%2)").arg(QString::fromStdString(n ? n->name : id),
                                               QString::fromStdString(id));
            }
            out += names.join(" -> ") + "\n";
        }
        st.args.clear();
        st.step = 0;
        return out + textMenuBanner();
    }
    default:
        st.step = 0;
        return textMenuBanner();
    }
}

TextMenuDialog::TextMenuDialog(const Graph *g, QWidget *parent)
    : QDialog(parent), m_graph(g)
{
    setWindowTitle(QStringLiteral("F5 文本菜单式交互"));
    resize(660, 480);
    auto *v = new QVBoxLayout(this);
    // 上半区为只读菜单与应答日志，下半区为单行命令输入；
    // 每次提交追加「> 输入」与状态机应答，形成完整可回溯的交互流水。
    m_log = new QTextEdit();
    m_log->setReadOnly(true);
    m_log->setPlainText(textMenuBanner());
    // 回车即提交，与命令行模式的逐行读取语义一致；
    // 输入 qq / quit / exit 时 accept() 关闭对话框并返回主窗口。
    m_input = new QLineEdit();
    m_input->setPlaceholderText(
        QStringLiteral("输入选项或地点，回车提交；@ 返回主菜单，q 退出"));
    v->addWidget(m_log, 1);
    v->addWidget(m_input);

    connect(m_input, &QLineEdit::returnPressed, this, [this]() {
        // 回车提交：先回显用户输入，再交给 textMenuHandle 统一处理，
        // 保证 GUI 与命令行模式共享完全一致的菜单状态机与提示文案。
        QString line = m_input->text();
        m_input->clear();
        m_log->append(QString("> %1").arg(line));
        QString res = textMenuHandle(line, *m_graph, m_state);
        if (res == "__QUIT__") { accept(); return; }
        m_log->append(res);
        m_log->ensureCursorVisible();
    });
}
