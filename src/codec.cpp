#include "codec.hpp"

#include <array>
#include <fstream>
#include <limits>

namespace ligraplus {
namespace {
constexpr std::array<char, 8> magic{'L','I','G','R','A','P','0','1'};
constexpr Offset header_bytes = 48;

std::uint64_t zigzag(Vertex source, Vertex target) {
    return target >= source ? Offset{2} * (target - source)
                            : Offset{2} * (source - target) - 1;
}

unsigned varint_size(std::uint64_t value) {
    unsigned bytes = 1;
    while ((value >>= 7) != 0) ++bytes;
    return bytes;
}

void write_number(std::ostream& output, Offset value, unsigned width = 8) {
    for (unsigned i = 0; i < width; ++i) {
        output.put(static_cast<char>(value & 255u));
        value >>= 8;
    }
}

Offset read_number(std::istream& input, unsigned width = 8) {
    Offset value = 0;
    for (unsigned i = 0; i < width; ++i) {
        const auto byte = input.get();
        if (byte == std::char_traits<char>::eof()) throw std::runtime_error("truncated archive");
        value |= static_cast<Offset>(byte) << (8 * i);
    }
    return value;
}

template<class T>
void write_array(std::ostream& output, const std::vector<T>& values) {
    for (const auto value : values) write_number(output, value, sizeof(T));
}

template<class T>
void read_array(std::istream& input, std::vector<T>& values, Offset count) {
    if (count > values.max_size()) throw std::length_error("archive array exceeds supported size");
    values.resize(static_cast<std::size_t>(count));
    for (auto& value : values) value = static_cast<T>(read_number(input, sizeof(T)));
}
}

void append_varint(std::vector<Byte>& bytes, std::uint64_t value) {
    while (value >= 128) {
        bytes.push_back(static_cast<Byte>((value & 127u) | 128u));
        value >>= 7;
    }
    bytes.push_back(static_cast<Byte>(value));
}

Compressed Compressed::encode(const Graph& graph, Vertex chunk_size) {
    Compressed compressed;
    compressed.chunk_size_ = chunk_size;
    compressed.edges_ = graph.neighbors.size();
    const Offset n = graph.ids.size();
    Offset chunks = 0;
    Offset bytes = 0;
    const auto each_chunk = [&](auto visit) {
        for (Offset v = 0; v < n; ++v) {
            const auto end = graph.offsets[v + 1];
            for (auto start = graph.offsets[v]; start < end;) {
                const auto stop = chunk_size ? std::min(end, start + chunk_size) : end;
                visit(static_cast<Vertex>(v), start, stop);
                start = stop;
            }
        }
    };
    const auto each_gap = [&](Vertex v, Offset start, Offset stop, auto visit) {
        visit(zigzag(v, graph.neighbors[start]));
        for (auto i = start + 1; i < stop; ++i) visit(graph.neighbors[i] - graph.neighbors[i - 1]);
    };
    each_chunk([&](Vertex v, Offset start, Offset stop) {
        ++chunks;
        each_gap(v, start, stop, [&](Offset gap) { bytes += varint_size(gap); });
    });
    const Offset chunk_metadata = chunk_size ? (n + chunks + 2) * sizeof(Offset) : 0;
    require_memory(graph.bytes() + n * sizeof(Id) + (n + 1) * sizeof(Offset)
        + n * sizeof(Vertex) + chunk_metadata + bytes);
    compressed.ids_ = graph.ids;
    compressed.vertex_bytes_.resize(n + 1);
    compressed.degrees_.resize(n);
    compressed.payload_.reserve(bytes);
    if (chunk_size) {
        compressed.vertex_chunks_.resize(n + 1);
        compressed.chunk_bytes_.reserve(chunks + 1);
    }

    for (Offset v = 0; v < n; ++v) {
        const auto degree = static_cast<Vertex>(graph.offsets[v + 1] - graph.offsets[v]);
        compressed.degrees_[v] = degree;
        if (chunk_size) {
            compressed.vertex_chunks_[v + 1] = compressed.vertex_chunks_[v]
                + chunk_count(degree, chunk_size);
        }
    }
    each_chunk([&](Vertex v, Offset start, Offset stop) {
        if (chunk_size) compressed.chunk_bytes_.push_back(compressed.payload_.size());
        each_gap(v, start, stop, [&](Offset gap) { append_varint(compressed.payload_, gap); });
        compressed.vertex_bytes_[v + 1] = compressed.payload_.size();
    });
    for (Offset v = 0; v < n; ++v) {
        if (!compressed.degrees_[v]) compressed.vertex_bytes_[v + 1] = compressed.vertex_bytes_[v];
    }
    if (chunk_size) compressed.chunk_bytes_.push_back(compressed.payload_.size());
    return compressed;
}

ByteCounts Compressed::bytes() const {
    return {payload_.capacity(), vertex_bytes_.capacity() * sizeof(Offset) + degrees_.capacity() * sizeof(Vertex),
        (vertex_chunks_.capacity() + chunk_bytes_.capacity()) * sizeof(Offset), ids_.capacity() * sizeof(Id)};
}

void Compressed::validate_exact(const Graph& graph) const {
    if (graph.ids != ids_ || graph.neighbors.size() != edges_) {
        throw std::runtime_error("vertex identities or edge count differ");
    }
    for (Offset v = 0; v < ids_.size(); ++v) {
        auto next = graph.offsets[v];
        const auto end = graph.offsets[v + 1];
        if (end - next != degrees_[v]) throw std::runtime_error("adjacency degree differs");
        for (Vertex c = 0; c < chunks(v); ++c) {
            visit_chunk(v, c, [&](Vertex neighbor) {
                if (next == end || neighbor != graph.neighbors[next++]) {
                    throw std::runtime_error("adjacency round trip differs");
                }
            });
        }
        if (next != end) throw std::runtime_error("adjacency round trip incomplete");
    }
}

std::vector<Vertex> Compressed::decode_all(const std::vector<Offset>& offsets, int threads) const {
    if (offsets.size() != ids_.size() + 1 || offsets.front() != 0 || offsets.back() != edges_) {
        throw std::invalid_argument("invalid decode output offsets");
    }
    for (Offset v = 0; v < ids_.size(); ++v) {
        if (offsets[v + 1] < offsets[v] || offsets[v + 1] - offsets[v] != degrees_[v]) {
            throw std::invalid_argument("invalid decode output degree");
        }
    }
    require_memory(bytes().total() + edges_ * sizeof(Vertex));
    std::vector<Vertex> result(edges_);
    const auto tasks = static_cast<std::int64_t>(chunk_size_ ? chunk_bytes_.size() - 1 : ids_.size());
    #pragma omp parallel for schedule(dynamic, 16) num_threads(threads)
    for (std::int64_t task = 0; task < tasks; ++task) {
        Vertex v = task;
        Vertex c = 0;
        if (chunk_size_) {
            v = static_cast<Vertex>(std::upper_bound(vertex_chunks_.begin(), vertex_chunks_.end(),
                static_cast<Offset>(task)) - vertex_chunks_.begin() - 1);
            c = static_cast<Vertex>(task - vertex_chunks_[v]);
        }
        if (degrees_[v]) {
            auto out = offsets[v] + Offset{c} * chunk_size_;
            visit_chunk(v, c, [&](Vertex neighbor) { result[out++] = neighbor; });
        }
    }
    return result;
}

void Compressed::save(const std::string& file) const {
    std::ofstream output(file, std::ios::binary);
    if (!output) throw std::runtime_error("cannot create archive: " + file);
    output.write(magic.data(), magic.size());
    write_number(output, ids_.size());
    write_number(output, edges_);
    write_number(output, chunk_size_);
    write_number(output, chunk_size_ ? chunk_bytes_.size() - 1 : 0);
    write_number(output, payload_.size());
    write_array(output, ids_);
    write_array(output, vertex_bytes_);
    write_array(output, degrees_);
    write_array(output, vertex_chunks_);
    write_array(output, chunk_bytes_);
    if (!payload_.empty()) {
        output.write(reinterpret_cast<const char*>(payload_.data()), payload_.size());
    }
    output.close();
    if (!output) throw std::runtime_error("failed writing archive: " + file);
}

Compressed Compressed::load(const std::string& file) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    if (!input) throw std::runtime_error("cannot open archive: " + file);
    const auto length = input.tellg();
    if (length < static_cast<std::streamoff>(header_bytes)) throw std::runtime_error("short archive");
    input.seekg(0);
    std::array<char, magic.size()> signature{};
    input.read(signature.data(), signature.size());
    if (signature != magic) throw std::runtime_error("unknown archive signature");
    const auto n = read_number(input);
    const auto edges = read_number(input);
    const auto size = read_number(input);
    const auto chunks = read_number(input);
    const auto bytes = read_number(input);
    if (n > std::numeric_limits<Vertex>::max() || size > std::numeric_limits<Vertex>::max()
        || edges > bytes || chunks > edges || (!size && chunks)) {
        throw std::runtime_error("invalid archive counts");
    }
    auto remaining = static_cast<Offset>(length) - header_bytes;
    const auto take = [&](Offset count, Offset width) {
        if (count > remaining / width) throw std::runtime_error("archive counts exceed file size");
        remaining -= count * width;
    };
    take(n, sizeof(Id));
    take(n + 1, sizeof(Offset));
    take(n, sizeof(Vertex));
    if (size) {
        take(n + 1, sizeof(Offset));
        take(chunks + 1, sizeof(Offset));
    }
    if (bytes != remaining) throw std::runtime_error("incorrect archive payload length");
    require_memory(static_cast<Offset>(length) - header_bytes);
    Compressed compressed;
    compressed.edges_ = edges;
    compressed.chunk_size_ = static_cast<Vertex>(size);
    read_array(input, compressed.ids_, n);
    read_array(input, compressed.vertex_bytes_, n + 1);
    read_array(input, compressed.degrees_, n);
    if (size) {
        read_array(input, compressed.vertex_chunks_, n + 1);
        read_array(input, compressed.chunk_bytes_, chunks + 1);
    }
    if (bytes > compressed.payload_.max_size()) throw std::length_error("payload too large");
    compressed.payload_.resize(bytes);
    if (bytes) input.read(reinterpret_cast<char*>(compressed.payload_.data()), bytes);
    if (!input) throw std::runtime_error("truncated archive payload");
    compressed.validate_archive();
    return compressed;
}

