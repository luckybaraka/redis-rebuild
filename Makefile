CXX      ?= g++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -Werror -O2 -g -pthread
LDFLAGS  ?= -pthread

BUILD := build

# Shared code linked into both binaries and the tests.
LIB_OBJS := $(BUILD)/thread_pool.o $(BUILD)/buffer.o $(BUILD)/commands.o $(BUILD)/hashtable.o $(BUILD)/net.o $(BUILD)/protocol.o $(BUILD)/conn.o $(BUILD)/serialize.o $(BUILD)/format.o $(BUILD)/avl.o $(BUILD)/zset.o $(BUILD)/heap.o

.PHONY: all test unit integration asan tsan bench clean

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
	rm -rf build build-asan build-tsan

# Tests

TESTS := $(patsubst tests/%.cpp,$(BUILD)/%,$(wildcard tests/test_*.cpp))

$(BUILD)/test_%: tests/test_%.cpp $(wildcard tests/*.h) $(LIB_OBJS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -Isrc $< $(LIB_OBJS) -o $@ $(LDFLAGS)

unit: $(TESTS) all
	@for t in $(TESTS); do echo "== $$t"; SERVER_BIN=$(BUILD)/server ./$$t || exit 1; done

integration: all
	BIN=$(BUILD) ./tests/integration.sh

test: unit integration

# Same tests, built with AddressSanitizer and UBSan in a separate folder.
asan:
	$(MAKE) test BUILD=build-asan \
		CXXFLAGS="-std=c++17 -Wall -Wextra -Werror -O1 -g -pthread -fsanitize=address,undefined -fno-omit-frame-pointer" \
		LDFLAGS="-pthread -fsanitize=address,undefined"

# Unit tests built with ThreadSanitizer, for the code that runs on worker
# threads. TSan cannot share a build with ASan. Newer kernels randomize
# memory layout more than TSan expects, so the tests run with ASLR turned
# off for that process only. halt_on_error makes a server started by a
# test exit on the first race, which the test notices, since its report
# goes to a pipe nobody reads.
tsan:
	$(MAKE) $(patsubst tests/%.cpp,build-tsan/%,$(wildcard tests/test_*.cpp)) build-tsan/server BUILD=build-tsan \
		CXXFLAGS="-std=c++17 -Wall -Wextra -Werror -O1 -g -pthread -fsanitize=thread" \
		LDFLAGS="-pthread -fsanitize=thread"
	@for t in $(patsubst tests/%.cpp,build-tsan/%,$(wildcard tests/test_*.cpp)); do \
		echo "== $$t"; SERVER_BIN=build-tsan/server TSAN_OPTIONS=halt_on_error=1 \
		setarch "$$(uname -m)" -R ./$$t || exit 1; done

# Benchmarks are not part of the test suite. Run them by hand.
BENCHES := $(patsubst bench/%.cpp,$(BUILD)/%,$(wildcard bench/*.cpp))

bench: $(BENCHES)
	@for b in $(BENCHES); do echo "== $$b"; ./$$b || exit 1; done

$(BENCHES): $(BUILD)/%: bench/%.cpp $(LIB_OBJS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -Isrc $< $(LIB_OBJS) -o $@ $(LDFLAGS)
