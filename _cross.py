import json, math

with open(r"D:\qt.download\project\test\data\campus.json", "r", encoding="utf-8") as f:
    data = json.load(f)

nodes = {n["id"]: (n["x"], n["y"]) for n in data["nodes"]}
edges = [(e["u"], e["v"]) for e in data["edges"]]

def seg_intersect(p1, p2, p3, p4):
    def ccw(a, b, c): return (c[1]-a[1])*(b[0]-a[0]) > (b[1]-a[1])*(c[0]-a[0])
    return ccw(p1,p3,p4) != ccw(p2,p3,p4) and ccw(p1,p2,p3) != ccw(p1,p2,p4)

edge_list = [(nodes[a], nodes[b]) for a,b in edges]
cross_pairs = []
for i in range(len(edges)):
    for j in range(i+1, len(edges)):
        a, b = edges[i]; u, v = edges[j]
        if a==u or a==v or b==u or b==v: continue
        if seg_intersect(edge_list[i][0], edge_list[i][1], edge_list[j][0], edge_list[j][1]):
            cross_pairs.append((i, j, edges[i], edges[j]))

print(f"总交叉对: {len(cross_pairs)}")
print("\n所有交叉的边对:")
for i, j, e1, e2 in cross_pairs:
    d1 = round(math.hypot(nodes[e1[0]][0]-nodes[e1[1]][0], nodes[e1[0]][1]-nodes[e1[1]][1]))
    d2 = round(math.hypot(nodes[e2[0]][0]-nodes[e2[1]][0], nodes[e2[0]][1]-nodes[e2[1]][1]))
    print(f"  {e1[0]:>2}-{e1[1]:>2}({d1}m)  ⟷  {e2[0]:>2}-{e2[1]:>2}({d2}m)")
