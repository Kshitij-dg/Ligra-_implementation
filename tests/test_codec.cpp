#include "codec.hpp"

#include <array>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>

using namespace ligraplus;

namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class Operation>
void rejects(Operation run) {
    try { run(); } catch (const std::exception&) { return; }
    throw std::runtime_error("malformed input was accepted");
}

Graph from_text(const std::string& text) {
    std::istringstream input(text);
    auto list = read_edges(input);
    normalize(list);
    return make_csr(std::move(list));
}

void test_varints() {
    const std::array<Offset, 13> values{0, 1, 126, 127, 128, 129, 16383, 16384,
        2097151, 2097152, Offset{1} << 32, Offset{1} << 63, std::numeric_limits<Offset>::max()};
    std::vector<Byte> bytes;
    for (auto value : values) append_varint(bytes, value);
    const auto* cur = bytes.data();
    for (auto value : values) check(read_varint(cur, bytes.data() + bytes.size()) == value, "varint differs");
    check(cur == bytes.data() + bytes.size(), "varint trailing bytes");
    std::vector<Byte> boundary;
    append_varint(boundary, 128);
    check(boundary == std::vector<Byte>{0x80, 0x01}, "unexpected byte order or continuation bit");
    for (const auto& malformed : {std::vector<Byte>{0x80}, std::vector<Byte>{0x81, 0},
             std::vector<Byte>(10, 0x80), std::vector<Byte>{128,128,128,128,128,128,128,128,128,2}}) {
        auto start = malformed.data();
        rejects([&] { read_varint(start, malformed.data() + malformed.size()); });
    }
}

void test_graph() {
    const auto graph = from_text("v 25\n65 12\n65 12\n12 65\n65 65\n"
        "18446744073709551615 65 # large ID\n77 77\n");
    check(graph.ids == std::vector<Id>{12, 25, 65, 77, std::numeric_limits<Id>::max()}, "mapping differs");
    check(graph.offsets == std::vector<Offset>{0, 1, 1, 2, 2, 3}, "offsets differ");
    check(graph.neighbors == std::vector<Vertex>{2, 0, 2}, "normalization or edge direction differs");
    const auto encoded = Compressed::encode(graph);
    encoded.validate_exact(graph);
    check(encoded.decode_all(graph.offsets, 4) == graph.neighbors, "whole graph decoding differs");
    rejects([&] { encoded.visit_chunk(1, 0, [](Vertex) {}); });
    rejects([&] { encoded.decode_all({0,1,0,2,2,3}, 1); });
    for (const char* text : {"3", "3 4 5", "-1 2", "18446744073709551616 2", "v x", "v 2 3"}) {
        rejects([&] { from_text(text); });
    }
    for (const auto* text : {"", "v 5\n"}) {
        const auto empty = from_text(text);
        const auto none = Compressed::encode(empty);
        none.validate_exact(empty);
        check(none.decode_all(empty.offsets, 1).empty(), "empty input decoded edges");
    }
}

void test_archive() {
    const std::string path = "build-codec-test.lpg";
    struct Cleanup {
        const std::string& path;
        ~Cleanup() { std::remove(path.c_str()); }
    } cleanup{path};
    const auto graph = from_text("0 1\n1 0\nv 10\n");
    const auto encoded = Compressed::encode(graph);
    encoded.save(path);
    Compressed::load(path).validate_exact(graph);
    {
        std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
        file.seekp(-1, std::ios::end);
        file.put(static_cast<char>(0x80));
    }
    rejects([&] { Compressed::load(path); });
    encoded.save(path);
    {
        std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
        file.seekp(15);
        file.put(static_cast<char>(0xff)); // forged vertex count
    }
    rejects([&] { Compressed::load(path); });
    {
        std::ofstream short_archive(path, std::ios::binary);
        short_archive << "LIGRAP01";
    }
    rejects([&] { Compressed::load(path); });
}

void test_chunks() {
    std::ostringstream text;
    for (Id target = 0; target < 9001; ++target) text << "20000 " << target << '\n';
    text << "v 10000\n0 20000\n";
    const auto graph = from_text(text.str());
    const auto hub = graph.vertex(20000);
    for (Vertex width : {0, 4096, 1024, 256, 128, 1}) {
        const auto archive = Compressed::encode(graph, width);
        archive.validate_exact(graph);
        check(archive.decode_all(graph.offsets, 4) == graph.neighbors, "parallel chunks differ");
        for (Vertex c = archive.chunks(hub); c-- > 0;) {
            auto index = graph.offsets[hub] + Offset{c} * width;
            const auto end = width ? std::min(index + width, graph.offsets[hub + 1]) : graph.offsets[hub + 1];
            archive.visit_chunk(hub, c, [&](Vertex neighbor) {
                check(index < end && graph.neighbors[index++] == neighbor, "independent chunk differs");
            });
            check(index == end, "chunk length differs");
        }
        const char* path = "build-chunks-test.lpg";
        struct Cleanup {
            const char* path;
            ~Cleanup() { std::remove(path); }
        } cleanup{path};
        archive.save(path);
        Compressed::load(path).validate_exact(graph);
        if (width) {
            // First entry in per-vertex chunk offsets must remain zero.
            std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
            file.seekp(48 + 20 * graph.ids.size() + 8);
            file.put(1);
            file.close();
            rejects([&] { Compressed::load(path); });
        }
    }
}
}

int main() {
    try {
        test_varints();
        test_graph();
        test_archive();
        test_chunks();
        std::cout << "PASS D1: byte boundaries, exact normalized adjacency, large IDs, and malformed input\n";
        std::cout << "PASS D3: six chunk widths, reverse-order chunk decoding, and invalid chunk offsets\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
