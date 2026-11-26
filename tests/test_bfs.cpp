#include "bfs.hpp"

#include <iostream>
#include <omp.h>
#include <sstream>

using namespace ligraplus;

int main(int argc, char** argv) {
    try {
        const auto max_threads = argc == 2 ? parse_unsigned(argv[1]) : 4;
        if (argc > 2 || max_threads < 1 || max_threads > 8) throw std::invalid_argument("expected 1–8 threads");
        omp_set_dynamic(0);
        const auto check = [](const BfsResult& result, const auto& oracle, int threads) {
            if (result.threads != threads || result.distances != oracle) {
                throw std::runtime_error("BFS distances or actual team mismatch");
            }
        };
        std::istringstream input("3 6\n3 9\n6 12\n9 12\n12 3\n12 15\n24 9\nv 100\n");
        auto list = read_edges(input);
        normalize(list);
        const auto graph = make_csr(std::move(list));
        const auto compressed = Compressed::encode(graph);
        const std::vector<Distance> expected{0, 1, 1, 2, 3, -1, -1};
        if (reference_bfs(graph, graph.vertex(3)) != expected) {
            throw std::runtime_error("oracle disagrees with known distances");
        }
        for (int threads = 1; threads <= static_cast<int>(max_threads); threads *= 2) {
            for (auto id : graph.ids) {
                const auto source = graph.vertex(id);
                const auto oracle = reference_bfs(graph, source);
                for (int repeat = 0; repeat < 4; ++repeat) {
                    check(bfs(graph, source, threads), oracle, threads);
                    check(bfs(compressed, source, threads), oracle, threads);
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
        for (Vertex width : {0, 4096, 1024, 256, 128, 1}) {
            const auto archive = Compressed::encode(star, width);
            for (int threads = 1; threads <= static_cast<int>(max_threads); threads *= 2) {
                check(bfs(star, 0, threads), oracle, threads);
                for (int repeat = 0; repeat < 4; ++repeat) {
                    check(bfs(archive, 0, threads), oracle, threads);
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
