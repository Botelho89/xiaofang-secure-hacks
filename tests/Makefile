# ==============================================================================
# XiaoFang Secure Hacks - Unit Test Suite Makefile
# ==============================================================================

CC ?= gcc
CFLAGS ?= -O2 -Wall -Wextra -std=gnu99
CXX ?= g++
CXXFLAGS ?= -O2 -Wall -Wextra -std=c++11

BUILD_DIR = build
TEST_BINARIES = \
	$(BUILD_DIR)/test_alaw \
	$(BUILD_DIR)/test_dsp_filter \
	$(BUILD_DIR)/test_h264_sps \
	$(BUILD_DIR)/test_motion_math

.PHONY: all run clean

all: $(TEST_BINARIES)

run: all
	@echo "=========================================================="
	@echo " Running Project Unit Test Suite"
	@echo "=========================================================="
	@# Binaries run from a tmp copy: ELF files on some project mounts
	@# (NTFS via ntfs3) fail at execve when run in place.
	@tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
	for t in $(TEST_BINARIES); do \
		echo ""; \
		echo ">>> Running $$t..."; \
		cp $$t "$$tmp/" && "$$tmp/$$(basename $$t)" || exit 1; \
	done
	@echo ""
	@echo ">>> Running ./test_update.sh..."
	@./test_update.sh
	@echo ""
	@echo ">>> Running ./test_sdcard_image.sh..."
	@./test_sdcard_image.sh
	@echo ""
	@echo "=========================================================="
	@echo " [ALL TESTS PASSED] All unit tests completed successfully!"
	@echo "=========================================================="

$(BUILD_DIR)/test_alaw: test_alaw.cpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $< -o $@

$(BUILD_DIR)/test_dsp_filter: test_dsp_filter.cpp ../src/snx_rtsp_server/include/audio_dsp.h | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $< -o $@ -lm

$(BUILD_DIR)/test_h264_sps: test_h264_sps.cpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $< -o $@

$(BUILD_DIR)/test_motion_math: test_motion_math.c ../src/fang_hwmon/motion_math.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) $< -o $@

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

clean:
	rm -rf $(BUILD_DIR)