void Compressed::validate_archive() const {
    const auto check_offsets = [](const auto& offsets, Offset end) {
        if (offsets.front() || offsets.back() != end || !std::is_sorted(offsets.begin(), offsets.end())) {
            throw std::runtime_error("invalid archive offsets");
        }
    };
    if (!std::is_sorted(ids_.begin(), ids_.end()) || std::adjacent_find(ids_.begin(), ids_.end()) != ids_.end()) {
        throw std::runtime_error("invalid vertex ID mapping");
    }
    check_offsets(vertex_bytes_, payload_.size());
    if (chunk_size_) {
        check_offsets(vertex_chunks_, chunk_bytes_.size() - 1);
        check_offsets(chunk_bytes_, payload_.size());
    }
    Offset edges = 0;
    for (Offset v = 0; v < ids_.size(); ++v) {
        const auto begin = vertex_bytes_[v], end = vertex_bytes_[v + 1];
        if (degrees_[v] > end - begin || (!degrees_[v] && begin != end)) {
            throw std::runtime_error("invalid degree or byte range");
        }
        edges += degrees_[v];
        if (chunk_size_) {
            const auto first = vertex_chunks_[v], last = vertex_chunks_[v + 1];
            if (last - first != chunks(v) || chunk_bytes_[first] != begin || chunk_bytes_[last] != end) {
                throw std::runtime_error("invalid vertex chunk ranges");
            }
        }
        Vertex last = 0;
        bool first = true;
        for (Vertex c = 0; c < chunks(v); ++c) {
            visit_chunk(v, c, [&](Vertex neighbor) {
                if (neighbor == v || (!first && neighbor <= last)) {
                    throw std::runtime_error("archive adjacency is not normalized");
                }
                first = false;
                last = neighbor;
            });
        }
    }
    if (edges != edges_) throw std::runtime_error("incorrect archive edge count");
}
}
