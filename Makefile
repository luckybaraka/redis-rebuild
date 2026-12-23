CXX      ?= g++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -Werror -O2 -g
LDFLAGS  ?=

BUILD := build

# Shared code linked into both binaries and the tests.
LIB_OBJS := $(BUILD)/net.o $(BUILD)/protocol.o

.PHONY: all test unit integration asan clean

all: $(BUILD)/server $(BUILD)/client

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/%.o: src/%.cpp $(wildcard src/*.h) | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/server: $(BUILD)/server.o $(LIB_OBJS)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

$(BUILD)/client: $(BUILD)/client.o $(LIB_OBJS)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

clean:
	rm -rf $(BUILD)

# Tests

TESTS := $(patsubst tests/%.cpp,$(BUILD)/%,$(wildcard tests/test_*.cpp))

$(BUILD)/test_%: tests/test_%.cpp tests/check.h $(LIB_OBJS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -Isrc $< $(LIB_OBJS) -o $@ $(LDFLAGS) -lpthread

unit: $(TESTS)
	@for t in $(TESTS); do echo "== $$t"; ./$$t || exit 1; done

integration: all
	./tests/integration.sh

test: unit integration
