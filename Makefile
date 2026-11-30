# Makefile de l'assistant vocal d'exécution local.
#
# Pourquoi make plutôt que cmake ? make est déjà présent sur la machine
# (outils en ligne de commande Xcode) : zéro téléchargement.
#
# Cibles :
#   make          compile build/assistant (terminal) et build/assistant-gui (fenêtre)
#   make test     compile et lance les tests
#   make asan     relance les tests avec AddressSanitizer + UBSan
#   make bench    mesure FFT, MFCC, DTW et le détecteur complet
#   make demo     génère l'audio de démo (voix macOS) et évalue le détecteur
#   make gui      compile et ouvre l'interface graphique
#   make clean    supprime build/

# « ?= » ne suffirait pas : make prédéfinit déjà CXX=c++.
CXX      = clang++
CXXFLAGS ?= -std=c++17 -O2 -g -Wall -Wextra -Wpedantic -Wshadow -Wconversion
CPPFLAGS += -Isrc -MMD -MP
LDFLAGS  ?=

BUILD := build

# Le cœur (tout sauf les points d'entrée et l'interface) est partagé entre
# l'exécutable, l'interface, les tests et le benchmark.
CORE_SRC := $(shell find src -name '*.cpp' ! -name main.cpp ! -path 'src/gui/*')
TEST_SRC := $(wildcard tests/*.cpp)

CORE_OBJ := $(CORE_SRC:%.cpp=$(BUILD)/%.o)
TEST_OBJ := $(TEST_SRC:%.cpp=$(BUILD)/%.o)
MAIN_OBJ := $(BUILD)/src/main.o

# Pilote audio macOS (Objective-C++) et sa description de confidentialité
# (texte affiché par macOS en demandant le micro), intégrée au binaire.
VOICE_OBJ   := $(BUILD)/src/audio/mac_voice.o
VOICE_PLIST := src/audio/mac_voice.plist
VOICE_LIBS  := -framework Foundation -framework AVFoundation -framework Speech \
               -Wl,-sectcreate,__TEXT,__info_plist,$(VOICE_PLIST)

# Interface : Dear ImGui (third_party/imgui, MIT), affichage Metal.
IMGUI     := third_party/imgui
IMGUI_OBJ := $(addprefix $(BUILD)/$(IMGUI)/,imgui.o imgui_draw.o imgui_tables.o imgui_widgets.o \
               backends/imgui_impl_metal.o backends/imgui_impl_osx.o)
GUI_OBJ   := $(addprefix $(BUILD)/src/gui/,controller.o ui.o app_macos.o)
GUI_LIBS  := -framework Cocoa -framework Metal -framework MetalKit -framework QuartzCore \
             -framework GameController

.PHONY: all test asan bench demo gui clean

all: $(BUILD)/assistant $(BUILD)/assistant-gui

$(BUILD)/assistant: $(CORE_OBJ) $(MAIN_OBJ) $(VOICE_OBJ) $(VOICE_PLIST)
	$(CXX) $(CXXFLAGS) $(filter %.o,$^) -o $@ $(LDFLAGS) $(VOICE_LIBS)

$(BUILD)/assistant-gui: $(CORE_OBJ) $(VOICE_OBJ) $(GUI_OBJ) $(IMGUI_OBJ) $(VOICE_PLIST)
	$(CXX) $(CXXFLAGS) $(filter %.o,$^) -o $@ $(LDFLAGS) $(VOICE_LIBS) $(GUI_LIBS)

gui: $(BUILD)/assistant-gui
	./$(BUILD)/assistant-gui --modeles modeles &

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
	./$(BUILD)/assistant --modeles demo/modeles --algo fenetres --calibrer demo/test
	-./$(BUILD)/assistant --modeles demo/modeles --evaluer demo/test-autres-voix

# Build séparé pour ne pas mélanger objets instrumentés et normaux.
asan:
	$(MAKE) BUILD=build-asan \
	  CXXFLAGS="-std=c++17 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra" \
	  LDFLAGS="-fsanitize=address,undefined" test

$(BUILD)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

$(BUILD)/%.o: %.mm
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -fobjc-arc -c $< -o $@

# Code tiers : compilé tel quel, sans nos avertissements stricts.
$(IMGUI_OBJ): CXXFLAGS := -std=c++17 -O2 -g -w
$(GUI_OBJ) $(IMGUI_OBJ): CPPFLAGS += -I$(IMGUI) -I$(IMGUI)/backends

clean:
	rm -rf build build-asan

-include $(CORE_OBJ:.o=.d) $(TEST_OBJ:.o=.d) $(MAIN_OBJ:.o=.d) $(VOICE_OBJ:.o=.d) \
         $(GUI_OBJ:.o=.d) $(IMGUI_OBJ:.o=.d) $(BUILD)/bench/bench.d
