# ==============================================================================
# XiaoFang Secure Hacks - Unit Test Suite Makefile
# ==============================================================================

CXX ?= g++
CXXFLAGS ?= -O2 -Wall -Wextra -std=c++11

BUILD_DIR = build
TEST_BINARIES = \
	$(BUILD_DIR)/test_alaw \
	$(BUILD_DIR)/test_dsp_filter \
	$(BUILD_DIR)/test_h264_sps

.PHONY: all run clean

all: $(TEST_BINARIES)

run: all
	@echo "=========================================================="
	@echo " Running Project Unit Test Suite"
	@echo "=========================================================="
	@for t in $(TEST_BINARIES); do \
		echo ""; \
		echo ">>> Running $$t..."; \
		./$$t || exit 1; \
	done
	@echo ""
	@echo "=========================================================="
	@echo " [ALL TESTS PASSED] All unit tests completed successfully!"
	@echo "=========================================================="

$(BUILD_DIR)/test_alaw: test_alaw.cpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $< -o $@

$(BUILD_DIR)/test_dsp_filter: test_dsp_filter.cpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $< -o $@ -lm

$(BUILD_DIR)/test_h264_sps: test_h264_sps.cpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $< -o $@

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

clean:
	rm -rf $(BUILD_DIR)

