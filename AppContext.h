#ifndef APPCONTEXT_H
#define APPCONTEXT_H
#include "Graph.h"
#include <QString>
#include <string>
#include <vector>

extern Graph g_graph;
extern FloydResult g_floydCache;
extern bool g_floydReady;
extern bool g_loaded;

void invalidateFloydCache();
bool tryLoadMapGui(std::string &errMsg);
QString benchmarkDijkstraVsFloyd(const Graph &g);
std::vector<const Node *> resolvePlaceCandidates(const std::string &input);
std::string resolvePlaceGui(const std::string &input);
QString ambiguousPlaceHint(const std::string &input, const QString &prefix = QString());
const Edge *findEdge(const Graph &g, const std::string &u, const std::string &v);
QString edgeKeyLabel(const Graph &g, const std::string &key);
std::vector<const Node *> menuResolve(const Graph &g, const std::string &s);
QString menuPlaceError(const Graph &g, const QString &label, const QString &line);
QString pathToText(const Graph &g, const std::vector<std::string> &path, double totalDist);
QString nodeListText();
#endif
