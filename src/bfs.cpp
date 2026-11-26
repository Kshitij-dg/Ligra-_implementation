#include "bfs.hpp"

#include <array>
#include <atomic>
#include <memory>
#include <omp.h>

namespace ligraplus {
namespace {
constexpr std::size_t block_size = 128;

std::size_t vertex_count(const Graph& graph) { return graph.ids.size(); }
std::size_t vertex_count(const Compressed& graph) { return graph.ids().size(); }
Offset graph_bytes(const Graph& graph) { return graph.bytes(); }
Offset graph_bytes(const Compressed& graph) { return graph.bytes().total(); }
bool split_work(const Graph&) { return false; }
bool split_work(const Compressed& graph) { return graph.chunk_size() != 0; }
Vertex num_chunks(const Graph&, Vertex) { return 1; }
Vertex num_chunks(const Compressed& graph, Vertex v) { return graph.chunks(v); }

template<class Visitor>
void neighbors(const Graph& graph, Vertex v, Vertex, Visitor visit) {
    for (auto i = graph.offsets[v]; i < graph.offsets[v + 1]; ++i) visit(graph.neighbors[i]);
}

template<class Visitor>
void neighbors(const Compressed& graph, Vertex v, Vertex c, Visitor visit) {
    if (graph.degree(v)) graph.visit_chunk(v, c, visit);
}

template<class Representation>
BfsResult traverse(const Representation& graph, Vertex source, int threads) {
    const auto n = vertex_count(graph);
    if (source >= n || threads < 1) throw std::invalid_argument("invalid BFS source or thread count");
    const bool split = split_work(graph);
    const Offset frontier_bytes = n * 2 * sizeof(Vertex);
    const Offset prefix_bytes = split ? (n + 1) * sizeof(Offset) : 0;
    const Offset state_bytes = n * (sizeof(std::atomic<Distance>) + sizeof(Distance));
    const auto aux_for = [&](int team) {
        return frontier_bytes + prefix_bytes + state_bytes
            + Offset{block_size} * sizeof(Vertex) * static_cast<unsigned>(team)
            + sizeof(std::atomic<Offset>);
    };
    require_memory(graph_bytes(graph) + aux_for(threads));
    auto distances = std::make_unique<std::atomic<Distance>[]>(n);
    std::vector<Vertex> frontier(n), next(n);
    std::vector<Offset> prefix(split ? n + 1 : 0);
    BfsResult result;
    result.distances.resize(n);
    frontier[0] = source;
    Offset active = 1;
    std::atomic<Offset> next_size{0};
    Distance level = 0;
    int team = 1;
    #pragma omp parallel num_threads(threads)
    {
        std::array<Vertex, block_size> buffer;
        std::size_t used = 0;
        const auto flush = [&] {
            if (used) {
                const auto start = next_size.fetch_add(used, std::memory_order_relaxed);
                std::copy_n(buffer.data(), used, next.data() + start);
                used = 0;
            }
        };
        #pragma omp for schedule(static)
        for (std::int64_t i = 0; i < static_cast<std::int64_t>(n); ++i) {
            distances[i].store(i == source ? 0 : -1, std::memory_order_relaxed);
        }
        #pragma omp single
        team = omp_get_num_threads();
        while (active) {
            if (split) {
                #pragma omp single
                for (Offset i = 0; i < active; ++i) {
                    prefix[i + 1] = prefix[i] + num_chunks(graph, frontier[i]);
                }
            }
            const auto tasks = static_cast<std::int64_t>(split ? prefix[active] : active);
            #pragma omp for schedule(dynamic, 1) nowait
            for (std::int64_t task = 0; task < tasks; ++task) {
                Offset index = task;
                Vertex chunk = 0;
                if (split) {
                    index = std::upper_bound(prefix.begin(), prefix.begin() + active + 1,
                        static_cast<Offset>(task)) - prefix.begin() - 1;
                    chunk = static_cast<Vertex>(task - prefix[index]);
                }
                neighbors(graph, frontier[index], chunk, [&](Vertex v) {
                    Distance unseen = -1;
                    if (distances[v].load(std::memory_order_relaxed) == unseen
                        && distances[v].compare_exchange_strong(unseen, level + 1, std::memory_order_relaxed)) {
                        buffer[used++] = v;
                        if (used == buffer.size()) flush();
                    }
                });
            }
            flush();
            #pragma omp barrier
            #pragma omp single
            {
                active = next_size.exchange(0, std::memory_order_relaxed);
                frontier.swap(next);
                ++level;
            }
        }
        #pragma omp for schedule(static)
        for (std::int64_t i = 0; i < static_cast<std::int64_t>(n); ++i) {
            result.distances[i] = distances[i].load(std::memory_order_relaxed);
        }
    }
    result.threads = team;
    result.auxiliary_bytes = aux_for(team);
    return result;
}
}

BfsResult bfs(const Graph& graph, Vertex source, int threads) {
    return traverse(graph, source, threads);
}

BfsResult bfs(const Compressed& graph, Vertex source, int threads) {
    return traverse(graph, source, threads);
}

std::vector<Distance> reference_bfs(const Graph& graph, Vertex source) {
    if (source >= graph.ids.size()) throw std::invalid_argument("invalid BFS source");
    require_memory(graph.bytes() + graph.ids.size() * (sizeof(Distance) + sizeof(Vertex)));
    std::vector<Distance> distances(graph.ids.size(), -1);
    std::vector<Vertex> queue;
    queue.reserve(graph.ids.size());
    queue.push_back(source);
    distances[source] = 0;
    for (std::size_t head = 0; head < queue.size(); ++head) {
        const auto v = queue[head];
        for (auto i = graph.offsets[v]; i < graph.offsets[v + 1]; ++i) {
            const auto dst = graph.neighbors[i];
            if (distances[dst] == -1) {
                distances[dst] = distances[v] + 1;
                queue.push_back(dst);
            }
        }
    }
    return distances;
}

BfsStats summarize(const std::vector<Distance>& distances) {
    BfsStats result;
    for (auto distance : distances) {
        if (distance >= 0) {
            ++result.reached;
            result.levels = std::max(result.levels, static_cast<Offset>(distance) + 1);
        }
    }
    return result;
}
}
