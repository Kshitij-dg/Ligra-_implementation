#include "bfs.hpp"

#include <iostream>
#include <sstream>

using namespace ligraplus;

int main() {
    try {
        std::istringstream input("3 6\n3 9\n6 12\n9 12\n12 3\n12 15\n24 9\nv 100\n");
        auto list = read_edges(input);
        normalize(list);
        const auto graph = make_csr(std::move(list));
        const auto compressed = Compressed::encode(graph);
        const std::vector<Distance> expected{0, 1, 1, 2, 3, -1, -1};
        if (reference_bfs(graph, graph.vertex(3)) != expected) {
            throw std::runtime_error("oracle disagrees with known distances");
        }
        for (int threads : {1, 2, 4}) {
            for (auto id : graph.ids) {
                const auto source = graph.vertex(id);
                const auto oracle = reference_bfs(graph, source);
                for (int repeat = 0; repeat < 4; ++repeat) {
                    if (bfs(graph, source, threads).distances != oracle
                        || bfs(compressed, source, threads).distances != oracle) {
                        throw std::runtime_error("BFS distance mismatch");
                    }
                }
            }
        }
        EdgeList hub;
        for (Id v = 1; v <= 16385; ++v) {
            hub.edges.emplace_back(0, v);
            hub.edges.emplace_back(v, 16386);
        }
        normalize(hub);
        const auto star = make_csr(std::move(hub));
        const auto oracle = reference_bfs(star, 0);
        if (bfs(star, 0, 4).distances != oracle) throw std::runtime_error("CSR hub mismatch");
        for (Vertex width : {0, 4096, 1024, 256, 128, 1}) {
            const auto archive = Compressed::encode(star, width);
            for (int repeat = 0; repeat < 4; ++repeat) {
                if (bfs(archive, 0, 4).distances != oracle) {
                    throw std::runtime_error("chunked hub BFS distance mismatch");
                }
            }
        }
        std::cout << "PASS D2: every source, directed reachability, competing discovery, and isolated vertices\n";
        std::cout << "PASS D3: hub BFS across six widths with competing discovery\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
