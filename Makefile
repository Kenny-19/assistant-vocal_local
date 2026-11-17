# Makefile de l'assistant vocal d'exécution local.
#
# Pourquoi make plutôt que cmake ? make est déjà présent sur la machine
# (outils en ligne de commande Xcode) : zéro téléchargement pour démarrer.
# cmake ne sera ajouté que si whisper.cpp l'exige (voir docs/PLAN.md).
#
# Cibles :
#   make          compile l'exécutable build/assistant
#   make test     compile et lance les tests
#   make asan     relance les tests avec AddressSanitizer + UBSan
#   make clean    supprime build/

# « ?= » ne suffirait pas : make prédéfinit déjà CXX=c++.
CXX      = clang++
CXXFLAGS ?= -std=c++17 -O2 -g -Wall -Wextra -Wpedantic -Wshadow -Wconversion
CPPFLAGS += -Isrc -MMD -MP
LDFLAGS  ?=

BUILD := build

# Le cœur (tout sauf main.cpp) est partagé entre l'exécutable et les tests.
CORE_SRC := $(shell find src -name '*.cpp' ! -name main.cpp)
TEST_SRC := $(wildcard tests/*.cpp)

CORE_OBJ := $(CORE_SRC:%.cpp=$(BUILD)/%.o)
TEST_OBJ := $(TEST_SRC:%.cpp=$(BUILD)/%.o)
MAIN_OBJ := $(BUILD)/src/main.o

.PHONY: all test asan clean

all: $(BUILD)/assistant

$(BUILD)/assistant: $(CORE_OBJ) $(MAIN_OBJ)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

$(BUILD)/run-tests: $(CORE_OBJ) $(TEST_OBJ)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

test: $(BUILD)/run-tests
	./$(BUILD)/run-tests

# Build séparé pour ne pas mélanger objets instrumentés et normaux.
asan:
	$(MAKE) BUILD=build-asan \
	  CXXFLAGS="-std=c++17 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra" \
	  LDFLAGS="-fsanitize=address,undefined" test

$(BUILD)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

clean:
	rm -rf build build-asan

-include $(CORE_OBJ:.o=.d) $(TEST_OBJ:.o=.d) $(MAIN_OBJ:.o=.d)
