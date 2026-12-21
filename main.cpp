#include "AppUi.h"
#include "TextMenu.h"

/**
 * 加载 style.qss 统一浅色主题（输入：app；输出：无）。
 * 依次尝试 exe 目录与当前目录，找不到则保持 Qt 默认样式；时间复杂度 O(|qss|)。
 */
void applyStyle(QApplication &app)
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

/**
 * F5 文本菜单命令行模式入口（输入：argc/argv；输出：进程退出码）。
 * 通过 "--cli" / "-c" / "textmenu" 启动，加载 data/campus.json 后进入持续循环，
 * 与 GUI 对话框共用 textMenuHandle 状态机；支持多次查询、非法输入重新提示与 q 退出。
 * 使用本地 8 位编码读写中文，兼容中文 Windows 控制台（GBK）与 UTF-8 终端。
 */
int runTextMenuCli(int argc, char *argv[])
{
QCoreApplication app(argc, argv);
QStringList candidates;
candidates << QDir::currentPath() + "/data/campus.json";
candidates << QCoreApplication::applicationDirPath() + "/data/campus.json";
candidates << QDir::currentPath() + "/../data/campus.json";
candidates << QDir::currentPath() + "/../../data/campus.json";

Graph g;
std::string err;
bool ok = false;
for (const QString &p : candidates)
{
    QFile f(p);
    if (!f.open(QIODevice::ReadOnly)) continue;
    f.close();
    if (DataLoader::loadAndValidate(p.toStdString(), g, err)) { ok = true; break; }
}
if (!ok)
{
    QByteArray msg = QString("[FAIL] %1")
                         .arg(err.empty() ? QStringLiteral("找不到 data/campus.json")
                                          : QString::fromStdString(err))
                         .toLocal8Bit();
    std::cout << msg.constData() << std::endl;
    return 1;
}
QByteArray head = QString("[OK] 地图载入成功: %1 节点, %2 边")
                      .arg(g.nodeCount()).arg(g.edgeCount()).toLocal8Bit();
std::cout << head.constData() << std::endl;

// 主循环：仅在启动时输出一次主菜单横幅，后续由状态机按当前层级返回精确提示，
// 避免子层级同时出现「请选择 1-5」与「请输入起点」造成误导；
// 非法输入保持 step 不变并重新提示，直到合法命令或 q/EOF 结束。
// EOF（管道输入结束）时直接退出循环，便于自动化测试与批处理脚本调用。
TextMenuState st;
QByteArray menu = textMenuBanner().toLocal8Bit();
std::cout << menu.constData() << std::flush;
while (true)
{
    std::string raw;
    if (!std::getline(std::cin, raw)) break;
    // 优先按 UTF-8 解析（兼容现代终端），无损失败时回退本地编码（兼容中文 cmd/GBK）
    QString line = QString::fromUtf8(raw.c_str());
    // 输入编码兼容：优先按 UTF-8 无损解析（Git Bash / 现代终端），
    // 失败时回退本地 8 位编码（中文 cmd 默认 GBK），两种环境均能正确输入中文。
    if (line.toUtf8() != QByteArray(raw.c_str()))
        line = QString::fromLocal8Bit(raw.c_str());
    line = line.trimmed();
    // 输入回显：命令行下打印用户输入，便于连续查询时核对上下文与非法输入记录。
    QByteArray echo = QString("> %1\n").arg(line).toLocal8Bit();
    std::cout << echo.constData() << std::flush;
    QString res = textMenuHandle(line, g, st);
    if (res == "__QUIT__")
    {
        QByteArray bye = QStringLiteral("已退出文本菜单。").toLocal8Bit();
        std::cout << bye.constData() << std::endl;
        break;
    }
    QByteArray ba = res.toLocal8Bit();
    std::cout << "\n" << ba.constData() << std::flush;
}
return 0;
}

/**
 * 程序入口：带 --cli/-c/textmenu 参数时进入 F5 文本菜单命令行模式，
 * 否则创建 QApplication、应用样式、显示 SchoolNav 主窗口并进入事件循环。
 * 输入：argc/argv；输出：事件循环退出码。
 */
int main(int argc, char *argv[])
{
if (argc > 1)
{
    // 运行模式分流：带 --cli / -c / textmenu 参数进入 F5 文本菜单命令行模式，
    // 否则正常启动 Qt 图形界面，两种模式共用同一套 Graph 与 DataLoader。
    QString arg = QString::fromLocal8Bit(argv[1]);
    if (arg == "--cli" || arg == "-c" || arg == "textmenu")
        return runTextMenuCli(argc, argv);
}

QApplication app(argc, argv);
app.setApplicationName("SchoolNav");
applyStyle(app);

MainWindow w;
w.show();
return app.exec();
}
