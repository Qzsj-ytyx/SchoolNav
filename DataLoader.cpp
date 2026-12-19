#include "DataLoader.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonValue>
#include <QString>

bool DataLoader::loadFromJson(const std::string &filePath, Graph &graph)
{
    std::string dummy;
    return loadAndValidate(filePath, graph, dummy);
}

bool DataLoader::loadAndValidate(const std::string &filePath,
                                Graph &graph,
                                std::string &errorMsg)
{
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

    QJsonObject root = doc.object();

    if (root.contains("nodes") && root["nodes"].isArray())
    {
        QJsonArray arr = root["nodes"].toArray();
        for (const QJsonValue &val : arr)
        {
            QJsonObject n = val.toObject();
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
            Edge edge;
            edge.u            = e.value("u").toString("").toStdString();
            edge.v            = e.value("v").toString("").toStdString();
            edge.distance     = e.value("distance").toDouble(0.0);
            // 纯步行 1.2 m/s；JSON 未显式给 walk_time 时按距离换算为分钟
            edge.walk_time    = e.value("walk_time").toDouble(edge.distance / 1.2 / 60.0);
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

    return graph.validate(errorMsg);
}
