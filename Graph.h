#ifndef GRAPH_H
#define GRAPH_H

#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>

/**
 * 顶点数据结构：编号、名称、类别、简要介绍与地图平面坐标(x, y)。
 * 对应 campus.json 的 nodes 数组元素，坐标用于 G1 自主绘制地图。
 */
struct Node
{
// 地点唯一编号，对应 campus.json 的 id 字段。
    std::string id;
// 地点显示名称，支持 F2 子串模糊匹配。
    std::string name;
// 地点类别，用于 F2 查询输出与 G1 图例筛选。
    std::string category;
// 地点简要介绍，F2 精确命中时展示。
    std::string intro;
// 地图平面横坐标，由 G1 自主绘制使用。
    int x;
// 地图平面纵坐标，由 G1 自主绘制使用。
    int y;
};

/**
 * 无向道路数据结构：两端编号、实际距离(米)、步行时间(秒)、骑行许可与途经点。
 * distance 与 walk_time 为两种独立权重，分别供 F3/F4 距离策略与 G2 时间策略使用。
 */
struct Edge
{
    std::string u;
    std::string v;
// 道路实际长度（米），Distance 权重的依据。
    double distance;
// 步行时间（秒），按 1.2 m/s 折算或由数据文件显式给出。
    double walk_time;
// 是否允许骑行；允许时 Time 权重乘 BIKE_TIME_FACTOR 折减。
    bool bike_allowed;
// 道路途经细分点名称，预留给路径文本细节输出。
    std::vector<std::string> via;
};

/**
 * 路径权重类型枚举：Distance 使用物理距离(米)，Time 使用通行时间(秒)。
 */
enum class WeightType
{
    Distance,
    Time
};

/**
 * Floyd 全源最短路径的计算结果封装（由 Graph::floyd 一次生成、可反复查询）。
 * - vertexCount : 顶点总数 V，决定 dist / next 矩阵的维度 V×V；
 * - idToIndex   : 地点编号 → 矩阵下标，查询时先把编号换成下标；
 * - indexToId   : 矩阵下标 → 地点编号，路径重建时把下标还原成地点名；
 * - dist[i][j]  : i 到 j 的最短权值（米或秒）；>= FLOYD_INF 表示不可达；
 * - next[i][j]  : i 到 j 最短路径上的第一跳下标，-1 表示无通路，
 *                 沿 next[cur][end] 逐跳前进即可重建路径（见 Graph::floydQuery）。
 */
struct FloydResult
{
    int vertexCount = 0;
    std::unordered_map<std::string, int> idToIndex;
    std::vector<std::string> indexToId;
    std::vector<std::vector<double>> dist;
    std::vector<std::vector<int>> next;
};

/**
 * 备选路线（K 短路）候选项：一条完整路径及其多口径指标，供 G2 多方案对比展示。
 * - path           : 起点→…→终点的地点编号序列；
 * - cost           : 生成该候选时按 weight_type 计算的总权值（米或秒），用于排序；
 * - distance       : 该路径的真实物理总距离（米），不受拥堵影响；
 * - travelTime     : 该路径在当前路况下的预计总用时（秒），含骑行折减与拥堵；
 * - congestedEdges : 途经的拥堵道路条数（拥堵系数 > 1.2），用于反映绕堵效果。
 */
struct RouteCandidate
{
    std::vector<std::string> path;
    double cost = -1.0;
    double distance = 0.0;
    double travelTime = 0.0;
    int congestedEdges = 0;
};

/**
 * 图建模与路径计算核心类（层次一 F1~F4 与层次二 G4 路况状态的载体）。
 * 职责：顶点/边存储、邻接表维护、数据校验、名称检索、Dijkstra/Floyd 最短路径、
 * 以及运行时拥堵/封路/改时状态管理。核心算法均自行实现，不依赖外部图库。
 */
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

// F1 校验接口：输出错误详情，返回图数据是否合法。
    bool validate(std::string &errorMsg) const;

