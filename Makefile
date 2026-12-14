# Convenience targets. Everything is also reachable with plain cmake/ctest/pytest.
BUILD ?= build
PY ?= python3

.PHONY: all build test test-c test-py asan evidence claims clean

all: build

build:
	cmake -S . -B $(BUILD) -DCMAKE_BUILD_TYPE=RelWithDebInfo
	cmake --build $(BUILD) -j

test: build test-c test-py

test-c:
	ctest --test-dir $(BUILD) --output-on-failure

test-py:
	$(PY) -m pytest -q tests/py

asan:
	cmake -S . -B build-asan -DMIDAIR_SANITIZE=ON
	cmake --build build-asan -j
	ctest --test-dir build-asan --output-on-failure

evidence: build
	scripts/make-evidence.sh

claims:
	$(PY) tools/check_claims.py

clean:
	rm -rf $(BUILD) build-asan
