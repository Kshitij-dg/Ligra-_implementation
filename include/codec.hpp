#pragma once

#include "graph.hpp"

#include <algorithm>
#include <stdexcept>

namespace ligraplus {
using Byte = std::uint8_t;

void append_varint(std::vector<Byte>& bytes, std::uint64_t value);
inline std::uint64_t read_varint(const Byte*& next, const Byte* end) {
    std::uint64_t result = 0;
    for (unsigned shift = 0; shift <= 63; shift += 7) {
        if (next == end) throw std::runtime_error("truncated variable-byte integer");
        const auto byte = *next++;
        const auto bits = byte & 127u;
        if (shift == 63 && byte > 1) throw std::runtime_error("variable-byte overflow");
        result |= std::uint64_t{bits} << shift;
        if (byte < 128) {
            if (shift && !bits) throw std::runtime_error("noncanonical variable-byte integer");
            return result;
        }
    }
    throw std::runtime_error("variable-byte overflow");
}

struct ByteCounts {
    Offset payload;
    Offset vertices;
    Offset chunks;
    Offset mapping;
    Offset total() const { return payload + vertices + chunks + mapping; }
};

class Compressed {
public:
    static Compressed encode(const Graph& graph, Vertex chunk_size = 0);
    static Compressed load(const std::string& file);
    void save(const std::string& file) const;

    const std::vector<Id>& ids() const { return ids_; }
    Vertex degree(Vertex vertex) const { return degrees_[vertex]; }
    Vertex chunk_size() const { return chunk_size_; }
    Offset edges() const { return edges_; }
    ByteCounts bytes() const;
    Vertex chunks(Vertex vertex) const {
        return chunk_count(degrees_[vertex], chunk_size_);
    }

    template<class Visitor>
    void visit_chunk(Vertex vertex, Vertex index, Visitor visitor) const {
        if (vertex >= ids_.size() || index >= chunks(vertex)) {
            throw std::out_of_range("invalid adjacency chunk");
        }
        const auto first = Offset{index} * chunk_size_;
        const auto count = chunk_size_
            ? std::min<Offset>(chunk_size_, degrees_[vertex] - first) : degrees_[vertex];
        const auto slot = chunk_size_ ? vertex_chunks_[vertex] + index : vertex;
        const auto& offsets = chunk_size_ ? chunk_bytes_ : vertex_bytes_;
        const auto* cursor = payload_.data() + offsets[slot];
        const auto* end = payload_.data() + offsets[slot + 1];
        const auto encoded = read_varint(cursor, end);
        const auto magnitude = (encoded >> 1) + (encoded & 1u);
        const bool negative = (encoded & 1u) != 0;
        if (magnitude > (negative ? vertex : ids_.size() - 1 - vertex)) {
            throw std::runtime_error("first neighbor outside vertex range");
        }
        Offset neighbor = negative ? vertex - magnitude : vertex + magnitude;
        visitor(static_cast<Vertex>(neighbor));
        for (Offset i = 1; i < count; ++i) {
            const auto gap = read_varint(cursor, end);
            if (!gap || gap > ids_.size() - 1 - neighbor) {
                throw std::runtime_error("invalid positive neighbor gap");
            }
            neighbor += gap;
            visitor(static_cast<Vertex>(neighbor));
        }
        if (cursor != end) throw std::runtime_error("trailing adjacency bytes");
    }

    std::vector<Vertex> decode_all(const std::vector<Offset>& offsets, int threads) const;
    void validate_exact(const Graph& graph) const;

private:
    static Vertex chunk_count(Vertex degree, Vertex size) {
        return degree ? (size ? 1 + (degree - 1) / size : 1) : 0;
    }
    void validate_archive() const;

    Vertex chunk_size_ = 0;
    Offset edges_ = 0;
    std::vector<Id> ids_;
    std::vector<Offset> vertex_bytes_;
    std::vector<Vertex> degrees_;
    std::vector<Offset> vertex_chunks_;
    std::vector<Offset> chunk_bytes_;
    std::vector<Byte> payload_;
};
}
