# Host tests for the hardware-free firmware components.
#
#   make            build everything (sanitizer build and plain build)
#   make test       lint + every C test in both builds + the Python tests
#   make test-asan  C tests, -fsanitize=address,undefined
#   make test-plain C tests, no sanitizers, -O2
#   make py         Python tests only (QR decode, voice-pack tool); needs uv
#   make fuzz       the fuzz tests again with SB_FUZZ_ITERS=2000000
#   make lint       source rules: no malloc, no ESP-IDF includes, sb_ prefix
#   make clean
#
# Needs only make, gcc and python3. No cmake, no ninja.
#
# Narrow a run while working on one component (own build folder, so two
# people or two agents never write the same object files):
#   make test-asan BUILD=build/voice COMPONENTS="common voice" TESTS="test_voice"

CC      := gcc
PYTHON  ?= python3
UV      ?= uv
BUILD   ?= build/all

COMP_DIR := ../components
# Vendored third-party code: built with the same language standard but
# without -Wconversion -Wshadow -Werror, because we do not edit it.
VENDORED := qrcodegen

COMPONENTS ?= $(sort $(notdir $(wildcard $(COMP_DIR)/*)))
OUR_COMPONENTS := $(filter-out $(VENDORED),$(COMPONENTS))
VEN_COMPONENTS := $(filter $(VENDORED),$(COMPONENTS))

SRCS_OURS := $(foreach c,$(OUR_COMPONENTS),$(wildcard $(COMP_DIR)/$(c)/src/*.c))
SRCS_VEN  := $(foreach c,$(VEN_COMPONENTS),$(wildcard $(COMP_DIR)/$(c)/src/*.c))
SRCS_SUP  := $(wildcard support/*.c)

# test_*.c are run by "make test". tool_*.c are helper programs that the
# Python tests call.
TESTS ?= $(basename $(wildcard test_*.c))
TOOLS ?= $(basename $(wildcard tool_*.c))

INCS := $(foreach c,$(COMPONENTS),-I$(COMP_DIR)/$(c)/include) -I. -Isupport -I$(BUILD)/gen

STRICT := -std=c11 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror
RELAX  := -std=c11 -Wall -Wextra
DEPS   := -MMD -MP

CFLAGS_asan  := -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
# The sanitizer build needs gcc's runtime libraries libasan and libubsan
# (Fedora: sudo dnf install libasan libubsan). If they are unpacked somewhere
# else instead, pass that folder: make test SAN_LIBDIR=/path/to/usr/lib64
SAN_LIBDIR ?=
ifeq ($(strip $(SAN_LIBDIR)),)
LDPRE_asan   :=
LDFLAGS_asan := -fsanitize=address,undefined
else
LDPRE_asan   := $(SAN_LIBDIR)/libasan.so.8 $(SAN_LIBDIR)/libubsan.so.1
LDFLAGS_asan := -Wl,-rpath,$(SAN_LIBDIR)
endif
LDPRE_plain  :=
CFLAGS_plain := -O2 -g
# The plain build also writes gcc's call graph (.ci files) for the recursion check.
CALLGRAPH_asan  :=
CALLGRAPH_plain := -fcallgraph-info
LDFLAGS_plain :=
# libm: only test_sound compares with sin().
LIBS := -lm

GEN := $(BUILD)/gen/protocol_vectors.h

.PHONY: all test test-asan test-plain build-asan build-plain py fuzz lint clean venv
all: build-asan build-plain

$(GEN): ../../docs/protocol-vectors.json ../tools/gen_vectors.py
	@mkdir -p $(dir $@)
	$(PYTHON) ../tools/gen_vectors.py $< $@

# One set of rules per build flavour.
define FLAVOUR
OBJ_OURS_$(1) := $$(patsubst $(COMP_DIR)/%.c,$(BUILD)/$(1)/comp/%.o,$(SRCS_OURS))
OBJ_VEN_$(1)  := $$(patsubst $(COMP_DIR)/%.c,$(BUILD)/$(1)/comp/%.o,$(SRCS_VEN))
OBJ_SUP_$(1)  := $$(patsubst %.c,$(BUILD)/$(1)/%.o,$(SRCS_SUP))
BINS_$(1)     := $$(addprefix $(BUILD)/$(1)/,$(TESTS) $(TOOLS))

$$(OBJ_OURS_$(1)): $(BUILD)/$(1)/comp/%.o: $(COMP_DIR)/%.c
	@mkdir -p $$(dir $$@)
	$(CC) $(STRICT) $$(CFLAGS_$(1)) $$(CALLGRAPH_$(1)) $(DEPS) $(INCS) -c $$< -o $$@

$$(OBJ_VEN_$(1)): $(BUILD)/$(1)/comp/%.o: $(COMP_DIR)/%.c
	@mkdir -p $$(dir $$@)
	$(CC) $(RELAX) $$(CFLAGS_$(1)) $(DEPS) $(INCS) -c $$< -o $$@

$(BUILD)/$(1)/support/%.o: support/%.c | $(GEN)
	@mkdir -p $$(dir $$@)
	$(CC) $(STRICT) $$(CFLAGS_$(1)) $(DEPS) $(INCS) -c $$< -o $$@

$(BUILD)/$(1)/%.o: %.c | $(GEN)
	@mkdir -p $$(dir $$@)
	$(CC) $(STRICT) $$(CFLAGS_$(1)) $(DEPS) $(INCS) -c $$< -o $$@

$(BUILD)/$(1)/libsb.a: $$(OBJ_OURS_$(1)) $$(OBJ_VEN_$(1)) $$(OBJ_SUP_$(1))
	@rm -f $$@
	ar rcs $$@ $$^

$$(BINS_$(1)): $(BUILD)/$(1)/%: $(BUILD)/$(1)/%.o $(BUILD)/$(1)/libsb.a
	$(CC) $$(LDPRE_$(1)) $$< $(BUILD)/$(1)/libsb.a $$(LDFLAGS_$(1)) $(LIBS) -o $$@

build-$(1): $$(BINS_$(1))

test-$(1): build-$(1)
	@set -e; for t in $(TESTS); do \
	    ASAN_OPTIONS=detect_leaks=1:abort_on_error=0 UBSAN_OPTIONS=print_stacktrace=1 \
	    $(BUILD)/$(1)/$$$$t || { echo "FAILED: $$$$t ($(1) build)"; exit 1; }; \
	done; echo "== all C tests passed ($(1) build) =="

-include $$(OBJ_OURS_$(1):.o=.d) $$(OBJ_VEN_$(1):.o=.d) $$(OBJ_SUP_$(1):.o=.d)
-include $$(addsuffix .d,$$(BINS_$(1)))
endef

$(eval $(call FLAVOUR,asan))
$(eval $(call FLAVOUR,plain))

.SECONDARY:

lint: build-plain
	$(PYTHON) ../tools/lint_sources.py $(COMP_DIR) $(BUILD)/plain/comp

# The Python tests run in a virtual environment made by uv. It is created
# once in .venv (ignored by git).
VENV := .venv
$(VENV)/ok: py/requirements.txt
	$(UV) venv --quiet --allow-existing $(VENV)
	$(UV) pip install --quiet --python $(VENV)/bin/python -r py/requirements.txt
	@touch $@
venv: $(VENV)/ok

py: build-plain $(VENV)/ok
	SB_BUILD=$(abspath $(BUILD))/plain SB_FIRMWARE=$(abspath ..) \
	    $(VENV)/bin/python -m unittest discover -s py -p 'test_*.py' -v

fuzz: build-asan
	@set -e; for t in $(filter test_fuzz%,$(TESTS)); do \
	    SB_FUZZ_ITERS=2000000 $(BUILD)/asan/$$t; \
	done

test: lint test-asan test-plain py
	@echo "== ALL TESTS PASSED =="

clean:
	rm -rf build
