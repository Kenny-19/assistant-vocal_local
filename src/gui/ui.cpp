#include "gui/ui.hpp"

#include <algorithm>
#include <cstdio>

#include "imgui.h"

namespace av::gui {

namespace {

// Palette : fond sombre, accents orange.
const ImVec4 kOrange{0.96f, 0.55f, 0.18f, 1.0f};
const ImVec4 kGreen{0.36f, 0.80f, 0.50f, 1.0f};
const ImVec4 kBlue{0.40f, 0.65f, 0.98f, 1.0f};
const ImVec4 kRed{0.95f, 0.40f, 0.36f, 1.0f};
const ImVec4 kGrey{0.60f, 0.60f, 0.62f, 1.0f};
const ImVec4 kText{0.92f, 0.92f, 0.93f, 1.0f};

struct PhaseLook {
    const char* label;
    ImVec4 color;
};

PhaseLook look(VoicePhase phase) {
    switch (phase) {
        case VoicePhase::Off: return {"Micro arrêté", kGrey};
        case VoicePhase::Starting: return {"Autorisations…", kOrange};
        case VoicePhase::Sleeping: return {"En veille : dis « Kenny ? »", kGreen};
        case VoicePhase::Listening: return {"J'écoute ta demande…", kOrange};
        case VoicePhase::Transcribing: return {"Transcription…", kBlue};
        case VoicePhase::Busy: return {"J'exécute…", kBlue};
        case VoicePhase::Error: return {"Erreur", kRed};
    }
    return {"", kGrey};
}

ImVec4 colorFor(LogLine::Kind kind) {
    switch (kind) {
        case LogLine::Kind::Info: return kGrey;
        case LogLine::Kind::Heard: return kText;
        case LogLine::Kind::Step: return ImVec4(0.80f, 0.80f, 0.82f, 1.0f);
        case LogLine::Kind::Command: return kBlue;
        case LogLine::Kind::Success: return kGreen;
        case LogLine::Kind::Failure: return kRed;
    }
    return kText;
}

void sectionTitle(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, kOrange);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::Separator();
    ImGui::Spacing();
}

// Pastille de couleur + libellé : l'état de la session d'un coup d'œil.
void statusBadge(const VoiceStatus& st) {
    const PhaseLook l = look(st.phase);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float h = ImGui::GetTextLineHeight();
    draw->AddCircleFilled(ImVec2(p.x + h * 0.5f, p.y + h * 0.55f), h * 0.4f, ImGui::GetColorU32(l.color));
    ImGui::Dummy(ImVec2(h * 1.2f, h));
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, l.color);
    ImGui::TextUnformatted(l.label);
    ImGui::PopStyleColor();
}

// Ligne horizontale (seuil) superposée au dernier graphique dessiné.
void overlayLine(float value, float minValue, float maxValue, ImVec4 color) {
    const ImVec2 a = ImGui::GetItemRectMin();
    const ImVec2 b = ImGui::GetItemRectMax();
    const float t = std::clamp((value - minValue) / (maxValue - minValue), 0.0f, 1.0f);
    const float y = b.y - t * (b.y - a.y);
    ImGui::GetWindowDrawList()->AddLine(ImVec2(a.x, y), ImVec2(b.x, y), ImGui::GetColorU32(color), 2.0f);
}

void drawVoicePanel(Controller& c) {
    const VoiceStatus& st = c.voice();
    sectionTitle("Micro");

    const bool off = st.phase == VoicePhase::Off || st.phase == VoicePhase::Error;
    if (off) {
        if (ImGui::Button("Démarrer le micro", ImVec2(170, 0))) c.startVoice();
    } else {
        if (ImGui::Button("Arrêter le micro", ImVec2(170, 0))) c.stopVoice();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(st.phase != VoicePhase::Sleeping);
    if (ImGui::Button("Parler sans « Kenny »", ImVec2(-1, 0))) c.listenNow();
    ImGui::EndDisabled();
    ImGui::Spacing();
    statusBadge(st);
    ImGui::TextWrapped("%s", st.message.c_str());
    ImGui::Spacing();

    // Niveau sonore : barre + historique, avec le bruit de fond estimé.
    char overlay[64];
    std::snprintf(overlay, sizeof overlay, "%.0f dB", std::max(-80.0f, st.levelDb));
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, kGreen);
    ImGui::ProgressBar(off ? 0.0f : std::clamp((st.levelDb + 80.0f) / 80.0f, 0.0f, 1.0f), ImVec2(-1, 0),
                       off ? "—" : overlay);
    ImGui::PopStyleColor();
    const auto& levels = c.levels();
    ImGui::PlotLines("##niveau", levels.data(), static_cast<int>(levels.size()), 0,
                     "niveau (dBFS)", -80.0f, 0.0f, ImVec2(-1, 70));
    if (!off) {
        overlayLine(st.noiseDb + 8.0f, -80.0f, 0.0f, kGrey);
        ImGui::TextColored(kGrey, "Ligne grise : bruit de fond + 8 dB (%.0f dB). En dessous, rien n'est analysé.",
                           st.noiseDb + 8.0f);
    }
    ImGui::Spacing();

    sectionTitle("Détecteur « Kenny » : MFCC + DTW");
    if (st.acoustic) {
        ImGui::Text("%zu modèles · seuil %.2f · dernière distance %s", st.templates, st.threshold,
                    st.distance >= 0.0f ? "" : "—");
        if (st.distance >= 0.0f) {
            ImGui::SameLine(0, 0);
            ImGui::TextColored(st.distance < st.threshold ? kGreen : kText, "%.2f", st.distance);
        }
        const auto& d = c.distances();
        const float top = std::max(4.0f, st.threshold * 2.5f);
        ImGui::PlotHistogram("##distance", d.data(), static_cast<int>(d.size()), 0,
                             "distance DTW (plus bas = plus proche)", 0.0f, top, ImVec2(-1, 80));
        overlayLine(st.threshold, 0.0f, top, kOrange);
        ImGui::TextColored(kGrey, "Ligne orange : seuil. Une barre sous la ligne déclenche ; "
                                  "pas de barre : silence, rien n'est comparé.");
    } else if (!off) {
        ImGui::TextWrapped("Pas de modèles dans « %s » : repli, chaque phrase doit commencer par « Kenny ». "
                           "Crée tes modèles : ./build/assistant --enregistrer %s 6 kenny",
                           c.modelsDir().c_str(), c.modelsDir().c_str());
    } else {
        ImGui::TextColored(kGrey, "Démarre le micro pour charger les modèles (%s).", c.modelsDir().c_str());
    }
    if (!off && st.phase != VoicePhase::Starting) {
        ImGui::Spacing();
        ImGui::TextColored(st.onDevice ? kGreen : kOrange, "%s",
                           st.onDevice ? "Transcription : locale (dictée française installée)"
                                       : "Transcription : serveurs Apple (dictée française locale absente)");
    }
}

