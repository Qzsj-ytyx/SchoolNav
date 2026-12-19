#ifndef GRAPH_H
#define GRAPH_H

#include <string>
#include <vector>
#include <unordered_map>

struct Node
{
    std::string id;
    std::string name;
    std::string category;
    std::string intro;
    int x;
    int y;
};

struct Edge
{
    std::string u;
    std::string v;
    double distance;
    double walk_time;
    bool bike_allowed;
    std::vector<std::string> via;
};

enum class WeightType
{
    Distance,
    Time
};

struct FloydResult
{
    int vertexCount = 0;
    std::unordered_map<std::string, int> idToIndex;
    std::vector<std::string> indexToId;
    std::vector<std::vector<double>> dist;
    std::vector<std::vector<int>> next;
};

class Graph
{
public:
    Graph();
    ~Graph();

    void addNode(const Node &node);
    void addEdge(const Edge &edge);

    const Node *getNode(const std::string &id) const;
    const std::vector<Node> &getNodes() const;
    const std::vector<Edge> &getEdges() const;
    const std::unordered_map<std::string, std::vector<std::string>> &getAdjList() const;

    int nodeCount() const;
    int edgeCount() const;

    bool validate(std::string &errorMsg) const;

    std::vector<const Node *> searchNodeByName(const std::string &query) const;

    double getEdgeWeight(const std::string &u,
                         const std::string &v,
                         WeightType weight_type) const;

    double dijkstra(const std::string &start_id,
                    const std::string &end_id,
                    WeightType weight_type,
                    std::vector<std::string> &path) const;

    FloydResult floyd(WeightType weight_type) const;

    double floydQuery(const FloydResult &result,
                      const std::string &start_id,
                      const std::string &end_id,
                      std::vector<std::string> &path) const;

    // ---- 动态路况（G4） ----
    void setEdgeCongestion(const std::string &u, const std::string &v, double factor);
    double getEdgeCongestionFactor(const std::string &u, const std::string &v) const;
    void resetCongestion();
    void randomCongestion(int count);
    const std::unordered_map<std::string, double> &getAllCongestion() const;

private:
    static constexpr double BIKE_TIME_FACTOR = 0.4;
    static constexpr double FLOYD_INF = 1e18;

    static std::string edgeKey(const std::string &a, const std::string &b);

    std::vector<Node> m_nodes;
    std::vector<Edge> m_edges;
    std::unordered_map<std::string, std::vector<std::string>> m_adjList;
    mutable std::unordered_map<std::string, double> m_congestion;
};

#endif // GRAPH_H
