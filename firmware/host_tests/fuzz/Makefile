# Fuzz tests for the hardware-free components. See README.md.
#
#   make            build the fuzzer (sanitizers on) and the library for the
#                   comparison with the Python side
#   make list       the targets
#   make smoke      every target for a few seconds, with a fixed seed
#   make run TARGET=link SEED=1 SECONDS=1200
#   make diff       the same frames into the C and the Python code
#   make server     changed messages into the running backend
#   make plant      planted faults: does the fuzzer find them?
#   make clean
#
# Needs make, gcc and python3; "make diff" and "make server" also the
# backend's virtual environment (PY=...).
#
#   TREE        the "firmware" folder to test (default: this one)
#   SAN_LIBDIR  where libasan and libubsan are, if gcc does not find them by
#               itself (as in ../Makefile)
#   KNOWN       findings to pass over (README.md); KNOWN= reports them all

CC      := gcc
PYTHON  ?= python3
TREE    ?= ../..
BUILD   ?= build
PY      ?= $(TREE)/../backend/.venv/bin/python

COMP_DIR := $(TREE)/components
VENDORED := qrcodegen
COMPONENTS := $(sort $(notdir $(wildcard $(COMP_DIR)/*)))
SRCS_OURS := $(wildcard $(addprefix $(COMP_DIR)/,$(addsuffix /src/*.c,$(filter-out $(VENDORED),$(COMPONENTS)))))
SRCS_VEN  := $(wildcard $(COMP_DIR)/$(VENDORED)/src/*.c)
SUPPORT   := $(TREE)/host_tests/support

INCS := $(foreach c,$(COMPONENTS),-I$(COMP_DIR)/$(c)/include) -I. -I$(TREE)/host_tests \
        -I$(SUPPORT) -I$(BUILD)/gen
STRICT := -std=c11 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror
RELAX  := -std=c11 -Wall -Wextra
# Addresses that are the same in every run make the corpus grow in the same
# way in every run, so that a seed always gives the same cases.
SAN    := -O1 -g -fno-pie -fsanitize=address,undefined -fno-sanitize-recover=all \
          -fno-omit-frame-pointer
COVER  := -fsanitize-coverage=trace-pc
DEPS   := -MMD -MP

SAN_LIBDIR ?=
ifeq ($(strip $(SAN_LIBDIR)),)
LDPRE :=
LDSAN := -fsanitize=address,undefined
else
LDPRE := $(SAN_LIBDIR)/libasan.so.8 $(SAN_LIBDIR)/libubsan.so.1
LDSAN := -Wl,-rpath,$(SAN_LIBDIR)
endif

GEN := $(BUILD)/gen/protocol_vectors.h
FUZZ := $(BUILD)/fuzz
WIRE := $(BUILD)/libwire.so

OBJ_OURS := $(patsubst $(COMP_DIR)/%.c,$(BUILD)/comp/%.o,$(SRCS_OURS))
OBJ_VEN  := $(patsubst $(COMP_DIR)/%.c,$(BUILD)/comp/%.o,$(SRCS_VEN))
OBJ_SUP  := $(patsubst $(SUPPORT)/%.c,$(BUILD)/support/%.o,$(wildcard $(SUPPORT)/*.c))
OBJ_FUZZ := $(addprefix $(BUILD)/,fuzz.o messages.o fuzz_text.o fuzz_flash.o fuzz_link.o \
              fuzz_logic.o fuzz_output.o)

# The targets link, sale and update were written for the interfaces of commit
# 40b2633. For a newer tree they are left out until they are moved to the new
# ones (README.md, "How to go on").
ifneq ($(shell grep -l sb_link_handled $(COMP_DIR)/link/include/sb_link.h),)
$(info fuzz: the targets "link" and "sale" are left out: sb_link.h is newer than they are)
STRICT += -DFUZZ_WITHOUT_LINK
OBJ_FUZZ := $(filter-out %/fuzz_link.o,$(OBJ_FUZZ))
endif
ifneq ($(shell grep -l sb_update_state_t $(COMP_DIR)/update/include/sb_update.h),)
$(info fuzz: the target "update" is left out: sb_update.h is newer than it is)
STRICT += -DFUZZ_WITHOUT_UPDATE
endif
ifneq ($(shell grep -l SB_VOICE_LAST_PAYMENT $(COMP_DIR)/voice/include/sb_voice.h),)
STRICT += -DFUZZ_LAST_PAYMENT
endif
ifneq ($(shell grep -l 'bool stored;' $(COMP_DIR)/setup/include/sb_setup.h),)
STRICT += -DFUZZ_SETUP_REJOINS
endif

.PHONY: all list smoke run diff server plant clean
all: $(FUZZ) $(WIRE)

$(GEN): $(TREE)/../docs/protocol-vectors.json $(TREE)/tools/gen_vectors.py
	@mkdir -p $(dir $@)
	$(PYTHON) $(TREE)/tools/gen_vectors.py $< $@

$(OBJ_OURS): $(BUILD)/comp/%.o: $(COMP_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(STRICT) $(SAN) $(COVER) $(DEPS) $(INCS) -c $< -o $@

$(OBJ_VEN): $(BUILD)/comp/%.o: $(COMP_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(RELAX) $(SAN) $(COVER) $(DEPS) $(INCS) -c $< -o $@

# The test's own SHA-256: tested elsewhere, and most of the time goes into it.
$(OBJ_SUP): $(BUILD)/support/%.o: $(SUPPORT)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(STRICT) -O2 -g -fno-pie $(DEPS) $(INCS) -c $< -o $@

$(OBJ_FUZZ): $(BUILD)/%.o: %.c | $(GEN)
	@mkdir -p $(dir $@)
	$(CC) $(STRICT) $(SAN) $(DEPS) $(INCS) -c $< -o $@

$(FUZZ): $(OBJ_FUZZ) $(OBJ_OURS) $(OBJ_VEN) $(OBJ_SUP)
	$(CC) -no-pie $(LDPRE) $^ $(LDSAN) -lm -o $@

# No sanitizers here: Python loads it.
$(WIRE): wire_lib.c messages.c fuzz.c $(wildcard $(COMP_DIR)/link/src/*.c) $(wildcard $(SUPPORT)/*.c) | $(GEN)
	@mkdir -p $(dir $@)
	$(CC) $(STRICT) -O2 -g -fPIC -shared -DFUZZ_MUTATORS_ONLY $(INCS) $(filter %.c,$^) -o $@

-include $(OBJ_FUZZ:.o=.d) $(OBJ_OURS:.o=.d) $(OBJ_VEN:.o=.d) $(OBJ_SUP:.o=.d)

list: $(FUZZ)
	$(FUZZ) -L

KNOWN ?= uint-max slow-upgrade setup-stays setup-left repeat-in-sale first-digit sound-cut \
         low-number
SEED ?= 1
SECONDS ?= 1200
FOUND ?= $(BUILD)/found
FLAGS = $(addprefix -k ,$(KNOWN)) -o $(FOUND)

run: $(FUZZ)
	@test -n "$(TARGET)" || { echo "TARGET=... is missing; see make list"; exit 2; }
	@mkdir -p $(FOUND)
	nice -n 10 $(FUZZ) -t $(TARGET) -s $(SEED) -T $(SECONDS) $(FLAGS) \
	    $(if $(wildcard corpus/$(TARGET).txt),-c corpus/$(TARGET).txt)

smoke: $(FUZZ)
	@mkdir -p $(FOUND)
	@set -e; for t in $$($(FUZZ) -L | cut -d' ' -f1); do \
	    c=; if [ -f corpus/$$t.txt ]; then c="-c corpus/$$t.txt"; fi; \
	    $(FUZZ) -t $$t -s $(SEED) -T 5 $(FLAGS) $$c; \
	done

PY_ENV = PYTHONDONTWRITEBYTECODE=1 PYTHONPATH=$(TREE)/../backend/src

diff: $(WIRE)
	$(PY_ENV) nice -n 10 $(PY) diff_wire.py --lib $(WIRE) --seed $(SEED) --seconds $(SECONDS) \
	    --vectors $(TREE)/../docs/protocol-vectors.json

server: $(WIRE)
	$(PY_ENV) nice -n 10 $(PY) fuzz_server.py --lib $(WIRE) --seed $(SEED) --seconds $(SECONDS) \
	    --tests $(TREE)/../backend/tests

comma := ,
empty :=
plant:
	$(PYTHON) plant_faults.py --tree $(TREE) --work $(BUILD)/plant \
	    --san-libdir "$(SAN_LIBDIR)" --known "$(subst $(empty) ,$(comma),$(strip $(KNOWN)))"

clean:
	rm -rf build __pycache__
