CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic
LDFLAGS  ?=

SRC_DIR   := src
BUILD_DIR := build

# make GUROBI=1: optional Gurobi shape solver (--solver gurobi), built as bin/tofu-gurobi
ifeq ($(GUROBI),1)
GUROBI_HOME ?= /opt/gurobi/linux64
GUROBI_LIB  ?= $(notdir $(basename $(firstword $(filter-out %_light.so,$(wildcard $(GUROBI_HOME)/lib/libgurobi[0-9]*.so)))))
CXXFLAGS  += -DTOFU_GUROBI -I$(GUROBI_HOME)/include
LDFLAGS   += -L$(GUROBI_HOME)/lib -l$(GUROBI_LIB:lib%=%) -Wl,-rpath,$(GUROBI_HOME)/lib
BUILD_DIR := build/gurobi
endif
SRCS := $(wildcard $(SRC_DIR)/*.cpp)
OBJS := $(SRCS:$(SRC_DIR)/%.cpp=$(BUILD_DIR)/%.o)
DEPS := $(OBJS:.o=.d)
BIN  := bin/tofu$(if $(filter 1,$(GUROBI)),-gurobi)
LIB_OBJS := $(filter-out $(BUILD_DIR)/main.o,$(OBJS))
UNIT := bin/unit_tests

.PHONY: all clean test debug unittest

all: $(BIN)

$(BIN): $(OBJS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.cpp
	@mkdir -p $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(UNIT): tests/unit_tests.cpp $(LIB_OBJS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

unittest: $(UNIT)
	$(UNIT)

debug: CXXFLAGS := -std=c++17 -O0 -g -Wall -Wextra -Wpedantic -fsanitize=address,undefined
debug: LDFLAGS  := -fsanitize=address,undefined
debug: clean $(BIN)

test: $(BIN) $(UNIT)
	tests/run_tests.sh

clean:
	rm -rf $(BUILD_DIR) bin

-include $(DEPS)
