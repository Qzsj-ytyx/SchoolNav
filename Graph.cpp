#include "Graph.h"
#include <queue>
#include <limits>
#include <algorithm>
#include <cctype>
#include <ctime>
#include <cstdlib>
#include <random>

Graph::Graph() = default;
Graph::~Graph() = default;

void Graph::addNode(const Node &node)
{
    m_nodes.push_back(node);
    if (m_adjList.find(node.id) == m_adjList.end())
    {
        m_adjList[node.id] = {};
    }
}

void Graph::addEdge(const Edge &edge)
{
    m_edges.push_back(edge);
    m_adjList[edge.u].push_back(edge.v);
    m_adjList[edge.v].push_back(edge.u);
}

const Node *Graph::getNode(const std::string &id) const
{
    for (const auto &node : m_nodes)
    {
        if (node.id == id)
        {
            return &node;
        }
    }
    return nullptr;
}

const std::vector<Node> &Graph::getNodes() const
{
    return m_nodes;
}

const std::vector<Edge> &Graph::getEdges() const
{
    return m_edges;
}

const std::unordered_map<std::string, std::vector<std::string>> &Graph::getAdjList() const
{
    return m_adjList;
}

int Graph::nodeCount() const
{
    return static_cast<int>(m_nodes.size());
}

int Graph::edgeCount() const
{
    return static_cast<int>(m_edges.size());
}

double Graph::getEdgeWeight(const std::string &u,
                            const std::string &v,
                            WeightType weight_type) const
{
    for (const auto &e : m_edges)
    {
        if ((e.u == u && e.v == v) || (e.u == v && e.v == u))
        {
            double base;
            if (weight_type == WeightType::Distance)
            {
                base = e.distance;
            }
            else
            {
                base = e.walk_time;   // 纯步行时间，不乘骑行折减
            }
            return base * getEdgeCongestionFactor(u, v);
        }
    }
    return -1.0;
}

// ------------------------------------------------------------------
// F1: 图数据校验
//   1) 节点 ID 不可重复、不可为空
//   2) 每条边的 u / v 必须在节点表里存在（编号一致性）
//   3) 边权 (distance / walk_time) 必须非负
// ------------------------------------------------------------------
bool Graph::validate(std::string &errorMsg) const
{
    std::unordered_map<std::string, int> idCount;
    for (const auto &n : m_nodes)
    {
        if (n.id.empty())
        {
            errorMsg = "存在空的节点 ID";
            return false;
        }
        idCount[n.id]++;
    }
    for (const auto &kv : idCount)
    {
        if (kv.second > 1)
        {
            errorMsg = "节点 ID 重复: " + kv.first + " (出现 " + std::to_string(kv.second) + " 次)";
            return false;
        }
    }

    for (size_t i = 0; i < m_edges.size(); ++i)
    {
        const Edge &e = m_edges[i];
        if (getNode(e.u) == nullptr)
        {
            errorMsg = "边 #" + std::to_string(i + 1) +
                       " 的起点 '" + e.u + "' 不存在于节点表";
            return false;
        }
        if (getNode(e.v) == nullptr)
        {
            errorMsg = "边 #" + std::to_string(i + 1) +
                       " 的终点 '" + e.v + "' 不存在于节点表";
            return false;
        }
        if (e.distance < 0)
        {
            errorMsg = "边 " + e.u + "--" + e.v + ": distance 为负数 (" +
                       std::to_string(e.distance) + ")";
            return false;
        }
        if (e.walk_time < 0)
        {
            errorMsg = "边 " + e.u + "--" + e.v + ": walk_time 为负数 (" +
                       std::to_string(e.walk_time) + ")";
            return false;
        }
    }

    errorMsg.clear();
    return true;
}

