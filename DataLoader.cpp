#include "DataLoader.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonValue>
#include <QString>

/**
 * 简化加载接口（输入：JSON 文件路径 filePath，目标图 graph；输出：成功 true / 失败 false）。
 * 内部委托 loadAndValidate，丢弃错误详情；适用于不需要提示错误原因的批量测试。
 * 时间复杂度 O(V + E)，空间复杂度 O(V + E)。
 */
bool DataLoader::loadFromJson(const std::string &filePath, Graph &graph)
{
    std::string dummy;
    return loadAndValidate(filePath, graph, dummy);
}

/**
 * F1 地图数据载入与校验（输入：filePath 数据文件路径，graph 目标图，errorMsg 错误输出串）。
 * 输出：成功返回 true 且 errorMsg 清空；失败返回 false 并写入具体中文诊断。
 * 算法：QFile 读取 -> QJsonDocument 解析 -> 逐条装配 Node/Edge -> graph.validate()。
 * 字段映射：节点读 id/name/category/intro/x/y；边读 u/v/distance/walk_time/bike_allowed/via。
 * 当 JSON 未显式提供 walk_time（秒）时按 1.2 m/s 统一折算 distance/1.2；
 * bike_allowed 缺省为 true。地图数据全部来自文件，源码中不硬编码任何校园数据。
 * 时间复杂度 O(V + E)（不含 validate 的端点检查），空间复杂度 O(V + E)。
 */
bool DataLoader::loadAndValidate(const std::string &filePath,
                                Graph &graph,
                                std::string &errorMsg)
{
// 第一步：以只读方式打开文件，失败时写入明确错误并立即返回 false。
    QFile f(QString::fromStdString(filePath));
    if (!f.open(QIODevice::ReadOnly))
    {
        errorMsg = "无法打开文件: " + filePath;
        return false;
    }

    QByteArray data = f.readAll();
    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(data, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
    {
        errorMsg = "JSON 解析失败: " + err.errorString().toStdString();
        return false;
    }

// 第二步：取得 JSON 根对象，分别解析 nodes 与 edges 两个数组。
    QJsonObject root = doc.object();

    if (root.contains("nodes") && root["nodes"].isArray())
    {
        QJsonArray arr = root["nodes"].toArray();
        for (const QJsonValue &val : arr)
        {
            QJsonObject n = val.toObject();
// 节点表装配：逐项读取编号、名称、类别、简介与平面坐标，写入图模型
            Node node;
            node.id       = n.value("id").toString("").toStdString();
            node.name     = n.value("name").toString("").toStdString();
            node.category = n.value("category").toString("").toStdString();
            node.intro    = n.value("intro").toString("").toStdString();
            node.x        = n.value("x").toInt(0);
            node.y        = n.value("y").toInt(0);
            graph.addNode(node);
        }
    }

    if (root.contains("edges") && root["edges"].isArray())
    {
        QJsonArray arr = root["edges"].toArray();
        for (const QJsonValue &val : arr)
        {
            QJsonObject e = val.toObject();
// 道路表装配：步行时间缺省按 1.2 m/s 从距离折算为秒，骑行许可缺省为 true
            Edge edge;
            edge.u            = e.value("u").toString("").toStdString();
            edge.v            = e.value("v").toString("").toStdString();
            edge.distance     = e.value("distance").toDouble(0.0);
            // 步行时间单位：秒；JSON 未显式给 walk_time 时按 1.2 m/s 统一折算
            edge.walk_time    = e.value("walk_time").toDouble(edge.distance / 1.2);
            edge.bike_allowed  = e.value("bike_allowed").toBool(true);
            if (e.contains("via") && e.value("via").isArray())
            {
                QJsonArray viaArr = e.value("via").toArray();
                for (const QJsonValue &vv : viaArr)
                    edge.via.push_back(vv.toString("").toStdString());
            }
            graph.addEdge(edge);
        }
    }

// 第三步：把装配完成的图交给 Graph::validate 做 F1 编号一致性与边权非负校验。
    return graph.validate(errorMsg);
}
