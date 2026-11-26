CXX = g++
CPPFLAGS = -Iinclude
CXXFLAGS = -std=c++17 -O3 -g -fopenmp -Wall -Wextra -Wpedantic
LDFLAGS = -fopenmp
BUILD ?= build

ifeq ($(OS),Windows_NT)
EXT = .exe
endif
MKBUILD = mkdir -p "$(BUILD)"

CORE = $(BUILD)/graph.o $(BUILD)/codec.o
BFS = $(BUILD)/bfs.o

.PHONY: all test sanitize build-info
all: $(BUILD)/ligraplus$(EXT)

$(BUILD)/ligraplus$(EXT): $(CORE) $(BFS) $(BUILD)/benchmark.o $(BUILD)/main.o
	$(CXX) $^ $(LDFLAGS) -o $@

$(BUILD):
	$(MKBUILD)

$(BUILD)/%.o: src/%.cpp | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/test_codec$(EXT): tests/test_codec.cpp $(CORE) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -MF $@.d $(filter %.cpp %.o,$^) $(LDFLAGS) -o $@

$(BUILD)/test_bfs$(EXT): tests/test_bfs.cpp $(CORE) $(BFS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -MF $@.d $(filter %.cpp %.o,$^) $(LDFLAGS) -o $@

test: $(BUILD)/test_codec$(EXT) $(BUILD)/test_bfs$(EXT)
	./$(BUILD)/test_codec$(EXT)
	./$(BUILD)/test_bfs$(EXT)

sanitize:
	$(MAKE) BUILD=build-sanitize CXXFLAGS="-std=c++17 -O1 -g -fopenmp -Wall -Wextra -Wpedantic -fsanitize=address,undefined -fno-omit-frame-pointer" LDFLAGS="-fopenmp -fsanitize=address,undefined" test

build-info:
	@echo "$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS)"

-include $(wildcard $(BUILD)/*.d)