// F2 名称模糊检索接口：返回所有名称包含 query 的顶点指针。
    std::vector<const Node *> searchNodeByName(const std::string &query) const;

    /**
     * 计算单条无向道路在当前路况下的权值（Dijkstra 与 Floyd 共同的数据入口）。
     * 输入：u/v 为两端地点编号（顺序无关），weight_type 指定 Distance 或 Time。
     * 输出：非负权值；道路不存在或被封路时返回 -1.0，算法据此跳过该边。
     * 规则：Distance 为物理米数，不受拥堵影响；Time 优先用改时覆盖秒数，
     *       否则用 walk_time ×(可骑行?BIKE_TIME_FACTOR:1.0)，再乘拥堵倍率。
     * 时间复杂度 O(E)（线性查边表）。
     */
    double getEdgeWeight(const std::string &u,
                         const std::string &v,
                         WeightType weight_type) const;

    /**
     * F3/G2/G3 共用的单源最短路径（手写 Dijkstra + 小顶堆），支持距离/时间两种权重。
     * 输入：start_id 起点编号、end_id 终点编号、weight_type 权重口径；
     *       path 为输出参数，成功后写入 start→…→end 的完整编号序列。
     * 输出：最短权值（米/秒）；端点不存在或不可达返回 -1.0 且 path 为空。
     * 算法：dist 初始化 +∞（起点 0），按最小堆贪心取出顶点并松弛邻接边；
     *       边权非负保证终点首次出堆即为最优，此时可提前终止；
     *       最后由 prev 前驱表反向回溯并反转得到路径。
     * 复杂度：时间 O((V+E)logV)，空间 O(V+E)。
     */
    double dijkstra(const std::string &start_id,
                    const std::string &end_id,
                    WeightType weight_type,
                    std::vector<std::string> &path) const;

    /**
     * F4 全源最短路径（Floyd 动态规划），一次求出任意两点的最短权值。
     * 输入：weight_type 指定距离或时间口径（同样受封路 / 拥堵 / 改时影响）。
     * 输出：FloydResult，含编号↔下标映射、V×V 的 dist 矩阵与 next 下一跳表。
     * 算法：dist[i][i]=0，直连边权初始化矩阵；外层枚举中转点 k，
     *       内层按 dist[i][j]=min(dist[i][j], dist[i][k]+dist[k][j]) 松弛，
     *       同时令 next[i][j]=next[i][k] 以便重建路径。
     * 复杂度：时间 O(V^3)，空间 O(V^2)；全源反复查询优于 V 次 Dijkstra 的场景。
     */
    FloydResult floyd(WeightType weight_type) const;

    /**
     * F4 基于已构建 Floyd 矩阵的两点查询接口，O(1) 取距离并 O(V) 重建路径。
     * 输入：result 为 floyd() 的返回值（通常来自缓存）、start_id/end_id 起终点编号；
     *       path 为输出参数，写入起点→…→终点的编号序列。
     * 输出：最短权值；编号非法或不可达（dist >= FLOYD_INF）返回 -1.0。
     * 算法：从起点沿 next[cur][ei] 正向逐跳前进至终点，无需再跑最短路。
     * 复杂度：时间 O(路径长度) <= O(V)，空间 O(路径长度)。
     */
    double floydQuery(const FloydResult &result,
                      const std::string &start_id,
                      const std::string &end_id,
                      std::vector<std::string> &path) const;

    /**
     * G2 创新功能：求起点到终点的前 K 条不同最优备选路线（Yen's K 短路算法）。
     * 输入：start_id 起点、end_id 终点、weight_type 排序口径（时间/距离）、K 期望路线条数；
     * 输出：按 cost 非递减排列的 RouteCandidate 列表（不足 K 条时返回实际可行条数）；
     *       端点非法或不可达时返回空列表。
     * 算法：先求第 1 条最短路，再对每个已确认路线的每个偏离点临时封禁
     *       「已确认路线与前缀重合后的下一条边」，调用既有 dijkstra 求绕行后缀并拼接；
     *       候选去重后取最优者加入结果，直至凑满 K 条或再无新路线。
     *       临时封禁在每次求完后缀后立即恢复，不改动调用前的路况与静态图数据。
     * 复杂度：时间 O(K·V·(V+E)logV)，空间 O(K·V + V + E)。
     */
    std::vector<RouteCandidate> kShortestPaths(const std::string &start_id,
                                               const std::string &end_id,
                                               WeightType weight_type,
                                               int K) const;

    // ---- 动态路况（G4）：拥堵倍率与随机模拟 ----
    void setEdgeCongestion(const std::string &u, const std::string &v, double factor);
    double getEdgeCongestionFactor(const std::string &u, const std::string &v) const;
    void resetCongestion();
    void randomCongestion(int count);
    const std::unordered_map<std::string, double> &getAllCongestion() const;

    // 指定道路的封路 / 开通 / 修改通行时间（秒）
    void setEdgeBlocked(const std::string &u, const std::string &v, bool blocked);
    bool isEdgeBlocked(const std::string &u, const std::string &v) const;
    const std::unordered_set<std::string> &getBlockedEdges() const;
    void setEdgeTravelTime(const std::string &u, const std::string &v, double seconds);
    void clearEdgeTravelTime(const std::string &u, const std::string &v);
    double getEdgeTravelTimeOverride(const std::string &u, const std::string &v) const;
    const std::unordered_map<std::string, double> &getAllTravelTimeOverrides() const;
    void resetTraffic();

private:
    // 可骑行道路的时间折减系数：骑行时间按步行时间的 0.4 倍估算
    static constexpr double BIKE_TIME_FACTOR = 0.4;
    // Floyd 距离矩阵的「不可达」哨兵，足够大以避免与真实路径和相加溢出 double
    static constexpr double FLOYD_INF = 1e18;

    // 生成无向边规范化键 "small-large"，用于拥堵/封路/改时状态表统一寻址
    static std::string edgeKey(const std::string &a, const std::string &b);

    std::vector<Node> m_nodes;
    std::vector<Edge> m_edges;
    std::unordered_map<std::string, std::vector<std::string>> m_adjList;
    mutable std::unordered_map<std::string, double> m_congestion;
    mutable std::unordered_set<std::string> m_blocked;              // 封路边的规范化键
    mutable std::unordered_map<std::string, double> m_timeOverrides; // 指定边通行时间覆盖（秒）
};

#endif // GRAPH_H
