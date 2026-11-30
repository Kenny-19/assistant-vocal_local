#include "gui/ui.hpp"

#include <algorithm>
#include <cstdarg>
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

// Carte de chaleur à 4 paliers (nuit → violet → orange → jaune pâle) :
// t = 0 sombre, t = 1 lumineux.
ImU32 heat(float t) {
    static const ImVec4 stops[] = {{0.05f, 0.05f, 0.09f, 1}, {0.38f, 0.10f, 0.45f, 1},
                                   {0.96f, 0.50f, 0.15f, 1}, {1.00f, 0.95f, 0.70f, 1}};
    t = std::clamp(t, 0.0f, 1.0f) * 3.0f;
    const int i = std::min(2, static_cast<int>(t));
    const float f = t - static_cast<float>(i);
    const ImVec4& a = stops[i];
    const ImVec4& b = stops[i + 1];
    return ImGui::GetColorU32(ImVec4(a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f, a.z + (b.z - a.z) * f, 1.0f));
}

// Texte d'aide grisé, renvoyé à la ligne (formaté comme printf).
void note(const char* fmt, ...) {
    char text[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    ImGui::PushStyleColor(ImGuiCol_Text, kGrey);
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

void sectionTitle(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, kOrange);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::Separator();
    ImGui::Spacing();
}

// Pastille de couleur + libellé : l'état de la session d'un coup d'œil.
void statusBadge(const char* label, ImVec4 color) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float h = ImGui::GetTextLineHeight();
    draw->AddCircleFilled(ImVec2(p.x + h * 0.5f, p.y + h * 0.55f), h * 0.4f, ImGui::GetColorU32(color));
    ImGui::Dummy(ImVec2(h * 1.2f, h));
    ImGui::SameLine();
    ImGui::TextColored(color, "%s", label);
}

// Ligne horizontale (seuil) superposée au dernier graphique dessiné.
void overlayLine(float value, float minValue, float maxValue, ImVec4 color) {
    const ImVec2 a = ImGui::GetItemRectMin();
    const ImVec2 b = ImGui::GetItemRectMax();
    const float t = std::clamp((value - minValue) / (maxValue - minValue), 0.0f, 1.0f);
    const float y = b.y - t * (b.y - a.y);
    ImGui::GetWindowDrawList()->AddLine(ImVec2(a.x, y), ImVec2(b.x, y), ImGui::GetColorU32(color), 2.0f);
}

// --- Colonne 1 : micro, rejeu, détecteur ---------------------------------