// ------------------------------------------------------------------
// F2: 按名称模糊查询（大小写不敏感，子串匹配）
// ------------------------------------------------------------------
static std::string toLower(std::string s)
{
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::vector<const Node *> Graph::searchNodeByName(const std::string &query) const
{
    std::vector<const Node *> results;
    if (query.empty()) return results;
    std::string q = toLower(query);
    for (const auto &n : m_nodes)
    {
        if (toLower(n.name).find(q) != std::string::npos)
        {
            results.push_back(&n);
        }
    }
    return results;
}

// ------------------------------------------------------------------
// F3: Dijkstra 最短路径（已有实现）
// ------------------------------------------------------------------
double Graph::dijkstra(const std::string &start_id,
                       const std::string &end_id,
                       WeightType weight_type,
                       std::vector<std::string> &path) const
{
    path.clear();

    if (getNode(start_id) == nullptr || getNode(end_id) == nullptr)
    {
        return -1.0;
    }

    const double INF = std::numeric_limits<double>::infinity();

    std::unordered_map<std::string, double> dist;
    std::unordered_map<std::string, std::string> prev;

    for (const auto &node : m_nodes)
    {
        dist[node.id] = INF;
    }
    dist[start_id] = 0.0;

    using HeapPair = std::pair<double, std::string>;
    std::priority_queue<HeapPair, std::vector<HeapPair>, std::greater<HeapPair>> pq;

    pq.emplace(0.0, start_id);

    while (!pq.empty())
    {
        auto [curDist, curId] = pq.top();
        pq.pop();

        if (curDist > dist[curId])
        {
            continue;
        }

        if (curId == end_id)
        {
            break;
        }

        auto adjIt = m_adjList.find(curId);
        if (adjIt == m_adjList.end())
        {
            continue;
        }

        for (const auto &nxtId : adjIt->second)
        {
            double w = getEdgeWeight(curId, nxtId, weight_type);
            if (w < 0)
            {
                continue;
            }

            double newDist = curDist + w;
            if (newDist < dist[nxtId])
            {
                dist[nxtId] = newDist;
                prev[nxtId] = curId;
                pq.emplace(newDist, nxtId);
            }
        }
    }

    if (dist[end_id] == INF)
    {
        return -1.0;
    }

    std::string cur = end_id;
    while (!cur.empty())
    {
        path.push_back(cur);
        auto it = prev.find(cur);
        if (it == prev.end())
        {
            break;
        }
        cur = it->second;
    }
    std::reverse(path.begin(), path.end());

    return dist[end_id];
}

// ------------------------------------------------------------------
// F4: Floyd 全源最短路径
//
//   时间复杂度 O(V^3)，其中 V = 节点数。
//   对比 Dijkstra O((V+E)logV) 单源一次、跑 V 次也能得全源
//   但 Floyd 空间连续、缓存友好，在稠密图上有优势；
//   稀疏图（校园导航就是典型稀疏图）上 Dijkstra * V 更快。
//
//   next[i][j] 记录"从 i 到 j 的下一跳节点索引"，
//   最后通过 next 表重建完整路径。
// ------------------------------------------------------------------
FloydResult Graph::floyd(WeightType weight_type) const
{
    FloydResult res;
    res.vertexCount = static_cast<int>(m_nodes.size());
    res.indexToId.reserve(m_nodes.size());

    for (size_t i = 0; i < m_nodes.size(); ++i)
    {
        res.idToIndex[m_nodes[i].id] = static_cast<int>(i);
        res.indexToId.push_back(m_nodes[i].id);
    }

    int V = res.vertexCount;
    res.dist.assign(V, std::vector<double>(V, FLOYD_INF));
    res.next.assign(V, std::vector<int>(V, -1));

    for (int i = 0; i < V; ++i)
    {
        res.dist[i][i] = 0.0;
    }

    for (const auto &e : m_edges)
    {
        double w = getEdgeWeight(e.u, e.v, weight_type);
        if (w < 0) continue;

        auto itU = res.idToIndex.find(e.u);
        auto itV = res.idToIndex.find(e.v);
        if (itU == res.idToIndex.end() || itV == res.idToIndex.end()) continue;

        int iu = itU->second;
        int iv = itV->second;

        if (w < res.dist[iu][iv])
        {
            res.dist[iu][iv] = w;
            res.dist[iv][iu] = w;
            res.next[iu][iv] = iv;
            res.next[iv][iu] = iu;
        }
    }

    for (int k = 0; k < V; ++k)
    {
        for (int i = 0; i < V; ++i)
        {
            if (res.dist[i][k] >= FLOYD_INF) continue;
            for (int j = 0; j < V; ++j)
            {
                if (res.dist[k][j] >= FLOYD_INF) continue;
                double via = res.dist[i][k] + res.dist[k][j];
                if (via < res.dist[i][j])
                {
                    res.dist[i][j] = via;
                    res.next[i][j] = res.next[i][k];
                }
            }
        }
    }

    return res;
}

// ------------------------------------------------------------------
// F4: 基于 Floyd 结果查询指定两点间的最短距离和路径
// ------------------------------------------------------------------
double Graph::floydQuery(const FloydResult &result,
                         const std::string &start_id,
                         const std::string &end_id,
                         std::vector<std::string> &path) const
{
    path.clear();

    auto itS = result.idToIndex.find(start_id);
    auto itE = result.idToIndex.find(end_id);
    if (itS == result.idToIndex.end() || itE == result.idToIndex.end())
    {
        return -1.0;
    }

    int si = itS->second;
    int ei = itE->second;

    double d = result.dist[si][ei];
    if (d >= FLOYD_INF)
    {
        return -1.0;
    }

    path.push_back(start_id);
    int cur = si;
    while (cur != ei)
    {
        int nxt = result.next[cur][ei];
        if (nxt < 0) return d;
        path.push_back(result.indexToId[nxt]);
        cur = nxt;
    }

    return d;
}

// ------------------------------------------------------------------
// G4: ��̬·��ģ��
// ------------------------------------------------------------------
std::string Graph::edgeKey(const std::string &a, const std::string &b)
{
    if (a < b) return a + "-" + b;
    return b + "-" + a;
}

void Graph::setEdgeCongestion(const std::string &u, const std::string &v, double factor)
{
    m_congestion[edgeKey(u, v)] = factor;
}

double Graph::getEdgeCongestionFactor(const std::string &u, const std::string &v) const
{
    auto it = m_congestion.find(edgeKey(u, v));
    if (it != m_congestion.end()) return it->second;
    return 1.0;
}

void Graph::resetCongestion()
{
    m_congestion.clear();
}

void Graph::randomCongestion(int count)
{
    if (m_edges.empty()) return;
    static bool seeded = false;
    if (!seeded) { std::srand(static_cast<unsigned>(std::time(nullptr))); seeded = true; }

    std::vector<double> factors = {1.5, 2.0, 2.5, 3.0, 4.0};
    std::vector<int> indices(m_edges.size());
    for (size_t i = 0; i < m_edges.size(); ++i) indices[i] = static_cast<int>(i);
    std::mt19937 gen(std::time(nullptr));
    std::shuffle(indices.begin(), indices.end(), gen);

    int n = std::min(count, static_cast<int>(m_edges.size()));
    for (int i = 0; i < n; ++i)
    {
        const Edge &e = m_edges[indices[i]];
        double f = factors[std::rand() % factors.size()];
        m_congestion[edgeKey(e.u, e.v)] = f;
    }
}

const std::unordered_map<std::string, double> &Graph::getAllCongestion() const
{
    return m_congestion;
}