void drawRequestPanel(Controller& c) {
    static char input[256] = "";
    sectionTitle("Demande écrite");
    ImGui::BeginDisabled(c.busy());
    ImGui::SetNextItemWidth(-190);
    const bool enter = ImGui::InputTextWithHint("##demande", "ex. ouvre Chrome et cherche la meilleure équipe du monde",
                                                input, sizeof input, ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if (ImGui::Button("Exécuter", ImVec2(85, 0)) || enter) {
        c.submitText(input);
        input[0] = '\0';
        ImGui::SetKeyboardFocusHere(-1);
    }
    ImGui::SameLine();
    if (ImGui::Button("Exemple", ImVec2(-1, 0))) {
        std::snprintf(input, sizeof input, "%s", "Kenny ? Ouvre Chrome et cherche la meilleure équipe du monde");
    }
    ImGui::EndDisabled();
    bool simulate = c.simulate();
    if (ImGui::Checkbox("Simulation : afficher les commandes sans les exécuter", &simulate)) c.setSimulate(simulate);
    ImGui::Spacing();

    sectionTitle("Journal");
    ImGui::BeginChild("journal", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()), ImGuiChildFlags_Borders);
    for (const auto& line : c.log()) {
        ImGui::PushStyleColor(ImGuiCol_Text, colorFor(line.kind));
        ImGui::TextWrapped("%s", line.text.c_str());
        ImGui::PopStyleColor();
    }
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4.0f) ImGui::SetScrollHereY(1.0f);  // suit la fin
    ImGui::EndChild();
    ImGui::TextColored(kGrey, "Demandes : cherche…, ouvre <application>, ouvre Documents, crée un dossier…, ouvre-le.");
}

}  // namespace

void applyStyle() {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 0.0f;
    s.FrameRounding = 6.0f;
    s.ChildRounding = 6.0f;
    s.GrabRounding = 6.0f;
    s.FramePadding = ImVec2(10, 6);
    s.ItemSpacing = ImVec2(10, 8);
    s.WindowPadding = ImVec2(18, 16);
    ImVec4* col = s.Colors;
    col[ImGuiCol_WindowBg] = ImVec4(0.09f, 0.09f, 0.10f, 1.0f);
    col[ImGuiCol_ChildBg] = ImVec4(0.12f, 0.12f, 0.13f, 1.0f);
    col[ImGuiCol_FrameBg] = ImVec4(0.17f, 0.17f, 0.19f, 1.0f);
    col[ImGuiCol_Button] = ImVec4(0.96f, 0.55f, 0.18f, 0.85f);
    col[ImGuiCol_ButtonHovered] = ImVec4(0.98f, 0.62f, 0.26f, 1.0f);
    col[ImGuiCol_ButtonActive] = ImVec4(0.85f, 0.45f, 0.10f, 1.0f);
    col[ImGuiCol_CheckMark] = kOrange;
    col[ImGuiCol_Separator] = ImVec4(0.25f, 0.25f, 0.27f, 1.0f);
    col[ImGuiCol_PlotLines] = kGreen;
    col[ImGuiCol_PlotHistogram] = kBlue;
}

void drawUi(Controller& c) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("Assistant Kenny", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);

    ImGui::SetWindowFontScale(1.5f);
    ImGui::TextUnformatted("Assistant Kenny");
    ImGui::SetWindowFontScale(1.0f);
    ImGui::SameLine();
    ImGui::TextColored(kGrey, "  assistant vocal d'exécution local · C++ · Improving 01");
    ImGui::Spacing();

    const float left = std::max(360.0f, ImGui::GetContentRegionAvail().x * 0.44f);
    ImGui::BeginChild("gauche", ImVec2(left, 0), ImGuiChildFlags_None);
    drawVoicePanel(c);
    ImGui::EndChild();
    ImGui::SameLine(0, 24);
    ImGui::BeginChild("droite", ImVec2(0, 0), ImGuiChildFlags_None);
    drawRequestPanel(c);
    ImGui::EndChild();
    ImGui::End();
}

}  // namespace av::gui
