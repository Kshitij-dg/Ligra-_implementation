#pragma once

#include <cstdint>
#include <iosfwd>
#include <string>
#include <utility>
#include <vector>

namespace ligraplus {
using Id = std::uint64_t;
using Vertex = std::uint32_t;
using Offset = std::uint64_t;
using Edge = std::pair<Id, Id>;

struct EdgeList {
    std::vector<Id> ids;
    std::vector<Edge> edges;
    Offset bytes() const;
};

struct Graph {
    std::vector<Id> ids;
    std::vector<Offset> offsets;
    std::vector<Vertex> neighbors;

    Offset bytes() const;
    Vertex vertex(Id id) const;
};

struct LoadStats {
    double load_ms = 0;
    double normalize_ms = 0;
    double csr_ms = 0;
    Offset input_edges = 0;
    Offset scratch_bytes = 0;
    Offset peak_accounted_bytes = 0;
};

void require_memory(Offset bytes);
EdgeList read_edges(std::istream& input);
void normalize(EdgeList& list);
Graph make_csr(EdgeList list);
Graph load_graph(const std::string& path, LoadStats& stats);
double milliseconds();
Id parse_unsigned(const std::string& value);
Vertex find_vertex(const std::vector<Id>& ids, Id id);
}
