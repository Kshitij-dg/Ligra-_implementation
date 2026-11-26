#pragma once

#include "codec.hpp"

namespace ligraplus {
using Distance = std::int64_t;

struct BfsResult {
    std::vector<Distance> distances;
    Offset auxiliary_bytes = 0;
    int threads = 0;
};

struct BfsStats {
    Offset reached = 0;
    Offset levels = 0;
};

BfsResult bfs(const Graph& graph, Vertex source, int threads);
BfsResult bfs(const Compressed& graph, Vertex source, int threads);
std::vector<Distance> reference_bfs(const Graph& graph, Vertex source);
BfsStats summarize(const std::vector<Distance>& distances);
}
