# SPDX-License-Identifier: AGPL-3.0-only
# GNU Make 3.81 compatible front end to the authoritative CMake presets.
.DEFAULT_GOAL := help
SHELL := /bin/sh
# Prevent clean/build/test races within one invocation; CMake parallelizes builds.
.NOTPARALLEL:

PRESET ?= dev
JOBS ?= 8
CMAKE ?= cmake
CTEST ?= ctest
PYTHON ?= python3
TARGET ?=
TEST ?=
LABEL ?=
EVIDENCE ?=
SOURCE ?=
EXPECTED ?= accept
DEADLINE ?= 30
INSTALL_DIR ?= $(HOME)/Library/Audio/Plug-Ins/VST3
# Optional command prefix, e.g. sandbox-exec. No shell prefix by default.
RUNNER ?=

PRESETS := dev asan tsan release
ifneq ($(words $(PRESET)),1)
$(error PRESET must be one of: $(PRESETS))
endif
ifeq ($(filter $(PRESET),$(PRESETS)),)
$(error Unknown PRESET '$(PRESET)'; choose $(PRESETS))
endif

BUILD_DIR := build/$(PRESET)
TEST_FILTERS = $(if $(TEST),-R '$(TEST)') $(if $(LABEL),-L '$(LABEL)')

.PHONY: help all configure build plugin install dev release asan tsan clean rebuild \
 test test-only test-list test-offline test-dev test-release test-asan test-tsan \
 check verify-pins verify-sources verify-metadata validate-plan check-sinc \
 generate-sinc prerequisites presets targets smoke timing \
 qualify-capture qualify-portable qualify-collection qualify-import qualify-vst3 require-evidence

help:
	@printf '%s\n' \
	 'MARBLS — run from the repository root (or make -C PATH)' \
	 '' \
	 'Build: configure, build (all), plugin, dev, release, asan, tsan, targets' \
	 'Install: install (build selected preset, then copy to user VST3 folder)' \
	 'Test:  test (build first), test-only, test-list, test-offline, smoke' \
	 '       test-dev, test-release, test-asan, test-tsan' \
	 'Check: check, verify-pins, verify-sources, verify-metadata, validate-plan' \
	 '       check-sinc, prerequisites, presets' \
	 'Tools: generate-sinc, timing, qualify-import, qualify-capture' \
	 '       qualify-portable, qualify-collection, qualify-vst3' \
	 'Clean: clean (CMake products only), rebuild (clean then build)' \
	 '' \
	 'Options: PRESET=dev|release|asan|tsan JOBS=8 TARGET=cmake_target' \
	 '         TEST=ctest_name_regex LABEL=ctest_label_regex' \
	 '         INSTALL_DIR=destination_folder (default: ~/Library/Audio/Plug-Ins/VST3)' \
	 '         EVIDENCE=new_directory (required for capture/recovery trials)' \
	 '         SOURCE=audio_path EXPECTED=accept DEADLINE=30 (import tool)' \
	 'Examples: make install PRESET=release; make test TEST=state_coordinator' \
	 '          make test-tsan LABEL=concurrency' \
	 '' \
	 'Tests propagate failures; native qualification remains separate.' \
	 'Native Live/listening/performance acceptance remains a separate procedure.' \
	 'Only install copies a plug-in. No target publishes a release or deletes evidence.'

all: build
configure:
	$(CMAKE) --preset $(PRESET)
build: configure
	$(CMAKE) --build --preset $(PRESET) --parallel $(JOBS) $(if $(TARGET),--target $(TARGET))
plugin:
	$(MAKE) build TARGET=MARBLS
install: plugin
	$(PYTHON) scripts/install-plugin.py "$(BUILD_DIR)/MARBLS.vst3" "$(INSTALL_DIR)"
$(PRESETS):
	$(MAKE) build PRESET=$@

# Tests remain serial by default: native resources and memory fixtures are shared.
test: build
	$(MAKE) test-only
test-only:
	$(RUNNER) $(CTEST) --preset $(PRESET) --output-on-failure --no-tests=error $(TEST_FILTERS)
test-list: configure
	$(CTEST) --preset $(PRESET) --show-only $(TEST_FILTERS)
test-offline: build
	/usr/bin/sandbox-exec -p '(version 1)(allow default)(deny network*)' $(CTEST) --preset $(PRESET) --output-on-failure --no-tests=error $(TEST_FILTERS)
test-dev test-release test-asan test-tsan:
	$(MAKE) test PRESET=$(patsubst test-%,%,$@)
smoke:
	$(MAKE) test TARGET=bundle_smoke_tests TEST='^bundle_smoke_tests$$' LABEL=

verify-pins:
	$(PYTHON) scripts/verify-pins.py
verify-sources:
	$(PYTHON) scripts/verify-pins.py --sources-only
verify-metadata:
	$(PYTHON) scripts/verify-pins.py --metadata-only
validate-plan:
	$(PYTHON) scripts/validate-plan.py
check-sinc:
	$(PYTHON) scripts/generate-sinc-table.py --check
check: validate-plan check-sinc
	$(PYTHON) scripts/verify-pins.py --routine
generate-sinc:
	$(PYTHON) scripts/generate-sinc-table.py
prerequisites:
	$(PYTHON) scripts/verify-pins.py --metadata-only
presets:
	$(CMAKE) --list-presets=all
targets: configure
	$(CMAKE) --build --preset $(PRESET) --target help

clean: configure
	$(CMAKE) --build --preset $(PRESET) --target clean
rebuild: clean
	$(MAKE) build

# Explicit tools, not additional automatic acceptance gates. Fresh output roots
# protect previous qualification records from accidental overwrite.
require-evidence:
	@test -n "$(EVIDENCE)" || { printf '%s\n' 'Set EVIDENCE to a new output directory.' >&2; exit 2; }
	@test ! -e "$(EVIDENCE)" || { printf '%s\n' 'EVIDENCE already exists; choose a new directory.' >&2; exit 2; }
qualify-capture: require-evidence
	$(MAKE) build TARGET=captured_pattern_replay_tests
	@test ! -e "$(EVIDENCE)" || { printf '%s\n' 'EVIDENCE already exists.' >&2; exit 2; }
	$(RUNNER) "$(BUILD_DIR)/tests/captured_pattern_replay_tests" qualify "$(EVIDENCE)"
qualify-vst3: require-evidence
	$(MAKE) build TARGET=vst3_offline_parity_tests
	@test ! -e "$(EVIDENCE)" || { printf '%s\n' 'EVIDENCE already exists.' >&2; exit 2; }
	$(RUNNER) $(PYTHON) scripts/run-vst3-replays.py "$(EVIDENCE)" --binary "$(BUILD_DIR)/tests/vst3_offline_parity_tests"
qualify-portable qualify-collection: require-evidence
	$(MAKE) build TARGET=recovery_roundtrip_qualification
	@test ! -e "$(EVIDENCE)" || { printf '%s\n' 'EVIDENCE already exists.' >&2; exit 2; }
	$(RUNNER) "$(BUILD_DIR)/tests/recovery_roundtrip_qualification" $(patsubst qualify-%,%,$@) "$(EVIDENCE)"
qualify-import:
	@test -n "$(SOURCE)" || { printf '%s\n' 'Set SOURCE to an audio file.' >&2; exit 2; }
	$(MAKE) build TARGET=import_qualification
	$(RUNNER) "$(BUILD_DIR)/tests/import_qualification" "$(SOURCE)" "$(EXPECTED)" "$(DEADLINE)"
timing:
	$(MAKE) build TARGET=timing_overhead
	$(RUNNER) "$(BUILD_DIR)/tests/timing_overhead"
