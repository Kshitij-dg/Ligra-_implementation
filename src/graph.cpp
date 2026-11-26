#include "graph.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace ligraplus {
namespace {
template<class T>
void append(std::vector<T>& values, T value, Offset live_bytes) {
    if (values.size() == values.capacity()) {
        if (values.capacity() > values.max_size() / 2) {
            throw std::length_error("edge list exceeds supported size");
        }
        const auto capacity = std::max<std::size_t>(1, values.capacity() * 2);
        require_memory(live_bytes + capacity * sizeof(T));
        values.reserve(capacity);
    }
    values.push_back(value);
}
}

double milliseconds() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

Id parse_unsigned(const std::string& value) {
    Id number = 0;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), number);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size()) {
        throw std::runtime_error("invalid unsigned integer: " + value);
    }
    return number;
}

void require_memory(Offset bytes) {
    static const Offset limit = [] {
        const auto configured = std::getenv("LIGRAPLUS_MAX_BYTES");
        return configured ? parse_unsigned(configured) : Offset{2} * 1024 * 1024 * 1024;
    }();
    if (bytes > limit) {
        throw std::length_error("project allocation exceeds LIGRAPLUS_MAX_BYTES");
    }
}

Offset EdgeList::bytes() const {
    return ids.capacity() * sizeof(Id) + edges.capacity() * sizeof(Edge);
}

Offset Graph::bytes() const {
    return ids.capacity() * sizeof(Id) + offsets.capacity() * sizeof(Offset)
        + neighbors.capacity() * sizeof(Vertex);
}

Vertex find_vertex(const std::vector<Id>& ids, Id id) {
    const auto found = std::lower_bound(ids.begin(), ids.end(), id);
    if (found == ids.end() || *found != id) {
        throw std::runtime_error("unknown original vertex ID: " + std::to_string(id));
    }
    return static_cast<Vertex>(found - ids.begin());
}

Vertex Graph::vertex(Id id) const { return find_vertex(ids, id); }

EdgeList read_edges(std::istream& input) {
    EdgeList list;
    std::string line;
    Offset line_number = 0;
    while (std::getline(input, line)) {
        ++line_number;
        line.resize(line.find('#') == std::string::npos ? line.size() : line.find('#'));
        std::istringstream fields(line);
        std::string first, second, extra;
        if (!(fields >> first)) continue;
        try {
            if (!(fields >> second) || (fields >> extra)) {
                throw std::runtime_error("expected 'source target' or 'v vertex'");
            }
            if (first == "v") {
                append(list.ids, parse_unsigned(second), list.bytes());
            } else {
                const Edge edge{parse_unsigned(first), parse_unsigned(second)};
                append(list.edges, edge, list.bytes());
            }
        } catch (const std::runtime_error& error) {
            throw std::runtime_error("line " + std::to_string(line_number) + ": " + error.what());
        }
    }
    if (!input.eof()) throw std::runtime_error("failed reading edge list");
    return list;
}

void normalize(EdgeList& list) {
    if (list.edges.size() > (list.ids.max_size() - list.ids.size()) / 2) {
        throw std::length_error("vertex ID buffer exceeds supported size");
    }
    const auto count = list.ids.size() + 2 * list.edges.size();
    if (count > list.ids.capacity()) {
        require_memory(list.bytes() + count * sizeof(Id));
        list.ids.reserve(count);
    }
    for (const auto& edge : list.edges) {
        list.ids.push_back(edge.first);
        list.ids.push_back(edge.second);
    }
    std::sort(list.ids.begin(), list.ids.end());
    list.ids.erase(std::unique(list.ids.begin(), list.ids.end()), list.ids.end());
    if (list.ids.size() > std::numeric_limits<Vertex>::max()) {
        throw std::length_error("too many vertices for 32-bit ranks");
    }
    list.edges.erase(std::remove_if(list.edges.begin(), list.edges.end(),
        [](const Edge& edge) { return edge.first == edge.second; }), list.edges.end());
    std::sort(list.edges.begin(), list.edges.end());
    list.edges.erase(std::unique(list.edges.begin(), list.edges.end()), list.edges.end());
}

Graph make_csr(EdgeList list) {
    require_memory(list.bytes() + list.ids.size() * sizeof(Id)
        + (list.ids.size() + 1) * sizeof(Offset) + list.edges.size() * sizeof(Vertex));
    Graph graph;
    graph.ids.assign(list.ids.begin(), list.ids.end());
    graph.offsets.resize(graph.ids.size() + 1);
    graph.neighbors.reserve(list.edges.size());
    auto edge = list.edges.begin();
    for (std::size_t vertex = 0; vertex < graph.ids.size(); ++vertex) {
        while (edge != list.edges.end() && edge->first == graph.ids[vertex]) {
            graph.neighbors.push_back(graph.vertex(edge->second));
            ++edge;
        }
        graph.offsets[vertex + 1] = graph.neighbors.size();
    }
    return graph;
}

Graph load_graph(const std::string& path, LoadStats& stats) {
    const auto start = milliseconds();
    std::ifstream input(path);
    if (!input) throw std::runtime_error("cannot open graph: " + path);
    auto list = read_edges(input);
    const auto loaded = milliseconds();
    stats.input_edges = list.edges.size();
    const auto before = list.bytes();
    const auto id_growth = list.ids.size() + 2 * list.edges.size() > list.ids.capacity();
    const auto normalize_peak = before + (id_growth
        ? (list.ids.size() + 2 * list.edges.size()) * sizeof(Id) : 0);
    normalize(list);
    const auto normalized = milliseconds();
    stats.scratch_bytes = list.bytes();
    auto graph = make_csr(std::move(list));
    const auto built = milliseconds();
    stats.load_ms = loaded - start;
    stats.normalize_ms = normalized - loaded;
    stats.csr_ms = built - normalized;
    stats.peak_accounted_bytes = std::max(normalize_peak, stats.scratch_bytes + graph.bytes());
    return graph;
}
}
