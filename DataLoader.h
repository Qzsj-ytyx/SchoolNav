#ifndef DATALOADER_H
#define DATALOADER_H

#include "Graph.h"
#include <string>

/**
 * 数据读取模块（2.3 模块化要求中的独立输入层）。
 * 只负责解析 campus.json 并装配 Graph，不含任何路径算法或界面逻辑；
 * 通过 loadAndValidate 将解析与 F1 校验串成一次原子调用。
 */
class DataLoader
{
public:
    static bool loadFromJson(const std::string &filePath, Graph &graph);
    static bool loadAndValidate(const std::string &filePath,
                                Graph &graph,
                                std::string &errorMsg);
};

#endif // DATALOADER_H
