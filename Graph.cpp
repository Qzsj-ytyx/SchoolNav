#include "Graph.h"
#include <queue>
#include <limits>
#include <algorithm>
#include <set>
#include <cctype>
#include <ctime>
#include <cstdlib>
#include <random>

Graph::Graph() = default;
Graph::~Graph() = default;

/**
 * 向图中增加一个顶点（输入：node 含编号、名称、类别、简介与平面坐标；输出：无）。
 * 同时在邻接表中以 node.id 为键建立空邻接链表，保证后续 addEdge 与遍历安全。
 * 算法：vector 尾插 + unordered_map 查插；时间复杂度 O(1) 均摊，空间 O(1)。
 */
void Graph::addNode(const Node &node)
{
    m_nodes.push_back(node);
    if (m_adjList.find(node.id) == m_adjList.end())
    {
        m_adjList[node.id] = {};
    }
}

/**
 * 向图中增加一条无向道路（输入：edge 含两端编号、距离、步行秒数、骑行许可）。
 * 输出：无；邻接表两侧均追加对端编号，形成无向图结构。
 * 算法：vector 尾插 + 两次邻接表 push_back；时间复杂度 O(1) 均摊，空间 O(1)。
 * 注意：本函数不做端点合法性检查，校验统一由 validate() 完成。
 */
void Graph::addEdge(const Edge &edge)
{
    m_edges.push_back(edge);
    m_adjList[edge.u].push_back(edge.v);
    m_adjList[edge.v].push_back(edge.u);
}

/**
 * 按编号查询顶点（输入：id 地点编号；输出：命中返回 Node 常量指针，未命中返回 nullptr）。
 * 算法：顺序扫描 m_nodes；时间复杂度 O(V)，V 为顶点数，空间 O(1)。
 */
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

/**
 * 获取全部顶点只读引用（输入：无；输出：const vector<Node>&）。
 * 供 F2 地点查询、F4 矩阵表头、G1 地图绘制遍历使用；时间复杂度 O(1)。
 */
const std::vector<Node> &Graph::getNodes() const
{
    return m_nodes;
}

/**
 * 获取全部道路只读引用（输入：无；输出：const vector<Edge>&）。
 * 供 F1 校验、F4 Floyd 初始化、G1 道路绘制与 G4 路况展示使用；时间复杂度 O(1)。
 */
const std::vector<Edge> &Graph::getEdges() const
{
    return m_edges;
}

/**
 * 获取邻接表只读引用（输入：无；输出：编号到邻居编号列表的映射）。
 * Dijkstra 与图连通性分析的数据基础；时间复杂度 O(1)。
 */
const std::unordered_map<std::string, std::vector<std::string>> &Graph::getAdjList() const
{
    return m_adjList;
}

/**
 * 返回顶点总数（输入：无；输出：int，范围 >= 0）；时间复杂度 O(1)。
 * 用于 F1 数据概览与 F4 全源矩阵维度设定。
 */
int Graph::nodeCount() const
{
    return static_cast<int>(m_nodes.size());
}

/**
 * 返回道路总数（输入：无；输出：int，范围 >= 0）；时间复杂度 O(1)。
 * 用于 F1 数据概览与 G4 随机拥堵的抽样上界。
 */
int Graph::edgeCount() const
{
    return static_cast<int>(m_edges.size());
}

/**
 * 计算指定道路在给定权重类型下的当前权值。
 * 输入：u/v 为两端地点编号，weight_type 取 Distance（米）或 Time（秒）；
 * 输出：非负权值；道路不存在或被封路时返回 -1.0 表示不可通行。
 * 算法：线性查找边表 O(E)；Distance 为纯物理距离不受拥堵影响，
 * Time 优先取运行时改时覆盖值，否则取 walk_time ×(可骑行?0.4:1.0)，再乘拥堵系数。
 * space O(1)。
 */
