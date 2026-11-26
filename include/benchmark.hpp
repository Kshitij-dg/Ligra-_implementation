#pragma once

#include "bfs.hpp"

namespace ligraplus {
void benchmark(const std::string& input, Id source, int threads, int trials,
    const std::vector<Vertex>& granularities, std::ostream& output);
Offset peak_rss_bytes();
}