void drawVoicePanel(Controller& c) {
    const VoiceStatus& st = c.voice();
    const bool replaying = c.replaying();
    sectionTitle("Micro");

    const bool off = st.phase == VoicePhase::Off || st.phase == VoicePhase::Error;
    ImGui::BeginDisabled(replaying);
    if (off) {
        if (ImGui::Button("Démarrer le micro", ImVec2(160, 0))) c.startVoice();
    } else {
        if (ImGui::Button("Arrêter le micro", ImVec2(160, 0))) c.stopVoice();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(st.phase != VoicePhase::Sleeping);
    if (ImGui::Button("Parler sans « Kenny »", ImVec2(-1, 0))) c.listenNow();
    ImGui::EndDisabled();
    if (replaying) statusBadge("Rejeu d'un fichier en cours", kBlue);
    else statusBadge(look(st.phase).label, look(st.phase).color);
    if (!replaying && st.phase != VoicePhase::Off) ImGui::TextWrapped("%s", st.message.c_str());

    // Niveau sonore : historique (tampon circulaire, décalage passé à ImGui).
    const auto& levels = c.levels();
    ImGui::PlotLines("##niveau", levels.raw(), static_cast<int>(levels.capacity()),
                     static_cast<int>(levels.start()), "niveau (dBFS)", -80.0f, 0.0f, ImVec2(-1, 60));
    if (const ScoringWakeDetector* det = c.radiography()) {
        // Plancher d'affichage à -80 dB : un silence numérique parfait (fichier) vaut -120.
        const float gate = std::max(-80.0f, det->noiseDb() + 8.0f);
        overlayLine(gate, -80.0f, 0.0f, kGrey);
        note("Gris : bruit de fond + 8 dB (%s%.0f dB) ; en dessous, rien n'est jugé.",
             gate <= -80.0f ? "≤ " : "", gate);
    }
    ImGui::Spacing();

    sectionTitle("Rejouer un enregistrement (démo sans micro)");
    static char path[256] = "demo/test/positif_apres_mot.wav";
    ImGui::BeginDisabled(replaying);
    ImGui::SetNextItemWidth(-100);
    ImGui::InputText("##wav", path, sizeof path);
    ImGui::SameLine();
    if (ImGui::Button("Rejouer", ImVec2(-1, 0))) c.startReplay(path);
    ImGui::EndDisabled();
    if (replaying) ImGui::ProgressBar(c.replayProgress(), ImVec2(-1, 0));
    ImGui::Spacing();

    sectionTitle("Détecteur « Kenny »");
    const ScoringWakeDetector* det = c.radiography();
    if (!det) {
        if (!off && !st.acoustic) {
            ImGui::TextWrapped("Pas de modèles dans « %s » : repli, chaque phrase doit commencer par "
                               "« Kenny ». Crée-les : ./build/assistant --enregistrer %s 6 kenny",
                               c.modelsDir().c_str(), c.modelsDir().c_str());
        } else {
            note("Démarre le micro ou rejoue un fichier (modèles : %s).", c.modelsDir().c_str());
        }
        return;
    }
    ImGui::Text("%s · %zu modèles · seuil %.2f",
                c.algorithm() == WakeAlgorithm::Streaming ? "DTW en flux" : "fenêtres glissantes",
                det->templateCount(), det->threshold());
    const auto& d = c.distances();
    const float top = std::max(4.0f, det->threshold() * 2.0f);
    ImGui::PlotHistogram("##score", d.raw(), static_cast<int>(d.capacity()), static_cast<int>(d.start()),
                         "score DTW (bas = proche)", 0.0f, top, ImVec2(-1, 80));
    overlayLine(det->threshold(), 0.0f, top, kOrange);
    note("Orange : seuil. Une barre sous la ligne déclenche ; pas de barre : silence, rien n'est comparé.");
    if (!off && !replaying && st.phase != VoicePhase::Starting) {
        ImGui::TextColored(st.onDevice ? kGreen : kOrange, "%s",
                           st.onDevice ? "Transcription : locale (dictée française installée)"
                                       : "Transcription : serveurs Apple (dictée locale absente)");
    }
}

// --- Colonne 2 : radiographie ---------------------------------------------

void drawSpectrogram(const dsp::FrameRing& mel) {
    const float width = ImGui::GetContentRegionAvail().x;
    const float height = 120.0f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(p, ImVec2(p.x + width, p.y + height), heat(0.0f));
    const std::size_t frames = mel.size(), bands = mel.dims();
    if (frames > 0) {
        // Échelle dynamique : 14 unités de log naturel (≈ 60 dB) sous le maximum visible.
        float top = -1e9f;
        for (std::size_t f = 0; f < frames; ++f) {
            for (std::size_t b = 0; b < bands; ++b) top = std::max(top, mel.row(f)[b]);
        }
        const float cw = width / static_cast<float>(mel.capacity());
        const float ch = height / static_cast<float>(bands);
        const float x0 = p.x + width - cw * static_cast<float>(frames);  // le plus récent à droite
        for (std::size_t f = 0; f < frames; ++f) {
            const float* row = mel.row(f);
            const float x = x0 + cw * static_cast<float>(f);
            for (std::size_t b = 0; b < bands; ++b) {
                const float y = p.y + height - ch * static_cast<float>(b + 1);  // graves en bas
                draw->AddRectFilled(ImVec2(x, y), ImVec2(x + cw + 0.5f, y + ch + 0.5f),
                                    heat((row[b] - (top - 14.0f)) / 14.0f));
            }
        }
    }
    ImGui::Dummy(ImVec2(width, height));
    note("26 bandes Mel (graves en bas) · 3 dernières secondes · une colonne = 10 ms");
}

void drawAlignment(const Detection& det) {
    const dsp::Alignment& al = det.alignment;
    if (al.rows == 0 || al.cols == 0) return;
    const float side = std::min(ImGui::GetContentRegionAvail().x - 30.0f, 300.0f);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 origin(p.x + 24.0f, p.y);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float maxLocal = 1e-6f;
    for (float v : al.local) maxLocal = std::max(maxLocal, v);
    const float cw = side / static_cast<float>(al.cols);
    const float ch = side / static_cast<float>(al.rows);
    // Ligne i du gabarit dessinée de bas en haut ; colonne j du segment de gauche à droite.
    auto cell = [&](std::size_t i, std::size_t j) {
        return ImVec2(origin.x + cw * (static_cast<float>(j) + 0.5f),
                      origin.y + side - ch * (static_cast<float>(i) + 0.5f));
    };
    for (std::size_t i = 0; i < al.rows; ++i) {
        for (std::size_t j = 0; j < al.cols; ++j) {
            const ImVec2 c = cell(i, j);
            draw->AddRectFilled(ImVec2(c.x - cw / 2, c.y - ch / 2), ImVec2(c.x + cw / 2 + 0.5f, c.y + ch / 2 + 0.5f),
                                heat(1.0f - al.local[i * al.cols + j] / maxLocal));  // proche = lumineux
        }
    }
    // Diagonale « même débit » en pointillés, puis le chemin trouvé par le DTW.
    draw->AddLine(ImVec2(origin.x, origin.y + side), ImVec2(origin.x + side, origin.y),
                  ImGui::GetColorU32(ImVec4(1, 1, 1, 0.25f)), 1.0f);
    for (std::size_t k = 1; k < al.path.size(); ++k) {
        draw->AddLine(cell(al.path[k - 1].first, al.path[k - 1].second), cell(al.path[k].first, al.path[k].second),
                      ImGui::GetColorU32(kGreen), 2.5f);
    }
    draw->AddText(ImVec2(p.x, origin.y + side / 2 - 30), ImGui::GetColorU32(kGrey), "m\no\nd\nè\nl\ne");
    ImGui::Dummy(ImVec2(side + 24.0f, side + 4.0f));
    ImGui::TextColored(kGrey, "→ ton « Kenny » (%zu ms)", det.frames * 10);

    const float pace = static_cast<float>(al.cols) / static_cast<float>(al.rows);
    ImGui::TextWrapped("Score %.2f · modèle n° %zu. Lumineux = sons proches ; vert = chemin d'alignement "
                       "trouvé par le DTW. Tu as parlé %s que ce modèle (×%.2f) : là où le chemin est "
                       "plat, tu as étiré un son ; là où il monte, tu l'as raccourci.",
                       static_cast<double>(det.score), det.templateIndex + 1,
                       pace > 1.05f ? "plus lentement" : (pace < 0.95f ? "plus vite" : "au même débit"),
                       static_cast<double>(pace));
}

void drawRadiography(Controller& c) {
    sectionTitle("Radiographie : ce que « voit » le détecteur");
    const ScoringWakeDetector* det = c.radiography();
    if (!det) {
        ImGui::TextWrapped("Démarre le micro ou rejoue un fichier : le spectrogramme et l'alignement DTW "
                           "s'afficheront ici.");
        return;
    }
    drawSpectrogram(det->melHistory());
    ImGui::Spacing();
    sectionTitle("Alignement DTW de la dernière détection");
    if (const auto& d = det->lastDetection()) drawAlignment(*d);
    else note("Pas encore de détection. Dis « Kenny ? » ou rejoue un positif.");
}

// --- Colonne 3 : demande écrite et journal --------------------------------

void drawRequestPanel(Controller& c) {
    static char input[256] = "";
    sectionTitle("Demande écrite");
    ImGui::BeginDisabled(c.busy());
    ImGui::SetNextItemWidth(-1);
    const bool enter = ImGui::InputTextWithHint("##demande", "ex. ouvre Chrome et cherche la meilleure équipe du monde",
                                                input, sizeof input, ImGuiInputTextFlags_EnterReturnsTrue);
    if (ImGui::Button("Exécuter", ImVec2(110, 0)) || enter) {
        c.submitText(input);
        input[0] = '\0';
        ImGui::SetKeyboardFocusHere(-1);
    }
    ImGui::SameLine();
    if (ImGui::Button("Exemple", ImVec2(110, 0))) {
        std::snprintf(input, sizeof input, "%s", "Kenny ? Ouvre Chrome et cherche la meilleure équipe du monde");
    }
    ImGui::EndDisabled();
    bool simulate = c.simulate();
    if (ImGui::Checkbox("Simulation (n'exécute rien)", &simulate)) c.setSimulate(simulate);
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
    ImGui::TextColored(kGrey, "cherche… · ouvre <app> · ouvre Documents · crée un dossier… · ouvre-le");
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

    // Trois colonnes : écoute | radiographie | demande et journal.
    const float gap = 20.0f;
    const float col = (ImGui::GetContentRegionAvail().x - 2 * gap) / 3.0f;
    ImGui::BeginChild("ecoute", ImVec2(col, 0));
    drawVoicePanel(c);
    ImGui::EndChild();
    ImGui::SameLine(0, gap);
    ImGui::BeginChild("radio", ImVec2(col, 0));
    drawRadiography(c);
    ImGui::EndChild();
    ImGui::SameLine(0, gap);
    ImGui::BeginChild("demande", ImVec2(0, 0));
    drawRequestPanel(c);
    ImGui::EndChild();
    ImGui::End();
}

}  // namespace av::gui
