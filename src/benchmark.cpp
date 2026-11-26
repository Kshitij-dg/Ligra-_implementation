#include "benchmark.hpp"

#include <iomanip>
#include <ostream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#elif defined(__linux__) || defined(__APPLE__)
#include <sys/resource.h>
#endif

namespace ligraplus {
Offset peak_rss_bytes() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS info{};
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), &info, sizeof(info))) return info.PeakWorkingSetSize;
#elif defined(__linux__) || defined(__APPLE__)
    rusage info{};
    if (getrusage(RUSAGE_SELF, &info) == 0) {
#ifdef __APPLE__
        return info.ru_maxrss;
#else
        return static_cast<Offset>(info.ru_maxrss) * 1024;
#endif
    }
#endif
    return 0;
}

void benchmark(const std::string& input, Id source, int threads, int trials,
    const std::vector<Vertex>& granularities, std::ostream& output) {
    LoadStats stats;
    const auto graph = load_graph(input, stats);
    const auto start_vertex = graph.vertex(source);
    const auto oracle = reference_bfs(graph, start_vertex);
    const auto reached = summarize(oracle);
    const auto label = input.substr(input.find_last_of("/\\") + 1);
    if (label.find_first_of(",\"\r\n") != std::string::npos) {
        throw std::invalid_argument("benchmark input filename contains a CSV separator");
    }
    const auto n = graph.ids.size();
    const auto m = graph.neighbors.size();
    const auto check = [&](const BfsResult& result) {
        if (result.threads != threads) throw std::runtime_error("OpenMP team differs from requested threads");
        if (result.distances != oracle) throw std::runtime_error("distance arrays differ from serial BFS");
    };

    output << "dataset,source,threads,chunk,trial,vertices,input_edges,edges,reached,levels,"
        "load_ms,normalize_ms,csr_build_ms,encode_ms,decode_ms,csr_bfs_ms,compressed_bfs_ms,"
        "csr_pipeline_ms,compressed_pipeline_ms,compressed_decode_pipeline_ms,csr_bytes,payload_bytes,vertex_bytes,chunk_bytes,"
        "mapping_bytes,compressed_bytes,restart_payload_delta_bytes,csr_aux_bytes,compressed_aux_bytes,"
        "decode_output_bytes,preprocess_scratch_bytes,preprocess_peak_bytes,verification_bytes,"
        "combined_accounted_peak_bytes,combined_peak_rss_bytes\n" << std::fixed << std::setprecision(6);
    const auto whole_payload = Compressed::encode(graph).bytes().payload;
    const auto preprocess_ms = stats.load_ms + stats.normalize_ms + stats.csr_ms;
    for (auto chunk_size : granularities) {
        for (int trial = 0; trial <= trials; ++trial) {
            auto start = milliseconds();
            const auto compressed = Compressed::encode(graph, chunk_size);
            const double encode_ms = milliseconds() - start;
            const auto sizes = compressed.bytes();
            const auto resident = graph.bytes() + sizes.total() + oracle.capacity() * sizeof(Distance);
            compressed.validate_exact(graph);
            Offset decode_output = 0;
            double decode_ms = 0;
            {
                require_memory(resident + m * sizeof(Vertex));
                start = milliseconds();
                const auto decoded = compressed.decode_all(graph.offsets, threads);
                decode_ms = milliseconds() - start;
                decode_output = decoded.capacity() * sizeof(Vertex);
                if (decoded != graph.neighbors) throw std::runtime_error("parallel decode differs from CSR");
            }
            double csr_ms = 0, comp_ms = 0;
            Offset csr_aux = 0, comp_aux = 0;
            const auto run = [&](const auto& representation, double& elapsed, Offset& working, bool chunked) {
                // Allow for verification and the second representation outside the traversal's own budget.
                require_memory(resident + n * 32 + (chunked ? (n + 1) * 8 : 0)
                    + Offset{512} * threads + sizeof(Offset));
                start = milliseconds();
                const auto result = bfs(representation, start_vertex, threads);
                elapsed = milliseconds() - start;
                working = result.auxiliary_bytes;
                check(result);
            };
            if (trial % 2) {
                run(compressed, comp_ms, comp_aux, chunk_size != 0);
                run(graph, csr_ms, csr_aux, false);
            } else {
                run(graph, csr_ms, csr_aux, false);
                run(compressed, comp_ms, comp_aux, chunk_size != 0);
            }
            if (!trial) continue; // Warm-up exercises the complete path without recording a sample.
            const auto combined = std::max(stats.peak_accounted_bytes,
                resident + std::max({decode_output, csr_aux, comp_aux}));
            output << label << ',' << source << ',' << threads << ',' << chunk_size << ',' << trial << ','
                << n << ',' << stats.input_edges << ',' << m << ',' << reached.reached << ',' << reached.levels << ','
                << stats.load_ms << ',' << stats.normalize_ms << ',' << stats.csr_ms << ',' << encode_ms << ','
                << decode_ms << ',' << csr_ms << ',' << comp_ms << ','
                << preprocess_ms + csr_ms << ',' << preprocess_ms + encode_ms + comp_ms << ','
                << preprocess_ms + encode_ms + decode_ms << ',' << graph.bytes() << ',' << sizes.payload << ','
                << sizes.vertices << ',' << sizes.chunks << ',' << sizes.mapping << ',' << sizes.total() << ','
                << static_cast<std::int64_t>(sizes.payload) - static_cast<std::int64_t>(whole_payload) << ','
                << csr_aux << ',' << comp_aux << ',' << decode_output << ',' << stats.scratch_bytes << ','
                << stats.peak_accounted_bytes << ',' << oracle.capacity() * sizeof(Distance) << ',' << combined << ','
                << peak_rss_bytes() << '\n';
        }
    }
    if (!output) throw std::runtime_error("failed writing benchmark CSV");
}
}
