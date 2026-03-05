# Compiler settings
CXX = g++
CXXFLAGS = -O3 -std=c++20 -march=native -Wall -Wextra
LDFLAGS = -ldl -lpthread -lrt

# Directories
SDK_DIR = sdk
EXAMPLES_DIR = $(SDK_DIR)/examples

# Platform sources (adjust to your actual source files)
PLATFORM_SRCS = Internal/Engine/HFTStrategyEngine.cpp \
                OrderManagement/OrderManager.cpp \
                Network/SocketManager.cpp
                # Add other .cpp files your platform needs

PLATFORM_OBJS = $(PLATFORM_SRCS:.cpp=.o)

# Targets
.PHONY: all clean platform strategy frontend python-strategy python-sdk help

all: platform strategy frontend

# ══════════════════════════════════════════════════════════
# HELP
# ══════════════════════════════════════════════════════════

help:
	@echo "Available targets:"
	@echo "  all              - Build everything (platform + C++ strategy + frontend)"
	@echo "  platform         - Build platform executable"
	@echo "  strategy         - Build C++ strategy .so files"
	@echo ""
	@echo "  Python Strategy - Native Build (C++ compatible .so):"
	@echo "  make python-so STRATEGY=my.py OUTPUT=bin/strategies/my.so TYPE_ID=1"
	@echo "  frontend         - Build frontend test client"
	@echo "  clean            - Remove all built files"
	@echo ""


# ══════════════════════════════════════════════════════════
# PLATFORM EXECUTABLE
# ══════════════════════════════════════════════════════════
platform: hft_strategy_engine

hft_strategy_engine: $(PLATFORM_OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $(PLATFORM_OBJS) $(LDFLAGS)
	@echo "✓ Platform built: hft_strategy_engine"

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

# ══════════════════════════════════════════════════════════
# STRATEGY .so FILES
# ══════════════════════════════════════════════════════════
EXE_DIR := ./bin
STRATEGY_DIR := ./bin/strategies

strategy: $(STRATEGY_DIR)/conrev_ioc.so

$(STRATEGY_DIR)/conrev_ioc.so: $(EXAMPLES_DIR)/conrev_ioc_strategy.cpp $(SDK_DIR)/strategy_sdk.h
	@mkdir -p $(STRATEGY_DIR)
	$(CXX) $(CXXFLAGS) -shared -fPIC \
		-I$(SDK_DIR) \
		-o $@ $(EXAMPLES_DIR)/conrev_ioc_strategy.cpp
	@echo "✓ Strategy built: $@"

# ══════════════════════════════════════════════════════════
# FRONTEND TEST CLIENT
# ══════════════════════════════════════════════════════════
frontend: $(EXE_DIR)/frontend_test

$(EXE_DIR)/frontend_test: testing/frontend_test_server.cpp
	@mkdir -p $(EXE_DIR)
	$(CXX) -O2 -std=c++20 -o $@ testing/frontend_test_server.cpp
	@echo "✓ Frontend test client built: frontend_test"

# ══════════════════════════════════════════════════════════
# PYTHON → NATIVE .SO (C++ PLATFORM LOADABLE)
# ══════════════════════════════════════════════════════════

# Usage:
# make python-so STRATEGY=<input.py> OUTPUT=<output.so> TYPE_ID=<id>

python-so:
	@if [ -z "$(STRATEGY)" ] || [ -z "$(OUTPUT)" ] || [ -z "$(TYPE_ID)" ]; then \
		echo "Build Python strategy to native .so (loadable by C++ platform)"; \
		echo ""; \
		echo "Usage:"; \
		echo "  make python-so STRATEGY=<input.py> OUTPUT=<output.so> TYPE_ID=<id>"; \
		echo ""; \
		echo "Example:"; \
		echo "  make python-so STRATEGY=sdk/examples/conrev_ioc_strategy.py OUTPUT=bin/strategies/conrev_ioc.so TYPE_ID=1"; \
		exit 1; \
	fi
	@mkdir -p $$(dirname $(OUTPUT))
	@echo "🔨 Compiling Python Strategy → Native .so"
	@echo "   Strategy : $(STRATEGY)"
	@echo "   Output   : $(OUTPUT)"
	@echo "   Type ID  : $(TYPE_ID)"
	@python3 compile_python_strategy.py $(STRATEGY) $(OUTPUT) --type-id $(TYPE_ID)
	@echo "✓ Native .so built: $(OUTPUT)"

# ══════════════════════════════════════════════════════════
# CLEAN
# ══════════════════════════════════════════════════════════
clean:
	rm -f hft_strategy_engine frontend_test *.so
	rm -f $(PLATFORM_OBJS)
	@rm -rf build/ dist/ *.egg-info
	@rm -f sdk/*.c sdk/*.cpp
	@find . -type d -name __pycache__ -exec rm -rf {} + 2>/dev/null || true
	@echo "✓ Cleaned"

