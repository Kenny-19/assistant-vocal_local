# Makefile de l'assistant vocal d'exécution local.
#
# Pourquoi make plutôt que cmake ? make est déjà présent sur la machine
# (outils en ligne de commande Xcode) : zéro téléchargement.
#
# Cibles :
#   make          compile l'exécutable build/assistant
#   make test     compile et lance les tests
#   make asan     relance les tests avec AddressSanitizer + UBSan
#   make bench    mesure FFT, MFCC, DTW et le détecteur complet
#   make demo     génère l'audio de démo (voix macOS) et évalue le détecteur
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

.PHONY: all test asan bench demo clean

all: $(BUILD)/assistant

VOICE_OBJ := $(BUILD)/src/audio/mac_voice.o
VOICE_PLIST := src/audio/mac_voice.plist

$(VOICE_OBJ): src/audio/mac_voice.mm
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -fobjc-arc -c $< -o $@

$(BUILD)/assistant: $(CORE_OBJ) $(MAIN_OBJ) $(VOICE_OBJ) $(VOICE_PLIST)
	$(CXX) $(CXXFLAGS) $(filter %.o,$^) -o $@ $(LDFLAGS) -framework Foundation -framework AVFoundation -framework Speech -Wl,-sectcreate,__TEXT,__info_plist,$(VOICE_PLIST)

$(BUILD)/run-tests: $(CORE_OBJ) $(TEST_OBJ)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

test: $(BUILD)/run-tests
	./$(BUILD)/run-tests

$(BUILD)/run-bench: $(CORE_OBJ) $(BUILD)/bench/bench.o
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

bench: $(BUILD)/run-bench
	./$(BUILD)/run-bench

# Le seuil est calibré sur demo/test puis vérifié sur les autres voix
# (cette seconde évaluation échoue volontairement : limite connue).
demo: $(BUILD)/assistant
	./scripts/generer_audio_demo.sh
	./$(BUILD)/assistant --modeles demo/modeles --calibrer demo/test
	-./$(BUILD)/assistant --modeles demo/modeles --evaluer demo/test-autres-voix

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

-include $(CORE_OBJ:.o=.d) $(TEST_OBJ:.o=.d) $(MAIN_OBJ:.o=.d) $(VOICE_OBJ:.o=.d) $(BUILD)/bench/bench.d