double Graph::getEdgeWeight(const std::string &u,
                            const std::string &v,
                            WeightType weight_type) const
{
    // 封路边返回 -1，Dijkstra / Floyd 均跳过负权边，等价于施工不可通行
    if (isEdgeBlocked(u, v)) return -1.0;

    for (const auto &e : m_edges)
    {
        if ((e.u == u && e.v == v) || (e.u == v && e.v == u))
        {
            if (weight_type == WeightType::Distance)
            {
                // 物理距离不受拥堵影响，保证路径结果中的米数为真实距离
                return e.distance;
            }
            double cf = getEdgeCongestionFactor(u, v);
            double overrideT = getEdgeTravelTimeOverride(u, v);
            if (overrideT >= 0)
            {
                // 运行时显式改过的通行时间直接作为基础时间（秒），再叠加拥堵系数
                return overrideT * cf;
            }
            // 可骑行道路按骑行时间折减后再乘拥堵系数
            return e.walk_time * (e.bike_allowed ? BIKE_TIME_FACTOR : 1.0) * cf;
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
/**
 * F1 图数据校验：检查编号一致性与非负边权。
 * 输入：无；输出：校验通过返回 true 且 errorMsg 清空，否则返回 false 并写入明确中文错误。
 * 检查项：1) 节点编号非空且不重复；2) 每条边两端编号均存在于节点表；
 * 3) distance 与 walk_time 均非负（允许 0，但不允许负数）。
 * 算法：哈希表计数 O(V) + 边表扫描 O(E×线性查点 O(V))，最坏 O(E·V)；空间 O(V)。
 */
bool Graph::validate(std::string &errorMsg) const
{
/**
 * 校验第一步：统计每个节点编号出现次数，检测空编号与重复编号；时间复杂度 O(V)。
 */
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

/**
 * 校验第二步：逐边检查端点编号存在性与 distance/walk_time 非负性，错误时写入明确中文提示。
 */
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
/**
 * 将 ASCII 英文字母转为小写，用于大小写不敏感的名称检索。
 * 输入：原字符串副本；输出：小写字符串；时间复杂度 O(|s|)，空间 O(|s|)。
 */
static std::string toLower(std::string s)
{
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

/**
 * F2 名称模糊查询（输入：query 子串；输出：名称包含该子串的全部 Node 指针列表）。
 * 算法：逐顶点转小写后做子串匹配；时间复杂度 O(V·|name|)，空间 O(命中数)。
 * 中文按 UTF-8 字节序列匹配，连续汉字子串可直接命中。
 */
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
// F3: Dijkstra 单源最短路径
//   dist[v]  : 起点到 v 的当前已知最短权值（米或秒）
//   prev[v]  : 该最短路径上 v 的前驱节点，用于回溯完整路线
//   小顶堆 pq : 按 (当前距离, 节点编号) 排序，保证每次取出距离最小的顶点
// ------------------------------------------------------------------
/**
 * F3 单源最短路径（Dijkstra，手写二叉堆优先队列，禁用现成图算法库）。
 *
 * 【输入】
 *   start_id    : 起点地点编号（如 "1"），必须存在于 m_nodes；
 *   end_id      : 终点地点编号（如 "23"），必须存在于 m_nodes；
 *   weight_type : 边权口径，与 getEdgeWeight 对应：
 *                 - Distance：物理距离（米），不受拥堵影响；
 *                 - Time    ：通行时间（秒），含骑行折减 0.4、动态拥堵倍率、
 *                             指定边改时覆盖；
 *   path        : 输出参数，调用开始时清空，成功后写入 start→…→end 的编号序列。
 *
 * 【输出】
 *   起点到终点的最短权值（Distance 单位米 / Time 单位秒）；
 *   端点不存在或终点不可达时返回 -1.0，且 path 为空。
 *
 * 【算法步骤：贪心 + 边松弛】
 *   1) 初始化：所有顶点 dist = +∞，仅 dist[start_id] = 0；prev 为空；
 *      把 (0, start_id) 放入小顶堆作为搜索起点。
 *   2) 取堆顶：弹出当前 dist 最小的顶点 curId（此时它的最短路已确定）。
 *      - 过期条目过滤：同一顶点可能因多次松弛而重复入堆，若
 *        curDist > dist[curId]，说明堆中记录已被更新，直接丢弃；
 *      - 提前终止：若 curId == end_id，因边权非负，终点首次出堆即最优，
 *        无需继续扩展其余顶点。
 *   3) 松弛邻接边：遍历邻接表中 curId 的每个邻居 nxtId，读取边权 w：
 *        若 w < 0（封路或无此边），跳过，实现「施工不可通行」；
 *        否则计算经 curId 到达的新代价 newDist = dist[curId] + w，
 *        若 newDist < dist[nxtId]，则更新 dist[nxtId]、记录
 *        prev[nxtId] = curId，并将 (newDist, nxtId) 入堆等待后续扩展。
 *   4) 不可达判定：主循环结束后若 dist[end_id] 仍为 +∞，返回 -1.0。
 *   5) 路径重建：从 end_id 沿 prev 不断向前回溯到起点（起点无前驱），
 *      得到的是逆序路径，最后 reverse 成起点→终点的顺序。
 *
 * 【正确性要点】
 *   所有边权非负（距离 >= 0、时间 >= 0），因此任何未经扩展的路径只会更长，
 *   不会把已出堆顶点的 dist 变得更小；故每次出堆的顶点距离即全局最优。
 *   若存在负权边，贪心性质不成立，须改用 Bellman-Ford；本图非负权满足前提。
 *
 * 【与 G4 动态路况 / F4 Floyd 的关系】
 *   封路、拥堵与改时只改变 getEdgeWeight 的返回值，不改邻接表结构，
 *   因此路况变化后直接重跑本函数即可得到新的实时最优路径；
 *   F4 Floyd 一次求全源、本函数一次求单源，二者在 F4 面板中被逐一互验。
 *
 * 【复杂度】
 *   每个顶点松弛成功才会入堆，总入堆次数 <= E + 1，每次堆操作 O(log V)，
 *   每条边最多被扫描一次，故时间复杂度 O((V + E) log V)；
 *   dist / prev / 堆空间 O(V + E)。一次调用得到单源到全部顶点的最短路。
 */
double Graph::dijkstra(const std::string &start_id,
                       const std::string &end_id,
                       WeightType weight_type,
                       std::vector<std::string> &path) const
{
    // 输出参数先清空，保证不可达时不会残留上一次查询的旧路线
    path.clear();

    // 入口合法性检查：端点必须已经是图中的真实顶点
    if (getNode(start_id) == nullptr || getNode(end_id) == nullptr)
    {
        return -1.0;
    }

    const double INF = std::numeric_limits<double>::infinity();

    // dist：起点到各顶点的最优已知权值；prev：最优路径上的前驱节点
    std::unordered_map<std::string, double> dist;
    std::unordered_map<std::string, std::string> prev;

    // 第 1 步：全部初始化为 +∞，仅起点距离为 0（起点到自身不需经过任何边）
    for (const auto &node : m_nodes)
    {
        dist[node.id] = INF;
    }
    dist[start_id] = 0.0;

    using HeapPair = std::pair<double, std::string>;
    // 第 2 步：小顶堆存储 (当前距离, 节点编号)，std::greater 使最小距离在队首；
    // 同一顶点可能被多次松弛而留下过期条目，出堆时通过 curDist > dist[curId] 剔除；
    // 每次 push/pop 的堆调整代价为 O(log V)。
    std::priority_queue<HeapPair, std::vector<HeapPair>, std::greater<HeapPair>> pq;

    // 将起点作为第一个待扩展状态入堆，启动贪心搜索
    pq.emplace(0.0, start_id);

    while (!pq.empty())
    {
        // 取出当前距离最小的顶点：由于边权非负，它的 dist 已是最终最优值
        auto [curDist, curId] = pq.top();
        pq.pop();

        // 过期条目过滤：若堆中记录的距离大于该顶点的最新 dist，说明已被更优路径取代
        if (curDist > dist[curId])
        {
            continue;
        }

        // 提前终止：终点第一次从堆中弹出时即已求得最短距离，可省去剩余搜索
        if (curId == end_id)
        {
            break;
        }

        // 从邻接表取当前顶点的全部出边（无向图在 addEdge 时两侧均已登记）
        auto adjIt = m_adjList.find(curId);
        if (adjIt == m_adjList.end())
        {
            continue;
        }

        // 第 3 步：逐条松弛邻接边，尝试用「经 curId 中转」改进邻居的距离
        for (const auto &nxtId : adjIt->second)
        {
            // 按当前权重口径取边权；getEdgeWeight 对封路 / 不存在的边返回 -1
            double w = getEdgeWeight(curId, nxtId, weight_type);
            if (w < 0)
            {
                // 负数代表封路或边不存在，等价于道路封闭，直接跳过
                continue;
            }

            // 松弛公式：newDist = dist[curId] + w(curId, nxtId)
            double newDist = curDist + w;
            if (newDist < dist[nxtId])
            {
                // 发现更短路径：更新最优距离、记录前驱，并把新状态推入堆
                dist[nxtId] = newDist;
                prev[nxtId] = curId;
                pq.emplace(newDist, nxtId);
            }
        }
    }

    // 第 4 步：堆已耗尽但终点距离仍是 +∞，说明被封路或拓扑上不连通
    if (dist[end_id] == INF)
    {
        return -1.0;
    }

    // 第 5 步：沿 prev 从终点反向回溯至起点（起点在 prev 中无记录），得到逆序路径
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
    // 翻转为「起点 → … → 终点」的自然阅读顺序
    std::reverse(path.begin(), path.end());

    return dist[end_id];
}

// ------------------------------------------------------------------
// F4: Floyd 全源最短路径（动态规划）
//   状态定义 dist[i][j]：只允许前 k 个顶点作中转时，i → j 的最短权值
//   转移方程：dist[i][j] = min(dist[i][j], dist[i][k] + dist[k][j])
//   next[i][j] 记录 i → j 最短路径上的「下一跳」下标，供 O(V) 重建路径
// ------------------------------------------------------------------
/**
 * F4 全源最短路径（Floyd 三重循环动态规划，自行实现）。
 *
 * 【输入】
 *   weight_type : Distance（米）或 Time（秒）。与 Dijkstra 共用 getEdgeWeight，
 *                 因而同样自动反映封路（返回 -1 跳过）、动态拥堵倍率与指定边改时。
 *
 * 【输出】FloydResult 结构体：
 *   vertexCount      : 顶点数 V；
 *   idToIndex        : 地点编号 → 矩阵下标 [0, V-1] 的映射；
 *   indexToId        : 矩阵下标 → 地点编号，用于把路径下标还原成地点名；
 *   dist[i][j]       : i 到 j 的最短权值；>= FLOYD_INF(1e18) 表示不可达；
 *   next[i][j]       : i 到 j 最短路径上第一步要到达的顶点下标；-1 表示无通路。
 *   构建一次后即可 O(1) 查询任意两点最短权值，是 F4 距离矩阵表的数据源。
 *
 * 【算法思想：动态规划】
 *   1) 编号映射：把字符串编号压缩为连续整数下标，便于使用二维 vector 连续存储，
 *      缓存局部性优于邻接表，内层循环可顺序访问。
 *   2) 初始状态（相当于「不允许任何中转点」）：
 *      - dist[i][i] = 0：顶点到自身无需走路；
 *      - 其余 dist[i][j] = FLOYD_INF：先一律视为不可达；
 *      - 扫描全部边：无向图两侧同时写入直连边权 w，并令
 *        next[i][j] = j、next[j][i] = i（直连即直达下一跳）；
 *        若同两点有多条更短边，则取最小者（w < dist[iu][iv]）。
 *        封路边 w < 0 被跳过，等价于施工封闭。
 *   3) 状态转移（核心三重循环）：
 *      定义 dist_k[i][j] 为「仅允许下标 <= k 的顶点作为中间点」时的最短路。
 *      当允许引入新中转点 k 时，i → j 的最优解只有两种可能：
 *        (a) 不经过 k：仍为原 dist[i][j]；
 *        (b) 经过 k ：先 i → k，再 k → j，代价 dist[i][k] + dist[k][j]。
 *      于是转移方程为：
 *        dist[i][j] = min(dist[i][j], dist[i][k] + dist[k][j])
 *      若 dist[i][k] 或 dist[k][j] 为 INF，说明半程不通，剪枝跳过，
 *      同时避免 1e18 + 1e18 造成 double 精度失真。
 *      【为什么 k 必须在最外层】进入第 k 轮时，dist[i][k] 与 dist[k][j]
 *      已经包含了前 k 个中转点的最优结果，因此本轮松弛可安全组合出
 *      「允许前 k+1 个中转点」的最优解；k 轮结束后即得到全源最优解。
 *   4) next 表维护：若经由 k 使 dist[i][j] 变小，则从 i 出发的第一跳不变，
 *      仍等于 i → k 的第一跳，故 next[i][j] = next[i][k]。
 *      这样不必保存完整的前驱矩阵，仅用 O(V^2) 的下一跳表就能重建任意路径
 *      （具体重建过程见 floydQuery）。
 *
 * 【与 Dijkstra 的分工与对比】
 *   - Floyd 一次运行得出所有 V×V 点对的最短路，适合反复查询；
 *     但复杂度 O(V^3) 随顶点数立方增长，矩阵空间 O(V^2)。
 *   - Dijkstra 单次 O((V+E)logV) 得出单源结果，执行 V 次也可得全源；
 *     校园路网是典型的稀疏图（V=34、E=60），V 次 Dijkstra 通常更快。
 *   - 本程序在 F4 面板中用「构建 Floyd 全源距离表」缓存矩阵，并用
 *     「与 Dijkstra 互验」逐点对比对二者距离，保证两种实现结果一致；
 *     「耗时对比(15~50顶点)」按钮则实测两种全源口径的运行时间。
 *
 * 【复杂度】
 *   编号映射 O(V)，矩阵初始化 O(V^2)，读入直连边 O(E)，
 *   三重循环精确执行 V^3 次内层判断，故时间复杂度 O(V^3)；
 *   dist 与 next 两张 V×V 矩阵使空间复杂度为 O(V^2)。
 *   课程要求 15~50 顶点规模下可即时构建完成。
 */
FloydResult Graph::floyd(WeightType weight_type) const
{
    FloydResult res;
    res.vertexCount = static_cast<int>(m_nodes.size());
    res.indexToId.reserve(m_nodes.size());

    // 第 1 步：建立地点编号与矩阵下标的双向映射，把图压缩成 0..V-1 的连续索引
    for (size_t i = 0; i < m_nodes.size(); ++i)
    {
        res.idToIndex[m_nodes[i].id] = static_cast<int>(i);
        res.indexToId.push_back(m_nodes[i].id);
    }

    int V = res.vertexCount;
    // dist 全部置为不可达哨兵 FLOYD_INF；next 全部置 -1 表示暂无通路
    res.dist.assign(V, std::vector<double>(V, FLOYD_INF));
    res.next.assign(V, std::vector<int>(V, -1));

    // 自身到自身的距离为 0，且不需要中转点
    for (int i = 0; i < V; ++i)
    {
        res.dist[i][i] = 0.0;
    }

    // 第 2 步：把每条无向道路的直连边权填入矩阵（初始状态：不经过任何中转点）
    for (const auto &e : m_edges)
    {
        // 按距离 / 时间口径取当前权值；封路或无效边返回 -1，直接跳过
        double w = getEdgeWeight(e.u, e.v, weight_type);
        if (w < 0) continue;

        auto itU = res.idToIndex.find(e.u);
        auto itV = res.idToIndex.find(e.v);
        // 防御性检查：边端点若不在当前顶点表中则忽略（正常情况下 validate 已保证）
        if (itU == res.idToIndex.end() || itV == res.idToIndex.end()) continue;

        int iu = itU->second;
        int iv = itV->second;

        // 无向边两个方向都要写入；若存在更短的直连边则覆盖旧值
        if (w < res.dist[iu][iv])
        {
            res.dist[iu][iv] = w;
            res.dist[iv][iu] = w;
            // 直连路径的下一跳就是对端顶点本身
            res.next[iu][iv] = iv;
            res.next[iv][iu] = iu;
        }
    }

    // 第 3 步：动态规划主循环。k 必须位于最外层，表示「本轮新允许 k 作为中转点」；
    // 若 dist[i][k] 或 dist[k][j] 为 INF 则剪枝跳过；整体执行 V^3 次内层判断。
    for (int k = 0; k < V; ++k)
    {
        for (int i = 0; i < V; ++i)
        {
            // i 无法到达中转点 k，不可能经 k 改进任何路径
            if (res.dist[i][k] >= FLOYD_INF) continue;
            for (int j = 0; j < V; ++j)
            {
                // 中转点 k 无法到达 j，同样剪枝；也避免 INF+INF 溢出
                if (res.dist[k][j] >= FLOYD_INF) continue;
                // 转移方程：比较「不经过 k」与「i→k→j」两条路线
                double via = res.dist[i][k] + res.dist[k][j];
                if (via < res.dist[i][j])
                {
                    // 经由 k 更短：更新距离，并把下一跳继承为 i→k 的第一跳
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
/**
 * 基于已构建的 Floyd 结果查询两点间最短距离与路径（O(路径长度) ≤ O(V)）。
 *
 * 【输入】
 *   result   : 已由 Graph::floyd() 构建好的全源矩阵与 next 表（通常取自缓存）；
 *   start_id : 起点地点编号；
 *   end_id   : 终点地点编号；
 *   path     : 输出参数，先清空，再写入起点→…→终点的编号序列。
 *
 * 【输出】
 *   dist[si][ei] 的最短权值（米或秒，取决于构建 result 时的 weight_type）；
 *   编号不存在或 dist >= FLOYD_INF（不可达）时返回 -1.0。
 *
 * 【算法步骤】
 *   1) 用 idToIndex 把起终点编号换成矩阵下标 si / ei；任一不存在返回 -1.0。
 *   2) 直接读 dist[si][ei] 得到最短权值，无需任何重新计算（Floyd 的价值所在）；
 *      若 >= FLOYD_INF 说明不可达，返回 -1.0。
 *   3) 路径重建：先把起点压入 path；令 cur = si，反复取 nxt = next[cur][ei]
 *      （从当前位置走向终点 ei 的下一跳），把 indexToId[nxt] 追加到 path 并
 *      令 cur = nxt，直到 cur == ei；若中途 next 为 -1 则提前返回已得距离。
 *      由于每跳都严格向终点推进，最多 V-1 跳，故时间复杂度 O(V)。
 *
 * 【与 Dijkstra 路径输出的区别】
 *   Dijkstra 用 prev 前驱表「从终点反向回溯再反转」；
 *   Floyd 用 next 下一跳表「从起点正向逐跳追踪」，无需反转。
 */
double Graph::floydQuery(const FloydResult &result,
                         const std::string &start_id,
                         const std::string &end_id,
                         std::vector<std::string> &path) const
{
    // 清空输出路线，避免不可达分支残留历史查询结果
    path.clear();

    // 第 1 步：把字符串编号转换为矩阵下标，并防御非法编号
    auto itS = result.idToIndex.find(start_id);
    auto itE = result.idToIndex.find(end_id);
    if (itS == result.idToIndex.end() || itE == result.idToIndex.end())
    {
        return -1.0;
    }

    int si = itS->second;
    int ei = itE->second;

    // 第 2 步：最短权值已在矩阵中，O(1) 取出；不可达则直接返回 -1.0
    double d = result.dist[si][ei];
    if (d >= FLOYD_INF)
    {
        return -1.0;
    }

    // 第 3 步：沿 next 表正向追踪下一跳，重建完整路径
    path.push_back(start_id);
    int cur = si;
    while (cur != ei)
    {
        int nxt = result.next[cur][ei];
        // 正常情况下可达点一定存在下一跳；防御性退出，仍返回已查到的距离
        if (nxt < 0) return d;
        // 把下标还原为地点编号并推进到下一跳
        path.push_back(result.indexToId[nxt]);
        cur = nxt;
    }

    return d;
}

// ------------------------------------------------------------------
// G2 创新功能：K 条备选路线（Yen's K 短路，基于既有 Dijkstra 增量派生）
// ------------------------------------------------------------------
/**
 * G2 备选路线 Top-K（Yen's K 短路算法，自行实现，复用既有 Graph::dijkstra）。
 *
 * 【输入】
 *   start_id    : 起点地点编号；
 *   end_id      : 终点地点编号；
 *   weight_type : 候选排序口径，Time（默认，便于绕堵对比）或 Distance；
 *   K           : 希望得到的路线条数（<= 0 时返回空）。
 *
 * 【输出】
 *   std::vector<RouteCandidate>，按 cost 非递减排列；每条同时给出真实距离(米)、
 *   当前路况预计用时(秒)与拥堵边数，供用户在面板中逐条比较并点击高亮。
 *   端点不存在、起终点相同或仅存在不到 K 条可行路线时，返回实际可行的条数（可能为 0）。
 *
 * 【算法思想：Yen's K Shortest Paths】
 *   1) 第 1 条路线 A[0] 直接由 dijkstra(start, end, weight_type) 求得；
 *      若不可达则直接返回空列表。
 *   2) 维护全局候选池 B（初始为空）。对每条新确认的路线 A[k]，枚举其每个偏离点 i：
 *      - 固定前缀 root = A[k][0..i]，spurNode = root.back()；
 *      - 遍历所有已确认路线 A[h]，若 A[h] 的前缀与 root 完全相同，则临时封禁
 *        A[h] 在 i 处的「下一条边」(A[h][i], A[h][i+1])；
 *        这样从 spurNode 出发求出的后缀必然避开所有已确认路线在这一段的走法，
 *        从而保证产生的新路线与已确认路线不同；
 *      - 在当前（临时封禁后的）图上调用 dijkstra(spurNode, end, weight_type)
 *        求后缀 spur，拼接 root + spur[1:] 得到一条候选路线；
 *      - 立即解除本次临时封禁的边，恢复调用前的真实路况（含 G4 封路设置）；
 *      - 拒绝含重复顶点的路线（无向图上后缀可能回走前缀节点形成环/回头路）；
 *      - 候选按 path 与 A、B 去重后加入候选池 B。
 *   3) 每轮从候选池 B 中取出 cost 最小的一条加入已确认列表 A，并以它继续派生；
 *      重复直到凑满 K 条或 B 为空。由于每轮取的是全局最小候选，
 *      A 中路线严格按 cost 非递减排列，得到真正的前 K 短路线（而非逐轮局部最优）。
 *   4) 对最终每条路线统计 distance（Distance 权重之和）、
 *      travelTime（Time 权重之和）与 congestedEdges（拥堵系数 > 1.2 的边数）。
 *
 * 【与 G4 动态路况的关系】
 *   临时封禁只操作 mutable 的 m_blocked，且仅封禁原本未封路的边、用完立刻 erase，
 *   因此不会污染用户通过 G4 设置的封路/拥堵/改时状态；
 *   路况变化后立即重新调用即可得到反映新路况的备选方案。
 *
 * 【复杂度】
 *   每条已确认路线最多派生 V 次 Dijkstra，共 K 轮，
 *   时间复杂度 O(K·V·(V+E)logV)，空间复杂度 O(K·V + V + E)。
 *   校园图 V=34、E=60、K=3 时可瞬时完成。
 */
std::vector<RouteCandidate> Graph::kShortestPaths(const std::string &start_id,
                                                  const std::string &end_id,
                                                  WeightType weight_type,
                                                  int K) const
{
    std::vector<RouteCandidate> accepted;
    if (K <= 0 || start_id == end_id ||
        getNode(start_id) == nullptr || getNode(end_id) == nullptr)
    {
        return accepted;
    }

    // 统计一条完整路线在指定权重口径下的总权值；途中若遇封路或断边返回 -1
    auto pathCost = [&](const std::vector<std::string> &p) -> double {
        double sum = 0.0;
        for (size_t i = 1; i < p.size(); ++i)
        {
            double w = getEdgeWeight(p[i - 1], p[i], weight_type);
            if (w < 0) return -1.0;
            sum += w;
        }
        return sum;
    };

    // 将一条编号序列包装为展示用的 RouteCandidate，补齐距离/时间/拥堵段数指标
    auto makeCandidate = [&](const std::vector<std::string> &p, double cost) -> RouteCandidate {
        RouteCandidate rc;
        rc.path = p;
        rc.cost = cost;
        for (size_t i = 1; i < p.size(); ++i)
        {
            rc.distance += getEdgeWeight(p[i - 1], p[i], WeightType::Distance);
            rc.travelTime += getEdgeWeight(p[i - 1], p[i], WeightType::Time);
            if (getEdgeCongestionFactor(p[i - 1], p[i]) > 1.2)
            {
                ++rc.congestedEdges;
            }
        }
        return rc;
    };

    // 第 1 步：先用既有 Dijkstra 求出当前路况下的最优路线 A[0]
    std::vector<std::string> firstPath;
    double firstCost = dijkstra(start_id, end_id, weight_type, firstPath);
    if (firstCost < 0 || firstPath.empty()) return accepted;
    accepted.push_back(makeCandidate(firstPath, firstCost));

    // 候选比较器：总权值小的优先（相同权值按路径字典序稳定输出）
    auto lessCost = [](const RouteCandidate &a, const RouteCandidate &b) {
        if (std::abs(a.cost - b.cost) > 1e-9) return a.cost < b.cost;
        return a.path < b.path;
    };
    // 判断一条路径是否已存在于已确认列表或候选池中
    auto existsIn = [](const std::vector<RouteCandidate> &list,
                       const std::vector<std::string> &p) {
        for (const auto &c : list) if (c.path == p) return true;
        return false;
    };

    // 从给定路线派生新候选：枚举每个偏离点，临时封禁已确认路线分支后求绕行后缀
    auto deriveCandidates = [&](const std::vector<std::string> &prevPath,
                                const std::vector<RouteCandidate> &acc,
                                const std::vector<RouteCandidate> &pool) {
        std::vector<RouteCandidate> out;
        for (size_t i = 0; i + 1 < prevPath.size(); ++i)
        {
            std::vector<std::string> root(prevPath.begin(), prevPath.begin() + i + 1);

            // 临时封禁：所有已确认路线中与 root 重合之后的下一条边；
            // banned 记录本次封禁的边，求完后立即逐一恢复
            std::vector<std::pair<std::string, std::string>> banned;
            for (const auto &a : acc)
            {
                if (a.path.size() <= i + 1) continue;
                bool samePrefix = true;
                for (size_t t = 0; t <= i; ++t)
                {
                    if (a.path[t] != root[t]) { samePrefix = false; break; }
                }
                if (!samePrefix) continue;

                const std::string &u = a.path[i];
                const std::string &v = a.path[i + 1];
                // 只封禁原本未封路的边，避免把 G4 已封路边误恢复开通
                if (m_blocked.find(edgeKey(u, v)) == m_blocked.end())
                {
                    m_blocked.insert(edgeKey(u, v));
                    banned.emplace_back(u, v);
                }
            }

            // 在临时封禁后的图上求「偏离点 → 终点」的最短后缀
            std::vector<std::string> spur;
            double spurCost = dijkstra(root.back(), end_id, weight_type, spur);

            // 立即恢复临时封禁，保证后续迭代与调用者的路况状态完全一致
            for (const auto &e : banned)
            {
                m_blocked.erase(edgeKey(e.first, e.second));
            }

            if (spurCost < 0 || spur.empty()) continue;

            // 简单路径约束：无向图上后缀可能回走前缀已访问的顶点（形成环或走回头路），
            // 这类「走法」不是有效的最短路线，必须剔除。
            std::set<std::string> visited(root.begin(), root.end());
            bool hasCycle = false;
            for (size_t t = 1; t < spur.size(); ++t)  // spur[0] 即 root.back()，已从 t=1 起查
            {
                if (!visited.insert(spur[t]).second) { hasCycle = true; break; }
            }
            if (hasCycle) continue;

            // 拼接固定前缀与绕行后缀（跳过后缀第 0 个节点，避免重复偏离点）
            std::vector<std::string> total = root;
            for (size_t t = 1; t < spur.size(); ++t)
            {
                total.push_back(spur[t]);
            }

            // 与已确认路线、候选池及本轮新候选去重
            if (existsIn(acc, total) || existsIn(pool, total) || existsIn(out, total)) continue;

            double c = pathCost(total);
            if (c < 0) continue;
            out.push_back(makeCandidate(total, c));
        }
        return out;
    };

    // 第 2~3 步：维护全局候选池，每轮取全局最优候选加入结果并继续派生
    std::vector<RouteCandidate> pool = deriveCandidates(accepted[0].path, accepted, {});
    while (static_cast<int>(accepted.size()) < K && !pool.empty())
    {
        auto bestIt = std::min_element(pool.begin(), pool.end(), lessCost);
        RouteCandidate best = *bestIt;
        pool.erase(bestIt);
        accepted.push_back(best);

        auto more = deriveCandidates(best.path, accepted, pool);
        pool.insert(pool.end(), more.begin(), more.end());
    }

    return accepted;
}

// ------------------------------------------------------------------
// G4: 动态路况模拟
// ------------------------------------------------------------------
/**
 * 生成无向边的规范化键：将两端编号按字典序拼接为 "small-large"。
 * 输入：a/b 两端编号；输出：与传入顺序无关的唯一字符串键。
 * 用于拥堵、封路、改时状态表统一寻址；时间复杂度 O(|a|+|b|)。
 */
std::string Graph::edgeKey(const std::string &a, const std::string &b)
{
    if (a < b) return a + "-" + b;
    return b + "-" + a;
}

/**
 * G4 设置指定道路的拥堵系数（输入：u/v 端点编号，factor 倍率，>1 表示变慢）。
 * 输出：无；仅写入状态表，不修改原始 distance/walk_time 数据。
 * 算法：规范化边键后哈希表赋值；时间复杂度 O(|u|+|v|) 均摊。
 */
void Graph::setEdgeCongestion(const std::string &u, const std::string &v, double factor)
{
    m_congestion[edgeKey(u, v)] = factor;
}

/**
 * 查询指定道路当前拥堵系数（输入：u/v；输出：倍率，未设置时为 1.0）。
 * 算法：规范化键后哈希表查找；时间复杂度 O(|u|+|v|) 均摊。
 */
double Graph::getEdgeCongestionFactor(const std::string &u, const std::string &v) const
{
    auto it = m_congestion.find(edgeKey(u, v));
    if (it != m_congestion.end()) return it->second;
    return 1.0;
}

/**
 * 清空全部拥堵系数，恢复通畅（输入/输出：无）；时间复杂度 O(拥堵边数)。
 */
void Graph::resetCongestion()
{
    m_congestion.clear();
}

/**
 * G4 随机制造 count 条道路的拥堵（输入：count 边数；输出：无）。
 * 算法：用 mt19937 对边下标洗牌，取前 min(count, E) 条赋予 1.5~4.0 随机倍率。
 * 时间复杂度 O(E + count)，空间复杂度 O(E)。
 */
void Graph::randomCongestion(int count)
{
    if (m_edges.empty()) return;
    static bool seeded = false;
    if (!seeded) { std::srand(static_cast<unsigned>(std::time(nullptr))); seeded = true; }

/**
 * 随机拥堵倍率档位：1.5~4.0 表示行程时间延长到原来的对应倍数，
 * 洗牌后仅对抽中的边写状态表，不修改图静态字段。
 */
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

/**
 * 获取全部拥堵状态只读引用（输入：无；输出：边键到倍率的映射），供 G4 日志展示。
 */
const std::unordered_map<std::string, double> &Graph::getAllCongestion() const
{
    return m_congestion;
}

/**
 * G4 封路 / 开通指定道路（输入：u/v 端点编号，blocked=true 封路、false 开通；输出：无）。
 * 封路后 getEdgeWeight 返回 -1，Dijkstra/Floyd 自动绕行；若所有通路被封则返回不可达。
 * 算法：规范化键后 unordered_set 插入或删除；均摊 O(|u|+|v|)。
 */
void Graph::setEdgeBlocked(const std::string &u, const std::string &v, bool blocked)
{
    if (blocked) m_blocked.insert(edgeKey(u, v));
    else         m_blocked.erase(edgeKey(u, v));
}

/**
 * 查询道路是否封路（输入：u/v；输出：true 表示不可通行）；均摊 O(|u|+|v|)。
 */
bool Graph::isEdgeBlocked(const std::string &u, const std::string &v) const
{
    return m_blocked.find(edgeKey(u, v)) != m_blocked.end();
}

/**
 * 获取全部封路边键只读引用（输入：无；输出：封路边键集合），供 G4 日志与地图绘制使用。
 */
const std::unordered_set<std::string> &Graph::getBlockedEdges() const
{
    return m_blocked;
}

/**
 * G4 修改指定道路的通行时间（输入：u/v 端点编号，seconds 新的通行秒数；输出：无）。
 * 覆盖值直接作为 Time 权重基础值（不再乘骑行折减），仍叠加当前拥堵系数；
 * Distance 权重不受影响。算法：规范化键后哈希表写入，均摊 O(|u|+|v|)。
 */
void Graph::setEdgeTravelTime(const std::string &u, const std::string &v, double seconds)
{
    if (seconds >= 0) m_timeOverrides[edgeKey(u, v)] = seconds;
}

/**
 * 撤销指定道路的改时覆盖，恢复按 walk_time 与骑行折减计算；均摊 O(|u|+|v|)。
 */
void Graph::clearEdgeTravelTime(const std::string &u, const std::string &v)
{
    m_timeOverrides.erase(edgeKey(u, v));
}

/**
 * 查询指定道路的通行时间覆盖值（输入：u/v；输出：秒数，未改过时返回 -1.0）。
 */
double Graph::getEdgeTravelTimeOverride(const std::string &u, const std::string &v) const
{
    auto it = m_timeOverrides.find(edgeKey(u, v));
    return (it != m_timeOverrides.end()) ? it->second : -1.0;
}

/**
 * 获取全部改时覆盖只读引用（输入：无；输出：边键到秒数的映射），供 G4 日志展示。
 */
const std::unordered_map<std::string, double> &Graph::getAllTravelTimeOverrides() const
{
    return m_timeOverrides;
}

/**
 * G4 一键重置全部动态路况：清空拥堵系数、封路集合与通行时间覆盖。
 * 输入/输出：无；时间复杂度 O(状态项总数)，不影响 campus.json 静态数据。
 */
void Graph::resetTraffic()
{
    m_congestion.clear();
    m_blocked.clear();
    m_timeOverrides.clear();
}
