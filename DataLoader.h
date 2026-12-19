#ifndef DATALOADER_H
#define DATALOADER_H

#include "Graph.h"
#include <string>

class DataLoader
{
public:
    static bool loadFromJson(const std::string &filePath, Graph &graph);
    static bool loadAndValidate(const std::string &filePath,
                                Graph &graph,
                                std::string &errorMsg);
};

#endif // DATALOADER_H
