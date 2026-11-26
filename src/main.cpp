#include "benchmark.hpp"

#include <fstream>
#include <iostream>
#include <limits>
#include <omp.h>

namespace lp = ligraplus;
namespace {
void usage(std::ostream& out) {
    out << "Usage:\n"
        "  ligraplus encode INPUT ARCHIVE [CHUNK_EDGES]\n"
        "  ligraplus decode ARCHIVE OUTPUT\n"
        "  ligraplus validate INPUT ARCHIVE\n"
        "  ligraplus bfs csr|compressed INPUT SOURCE [THREADS] [DISTANCES.tsv]\n"
        "  ligraplus memory csr|compressed INPUT SOURCE THREADS\n"
        "  ligraplus benchmark INPUT SOURCE THREADS TRIALS OUTPUT.csv [CHUNK_EDGES ...]\n"
        "Use original vertex IDs for SOURCE. Chunk size 0 means whole adjacency lists.\n";
}

template<class T>
T number(const char* value, lp::Id minimum = 0, lp::Id maximum = std::numeric_limits<T>::max()) {
    const auto parsed = lp::parse_unsigned(value);
    if (parsed < minimum || parsed > maximum) throw std::invalid_argument("number out of range: " + std::string(value));
    return static_cast<T>(parsed);
}

void decode(const lp::Compressed& graph, const std::string& path) {
    std::ofstream output(path);
    if (!output) throw std::runtime_error("cannot create edge list: " + path);
    for (std::size_t v = 0; v < graph.ids().size(); ++v) {
        output << "v " << graph.ids()[v] << '\n';
        for (lp::Vertex c = 0; c < graph.chunks(v); ++c) {
            graph.visit_chunk(v, c, [&](lp::Vertex dst) {
                output << graph.ids()[v] << ' ' << graph.ids()[dst] << '\n';
            });
        }
    }
    output.close();
    if (!output) throw std::runtime_error("failed writing edge list: " + path);
}

void run_bfs(const char* mode, const char* input, lp::Id source, int threads, const char* distances,
    bool memory) {
    const auto walk = [&](const auto& graph, const auto& ids, lp::Offset graph_bytes) {
        const auto root = lp::find_vertex(ids, source);
        const auto start = lp::milliseconds();
        const auto result = lp::bfs(graph, root, threads);
        const auto elapsed = lp::milliseconds() - start;
        const auto stats = lp::summarize(result.distances);
        std::cout << "representation=" << mode << " source=" << source << " threads=" << result.threads
            << " reached=" << stats.reached << " levels=" << stats.levels << " bfs_ms=" << elapsed
            << " graph_bytes=" << graph_bytes << " bfs_aux_bytes=" << result.auxiliary_bytes;
        if (memory) std::cout << " process_peak_rss_bytes=" << lp::peak_rss_bytes();
        std::cout << '\n';
        if (distances) {
            std::ofstream output(distances);
            if (!output) throw std::runtime_error("cannot create distances file");
            output << "vertex\tdistance\n";
            for (std::size_t v = 0; v < ids.size(); ++v) {
                output << ids[v] << '\t' << result.distances[v] << '\n';
            }
            output.close();
            if (!output) throw std::runtime_error("failed writing distances");
        }
    };
    if (std::string(mode) == "csr") {
        lp::LoadStats stats;
        const auto graph = lp::load_graph(input, stats);
        walk(graph, graph.ids, graph.bytes());
    } else if (std::string(mode) == "compressed") {
        const auto graph = lp::Compressed::load(input);
        walk(graph, graph.ids(), graph.bytes().total());
    } else {
        throw std::invalid_argument("representation must be csr or compressed");
    }
}
}

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string(argv[1]) == "--help") {
            usage(std::cout);
            return 0;
        }
        const std::string command = argc > 1 ? argv[1] : "";
        if (command == "encode" && (argc == 4 || argc == 5)) {
            lp::LoadStats stats;
            const auto graph = lp::load_graph(argv[2], stats);
            const auto encoded = lp::Compressed::encode(graph, argc == 5 ? number<lp::Vertex>(argv[4]) : 0);
            encoded.save(argv[3]);
            std::cout << "encoded vertices=" << graph.ids.size() << " directed_edges=" << encoded.edges()
                << " removed_edges=" << stats.input_edges - encoded.edges() << " chunk=" << encoded.chunk_size()
                << " csr_bytes=" << graph.bytes() << " compressed_bytes=" << encoded.bytes().total() << '\n';
        } else if (command == "decode" && argc == 4) {
            decode(lp::Compressed::load(argv[2]), argv[3]);
            std::cout << "decoded normalized graph to " << argv[3] << '\n';
        } else if (command == "validate" && argc == 4) {
            lp::LoadStats stats;
            const auto graph = lp::load_graph(argv[2], stats);
            const auto archive = lp::Compressed::load(argv[3]);
            archive.validate_exact(graph);
            std::cout << "PASS: exact adjacency and original IDs for " << graph.ids.size() << " vertices and "
                << graph.neighbors.size() << " directed edges\n";
        } else if ((command == "bfs" && argc >= 5 && argc <= 7) || (command == "memory" && argc == 6)) {
            run_bfs(argv[2], argv[3], number<lp::Id>(argv[4]), argc >= 6 ? number<int>(argv[5], 1, 4096)
                : omp_get_max_threads(), argc == 7 ? argv[6] : nullptr, command == "memory");
        } else if (command == "benchmark" && argc >= 7) {
            std::vector<lp::Vertex> chunks;
            for (int i = 7; i < argc; ++i) chunks.push_back(number<lp::Vertex>(argv[i]));
            if (chunks.empty()) chunks = {0, 4096, 1024, 256, 128};
            std::ofstream output(argv[6]);
            if (!output) throw std::runtime_error("cannot create benchmark CSV");
            lp::benchmark(argv[2], number<lp::Id>(argv[3]), number<int>(argv[4], 1, 4096),
                number<int>(argv[5], 1, 100000), chunks, output);
            output.close();
            if (!output) throw std::runtime_error("failed closing benchmark CSV");
        } else {
            usage(std::cerr);
            return 2;
        }
    } catch (const std::exception& error) {
        std::cerr << "ligraplus: " << error.what() << '\n';
        return 1;
    }
}
