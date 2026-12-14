// tasm-nx (2026-12-08): start_menu.h.
#include "start_menu.h"

#include <algorithm>
#include <chrono>
#include <cfloat>
#include <cstdio>
#include <iterator>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>

#include "renut_engine/dlc_install.h"
#include "renut_engine/gpu/overlay/app_integration.h"
#if defined(__SWITCH__)
#include <switch.h>
#include "renut_engine/gpu/banjo_renut_deko3d.h"
#include "renut_engine/gpu/banjo_renut_tuning.h"
extern "C" unsigned RexSwitchProcessCoreMask(void);  // sdk/src/core/threading_switch.cpp
#endif

extern "C" const char* RexAppBuildShort(void);  // src/build_stamp.cpp (tasm-nx 2026-12-09)

namespace renut::gpu {
bool PipelineListLoaded();  // render/pipeline.h (tasm-nx 2026-12-09: loaded on a thread of its own)
}

// tasm-nx (2026-12-14, the user: "Hilangkan opsi start menu yes/no, semua pemain harus melalui start menu"): every player
// goes through the menu; tasm_start_menu is gone from the toml and the Settings. This one is for scripted emulator runs
// only (tools/run_ryujinx.ps1), not in the menu or the README.
REXCVAR_DEFINE_BOOL(tasm_diag_skip_start_menu, false, "Banjo/Diagnostics",
                    "Scripted runs only (tools/run_ryujinx.ps1): the game starts at once when every file is there");

namespace tasm {
namespace {

constexpr uint32_t kTitleId = 0x415608B5;

// The packages of the game, by their headers' names.
struct KnownDlc {
  const char* name;
  uint64_t size;
  bool unplayable;  // docs/tasm-notes.md 48
};
constexpr KnownDlc kKnownDlc[] = {
    {"Rhino Challenge", 25645056, false},
    {"Oscorp Search and Destroy Pack", 118603776, false},
    {"Stan Lee Adventure Pack", 121090048, false},
    {"Lizard Rampage Pack", 51695616, false},
};

enum Text {
  kStart, kSettings, kGameFiles, kDlc, kProgram, kUpdate, kData, kVideo, kCount, kMissing, kOtherProgram, kNotInstalled, kUnplayable,
  kOtherSize, kHelpMissing, kHelpProgram, kHelpUpdate, kHelpOther, kHelpReady, kKeys, kLoading, kPreparing, kShaders, kHelpShaders, kCores, kCoresOf, kHelpCores, kNeeds4, kTextCount
};
// The disc's languages, in game_menu_text.h's order. (%d of %d: found, expected.)
const char* const kText[5][kTextCount] = {
    {"Start", "Settings", "Game files", "DLC (optional)", "Program (Default.xex)", "Title update 2", "Game data (Data)", "Videos (Video)",
     "%d of %d files", "missing", "not the supported version", "not installed", "cannot be played yet", "size differs",
     "Game files are missing. Copy Default.xex, Data and Video from your own disc to:",
     "This Default.xex is not the version this port was made for. Use the one from the disc in:",
     "Title update 2 of the game is missing. Copy its file (TU_...) to:",
     "All files are there, but some differ in size. If the game stops, copy them again. The first:",
     "All game files are there.", "A / B: choose     -: check the files again", "Loading...", "Preparing...",
     "Shaders (deko3d_glsl.bin)",
     "The shader file is missing. Make deko3d_glsl.bin from your own game on a PC, copy it next to the NRO and start again:",
     "CPU cores", "%d of 4",
     "Started from the Album (3 cores, little memory). Install a forwarder with sphaira: pick tasm-nx, Install Forwarder, CPU Cores 4 (Advanced). Then start it from its HOME Menu icon.",
     "%d/4 cores, needs 4"},
    {"Jouer", "Paramètres", "Fichiers du jeu", "DLC (facultatif)", "Programme (Default.xex)", "Mise à jour 2 (Title Update)", "Données du jeu (Data)",
     "Vidéos (Video)", "%d fichiers sur %d", "absent", "version non prise en charge", "non installé", "pas encore jouable",
     "taille différente",
     "Il manque des fichiers du jeu. Copiez Default.xex, Data et Video de votre propre disque dans :",
     "Ce Default.xex n'est pas la version prévue pour ce portage. Utilisez celui du disque dans :",
     "Il manque la mise à jour 2 du jeu (Title Update). Copiez son fichier (TU_...) dans :",
     "Tous les fichiers sont là, mais certains n'ont pas la bonne taille. Si le jeu s'arrête, recopiez-les. Le premier :",
     "Tous les fichiers du jeu sont là.", "A / B : choisir     - : revérifier les fichiers", "Chargement...", "Préparation...",
     "Shaders (deko3d_glsl.bin)",
     "Il manque le fichier des shaders. Créez deko3d_glsl.bin depuis votre jeu sur un PC, copiez-le à côté du NRO et relancez :",
     "Cœurs du processeur", "%d sur 4",
     "Lancé depuis l'Album (3 cœurs, peu de mémoire). Installez un forwarder avec sphaira : choisissez tasm-nx, Install Forwarder, CPU Cores 4 (Advanced). Lancez-le ensuite depuis son icône du menu HOME.",
     "%d/4 cœurs, 4 requis"},
    {"Starten", "Einstellungen", "Spieldateien", "DLC (optional)", "Programm (Default.xex)", "Title Update 2", "Spieldaten (Data)",
     "Videos (Video)", "%d von %d Dateien", "fehlt", "nicht unterstützte Version", "nicht installiert", "noch nicht spielbar",
     "andere Größe",
     "Es fehlen Spieldateien. Kopiere Default.xex, Data und Video von deiner eigenen Disc nach:",
     "Diese Default.xex ist nicht die Version, für die dieser Port gemacht ist. Nimm die der Disc in:",
     "Title Update 2 des Spiels fehlt. Kopiere seine Datei (TU_...) nach:",
     "Alle Dateien sind da, aber einige haben eine andere Größe. Falls das Spiel anhält, kopiere sie neu. Die erste:",
     "Alle Spieldateien sind da.", "A / B: wählen     -: Dateien erneut prüfen", "Wird geladen...", "Wird vorbereitet...",
     "Shader (deko3d_glsl.bin)",
     "Die Shader-Datei fehlt. Erstelle deko3d_glsl.bin am PC aus deinem Spiel, kopiere sie neben die NRO und starte neu:",
     "CPU-Kerne", "%d von 4",
     "Aus dem Album gestartet (3 Kerne, wenig Speicher). Installiere mit sphaira einen Forwarder: tasm-nx wählen, Install Forwarder, CPU Cores 4 (Advanced). Starte ihn dann über sein Symbol im HOME-Menü.",
     "%d/4 Kerne, braucht 4"},
    {"Avvia", "Impostazioni", "File del gioco", "DLC (facoltativo)", "Programma (Default.xex)", "Aggiornamento 2 (Title Update)", "Dati del gioco (Data)",
     "Video (Video)", "%d file su %d", "mancante", "versione non supportata", "non installato", "non ancora giocabile",
     "dimensione diversa",
     "Mancano dei file del gioco. Copia Default.xex, Data e Video dal tuo disco in:",
     "Questo Default.xex non è la versione per cui è fatto questo port. Usa quello del disco in:",
     "Manca l'aggiornamento 2 del gioco (Title Update). Copia il suo file (TU_...) in:",
     "Tutti i file ci sono, ma alcuni hanno una dimensione diversa. Se il gioco si ferma, copiali di nuovo. Il primo:",
     "Tutti i file del gioco ci sono.", "A / B: scegli     -: ricontrolla i file", "Caricamento...", "Preparazione...",
     "Shader (deko3d_glsl.bin)",
     "Manca il file degli shader. Crea deko3d_glsl.bin dal tuo gioco su un PC, copialo accanto al file NRO e riavvia:",
     "Core della CPU", "%d su 4",
     "Avviato dall'Album (3 core, poca memoria). Installa un forwarder con sphaira: scegli tasm-nx, Install Forwarder, CPU Cores 4 (Advanced). Poi avvialo dalla sua icona nel menu HOME.",
     "%d/4 core, servono 4"},
    {"Empezar", "Ajustes", "Archivos del juego", "DLC (opcional)", "Programa (Default.xex)", "Actualización 2 (Title Update)", "Datos del juego (Data)",
     "Vídeos (Video)", "%d de %d archivos", "falta", "versión no compatible", "no instalado", "aún no se puede jugar",
     "tamaño distinto",
     "Faltan archivos del juego. Copia Default.xex, Data y Video de tu propio disco a:",
     "Este Default.xex no es la versión para la que se hizo este port. Usa el del disco en:",
     "Falta la actualización 2 del juego (Title Update). Copia su archivo (TU_...) a:",
     "Están todos los archivos, pero algunos tienen otro tamaño. Si el juego se detiene, cópialos de nuevo. El primero:",
     "Están todos los archivos del juego.", "A / B: elegir     -: volver a comprobar", "Cargando...", "Preparando...",
     "Shaders (deko3d_glsl.bin)",
     "Falta el archivo de shaders. Crea deko3d_glsl.bin con tu juego en un PC, cópialo junto al NRO y vuelve a empezar:",
     "Núcleos de la CPU", "%d de 4",
     "Iniciado desde el Álbum (3 núcleos, poca memoria). Instala un forwarder con sphaira: elige tasm-nx, Install Forwarder, CPU Cores 4 (Advanced). Luego inícialo desde su icono del menú HOME.",
     "%d/4 núcleos, necesita 4"},
};
std::string ShaderFile() {
#if defined(__SWITCH__)
  return rex::path_to_utf8(banjo::renut_gpu::NextToExecutable("deko3d_glsl.bin"));
#else
  return "deko3d_glsl.bin";
#endif
}

const char* Tr(const blur::MenuLook& look, Text id) { return kText[look.language < 5 ? look.language : 0][id]; }

constexpr ImVec4 kBad(0.96f, 0.33f, 0.30f, 1.0f);
constexpr ImVec4 kBack(0.012f, 0.016f, 0.020f, 1.0f);

ImU32 Color(const ImVec4& c, float alpha = 1.0f) { return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * alpha)); }

enum class Mark { kOk, kWarn, kBad, kAbsent };

// Drawn, not typed: the menu's fonts have no check mark.
void DrawMark(ImDrawList* dl, const blur::MenuLook& look, Mark mark, float x, float y, float s) {
  const float w = std::max(2.0f, s * 0.14f);
  if (mark == Mark::kOk) {
    const ImVec2 p[3] = {{x + s * 0.10f, y + s * 0.55f}, {x + s * 0.40f, y + s * 0.85f}, {x + s * 0.92f, y + s * 0.18f}};
    dl->AddPolyline(p, 3, Color(look.accent), ImDrawFlags_None, w);
  } else if (mark == Mark::kBad) {
    dl->AddLine({x + s * 0.18f, y + s * 0.18f}, {x + s * 0.82f, y + s * 0.82f}, Color(kBad), w);
    dl->AddLine({x + s * 0.82f, y + s * 0.18f}, {x + s * 0.18f, y + s * 0.82f}, Color(kBad), w);
  } else if (mark == Mark::kWarn) {
    dl->AddLine({x + s * 0.5f, y + s * 0.10f}, {x + s * 0.5f, y + s * 0.62f}, Color(look.warn), w);
    dl->AddCircleFilled({x + s * 0.5f, y + s * 0.85f}, w * 0.65f, Color(look.warn));
  } else {
    dl->AddLine({x + s * 0.2f, y + s * 0.5f}, {x + s * 0.8f, y + s * 0.5f}, Color(look.text_dim), w);
  }
}

bool Pressed(ImGuiKey a, ImGuiKey b, ImGuiKey c, bool repeat) {
  return ImGui::IsKeyPressed(a, repeat) || ImGui::IsKeyPressed(b, repeat) || ImGui::IsKeyPressed(c, repeat);
}

}  // namespace

StartMenuDialog::StartMenuDialog(rex::ui::ImGuiDrawer* drawer, blur::GameMenuDialog* settings)
    : rex::ui::ImGuiDialog(drawer), settings_(settings) {}

bool StartMenuDialog::Show(std::string game_root, std::function<void()> on_start) {
  root_ = std::move(game_root);
  const auto t0 = std::chrono::steady_clock::now();
  Check();
  REXLOG_INFO("start menu: files checked in {:.0f} ms",
              std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
  if (REXCVAR_GET(tasm_diag_skip_start_menu) && files_.Ready())
    return false;
  on_start_ = std::move(on_start);
  row_ = CanStart() ? 0 : 1;
  state_ = State::kMenu;
  return true;
}

bool StartMenuDialog::WantsFrame() const {
  // The loading text stays until the game has its Direct3D device; from then on the display keeps the last picture.
  return state_ == State::kMenu || (state_ == State::kLoading && !renut::gpu::GuestStarted());
}

void StartMenuDialog::Check() {
#if defined(__SWITCH__)
  cores_ = __builtin_popcount(RexSwitchProcessCoreMask());
  album_ = appletGetAppletType() != AppletType_Application;
#endif
  files_ = CheckGameFiles(root_);
  if ((!files_.update.Complete() || files_.update.other_size) && files_.program.Complete() &&
      renut::dlc::InstallTitleUpdate(kTitleId, kUpdateFile, kUpdateSize, rex::to_path(root_) / kUpdateFile))
    files_ = CheckGameFiles(root_);
#if defined(__SWITCH__)
  // tasm-nx (2026-12-12): the package is opened once a run, so a file copied meanwhile counts at the next start.
  files_.shaders_needed = !banjo::renut_gpu::deko3d::PackageBuiltIn();
  files_.shaders = banjo::renut_gpu::deko3d::PackageAvailable();
#endif
  const auto found = renut::dlc::ListPackages(kTitleId);
  dlc_.clear();
  for (const KnownDlc& k : kKnownDlc) {
    const auto it = std::find_if(found.begin(), found.end(), [&](const auto& p) { return p.name == k.name; });
    dlc_.push_back({k.name, it != found.end(), it != found.end() && it->size != k.size, k.unplayable});
  }
  auto log = [](const char* what, const FileGroup& g) {
    REXLOG_INFO("start menu: {}: {} of {} files, {} of another size{}{}{}{}", what, g.found, g.expected, g.other_size,
                g.first_missing.empty() ? "" : "; missing: ", g.first_missing,
                g.first_other.empty() ? "" : "; another size: ", g.first_other);
  };
  if (!files_.image.empty())
    REXLOG_INFO("start menu: disc image {}{}", files_.image, files_.image_other ? ": not this game's disc" : "");
  log("program", files_.program);
  log("title update", files_.update);
  if (files_.update.builtin)
    REXLOG_INFO("start menu: title update: the NRO's own (none on the card)");
  log("data", files_.data);
  log("video", files_.video);
  if (files_.shaders_needed)
    REXLOG_INFO("start menu: shaders (deko3d_glsl.bin): {}", files_.shaders ? "found" : "missing");
  for (const Dlc& d : dlc_)
    REXLOG_INFO("start menu: DLC {}: {}", d.name, !d.found ? "not installed" : d.other_size ? "another size" : "found");
  REXLOG_INFO("start menu: CPU cores: {} of 4{}", cores_, album_ ? " (started from the Album: Start locked)" : "");
}

void StartMenuDialog::Choose(int row) {
  if (row == 1) {
    settings_->Toggle();
  } else if (!CanStart() || !renut::gpu::PipelineListLoaded()) {
    REXLOG_INFO("start menu: Start not ready yet ({})", !files_.Ready() ? "files missing" : album_ ? "started from the Album" : "preparing");
  } else {  // tasm-nx (2026-12-09): and the renderer's preparation done
    REXLOG_INFO("start menu: start");
    state_ = State::kLoading;
    loading_frames_ = 0;
  }
}

void StartMenuDialog::DrawList(const blur::MenuLook& look, float x, float y, float width, float bottom) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  ImFont* font = ImGui::GetFont();
  const float px = look.size, line = px * 1.62f, small = look.text_size;
  auto heading = [&](const char* text) {
    dl->AddText(font, px, {x, y}, Color(look.accent), text);
    y += px * 1.35f;
    dl->AddLine({x, y}, {x + width, y}, Color(look.accent_dim), 2.0f);
    y += px * 0.35f;
  };
  auto item = [&](Mark mark, const char* name, const char* state) {
    DrawMark(dl, look, mark, x + px * 0.2f, y + px * 0.1f, px * 0.9f);
    dl->AddText(font, px, {x + px * 1.7f, y}, Color(mark == Mark::kAbsent ? look.text_dim : look.text), name);
    const float w = look.text_font->CalcTextSizeA(small, FLT_MAX, 0.0f, state).x;
    const ImVec4& c = mark == Mark::kBad ? kBad : mark == Mark::kWarn ? look.warn : look.text_dim;
    dl->AddText(look.text_font, small, {x + width - w, y + (px - small) * 0.7f}, Color(c), state);
    y += line;
  };

  heading(Tr(look, kGameFiles));
  if (!files_.program.Complete())
    item(Mark::kBad, Tr(look, kProgram), Tr(look, kMissing));
  else if (files_.program.other_size || files_.image_other)  // tasm-nx (2026-12-14): or a disc image of another game
    item(Mark::kBad, Tr(look, kProgram), Tr(look, kOtherProgram));
  else
    item(Mark::kOk, Tr(look, kProgram), files_.image.empty() ? "" : "ISO");
  item(files_.update.Complete() && !files_.update.other_size ? Mark::kOk : Mark::kBad, Tr(look, kUpdate),
       !files_.update.Complete() ? Tr(look, kMissing) : files_.update.other_size ? Tr(look, kOtherProgram) : "");
  auto group = [&](Text name, const FileGroup& g) {
    char count[96];
    std::snprintf(count, sizeof(count), Tr(look, kCount), g.found, g.expected);
    item(!g.Complete() ? Mark::kBad : g.other_size ? Mark::kWarn : Mark::kOk, Tr(look, name), count);
  };
  group(kData, files_.data);
  group(kVideo, files_.video);
  if (files_.shaders_needed)
    item(files_.shaders ? Mark::kOk : Mark::kBad, Tr(look, kShaders), files_.shaders ? "" : Tr(look, kMissing));
  y += px * 0.5f;
  heading(Tr(look, kDlc));
  for (const Dlc& d : dlc_) {
    if (!d.found)
      item(Mark::kAbsent, d.name, Tr(look, kNotInstalled));
    else if (d.other_size || d.unplayable)
      item(Mark::kWarn, d.name, Tr(look, d.other_size ? kOtherSize : kUnplayable));
    else
      item(Mark::kOk, d.name, "");
  }

  // What to do, at the panel's bottom.
  const bool ready = files_.Ready();
  const FileGroup& other = files_.data.other_size ? files_.data : files_.video;
  const bool program = files_.program.Complete() && (files_.program.other_size || files_.image_other);
  const bool update = files_.program.Complete() && files_.data.Complete() && files_.video.Complete() && !program && !ready;
  const bool shaders = files_.program.Complete() && files_.data.Complete() && files_.video.Complete() && !program &&
                       files_.update.Complete() && !files_.update.other_size && !files_.shaders;
  const Text id = shaders ? kHelpShaders : program ? kHelpProgram : update ? kHelpUpdate : !ready ? kHelpMissing
                  : album_ ? kHelpCores : other.other_size ? kHelpOther : kHelpReady;
  const std::string first = id == kHelpOther    ? other.first_other
                            : id == kHelpShaders ? ShaderFile()
                            : id == kHelpUpdate ? rex::path_to_utf8(renut::dlc::Folder())
                                                : root_;
  std::string help = Tr(look, id);
  if (id != kHelpReady && id != kHelpCores)
    help += "\n" + first;
  const float h = look.text_font->CalcTextSizeA(small, FLT_MAX, width, help.c_str()).y;
  dl->AddText(look.text_font, small, {x, bottom - h},
              Color(!ready || album_ ? kBad : id == kHelpOther ? look.warn : look.text_dim), help.c_str(), nullptr, width);
}

void StartMenuDialog::OnDraw(ImGuiIO& io) {
  if (!WantsFrame())
    return;
  if (!first_frame_logged_) {  // tasm-nx (2026-12-09): when the menu is on the display
    first_frame_logged_ = true;
    REXLOG_INFO("start menu: first frame (the pipeline list {})", renut::gpu::PipelineListLoaded() ? "loaded" : "loading");
  }
  const blur::MenuLook look = blur::GetMenuLook(io);
  const float w = io.DisplaySize.x, h = io.DisplaySize.y;
  ImDrawList* back = ImGui::GetBackgroundDrawList();
  back->AddRectFilled({0, 0}, {w, h}, Color(kBack));
  back->AddRectFilledMultiColor({0, 0}, {w, h * 0.5f}, Color(look.accent_dark, 0.55f), Color(look.accent_dark, 0.15f),
                                Color(look.accent_dark, 0.0f), Color(look.accent_dark, 0.0f));
  ImFont* font = look.font ? look.font : ImGui::GetFont();
  const float px = look.size, edge = w * 0.06f, top = h * 0.10f;

  if (state_ == State::kLoading) {
    const char* text = Tr(look, kLoading);
    const ImVec2 size = font->CalcTextSizeA(px, FLT_MAX, 0.0f, text);
    back->AddText(font, px, {(w - size.x) * 0.5f, (h - size.y) * 0.5f}, Color(look.text), text);
    // A few frames, so that the text is on the display while the game loads on this thread.
    if (++loading_frames_ == 4 && on_start_) {
      auto start = std::move(on_start_);
      on_start_ = nullptr;
      start();
    }
    return;
  }
  if (settings_->WantsFrame())
    return;  // the settings are over the plain background, and take every button

  // tasm-nx (2026-12-14, the user: "jika START tidak bisa dimulai, opsinya tidak bisa dipilih (nonaktif) jadi hanya bisa
  // membuka settings"): with files missing the cursor stays on Settings. (While the renderer prepares, Start can be
  // chosen and says so: it starts by itself in a moment.)
  if (CanStart() &&
      (Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp, ImGuiKey_UpArrow, true) ||
       Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown, ImGuiKey_DownArrow, true)))
    row_ = 1 - row_;
  if (!CanStart())
    row_ = 1;
  if (ImGui::IsKeyPressed(ImGuiKey_GamepadBack, false)) {
    Check();
    if (!CanStart())
      row_ = 1;  // tasm-nx (2026-12-14): Start cannot be chosen while it cannot start
  }
  // The accept button as ImGui takes it (A with input_nintendo_menus or the mapping by letter, else the bottom one).
  const ImGuiKey accept = io.ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceRight : ImGuiKey_GamepadFaceDown;
  int chosen = Pressed(accept, accept, ImGuiKey_Enter, false) ? row_ : -1;

  if (look.font)
    ImGui::PushFont(look.font, px);
  ImGui::SetNextWindowPos({0, 0}, ImGuiCond_Always);
  ImGui::SetNextWindowSize(io.DisplaySize, ImGuiCond_Always);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  if (ImGui::Begin("##tasm_start_menu", nullptr,
                   ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                       ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus)) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float left = w * 0.30f;
    // tasm-nx (2026-12-14, the user's board E): the title in Syncopate Bold, on two lines (the font is wide).
    float title_bottom = top + px * 1.5f;
    if (look.title_font) {
      const float ts = look.title_size;
      dl->AddText(look.title_font, ts, {edge, top}, Color(look.text), "THE AMAZING");
      dl->AddText(look.title_font, ts, {edge, top + ts * 1.15f}, Color(look.text), "SPIDER-MAN");
      title_bottom = top + ts * 2.45f;
    } else {
      dl->AddText(font, px, {edge, top}, Color(look.text), "The Amazing Spider-Man");
    }
    dl->AddRectFilled({edge, title_bottom}, {edge + px * 3.0f, title_bottom + 3.0f}, Color(look.accent));

    const float button_h = px * 2.6f;
    float y = h * 0.36f;
    for (int i = 0; i < 2; ++i) {
      // tasm-nx (2026-12-09, the user): the menu shows at once; Start waits for the pipeline list (loaded meanwhile).
      const bool preparing = i == 0 && CanStart() && !renut::gpu::PipelineListLoaded();
      const bool enabled = i == 1 || (CanStart() && !preparing);
      const ImVec2 a(edge, y), b(edge + left, y + button_h);
      ImGui::SetCursorScreenPos(a);
      if (ImGui::InvisibleButton(i == 0 ? "##start" : "##settings", {left, button_h}) && (i == 1 || CanStart())) {
        row_ = i;
        chosen = i;
      }
      const bool on = row_ == i;
      dl->AddRectFilled(a, b, Color(on && enabled ? look.accent_dim : look.panel), 8.0f);
      dl->AddRect(a, b, Color(on ? (enabled ? look.accent : look.text_dim) : look.accent_dark), 8.0f, 0, on ? 3.0f : 2.0f);
      dl->AddText(font, px, {a.x + px * 1.1f, y + (button_h - px) * 0.5f}, Color(look.text, enabled ? 1.0f : 0.35f),
                  Tr(look, i == 0 ? kStart : kSettings));
      if (preparing || (i == 0 && files_.Ready() && album_)) {
        // tasm-nx (2026-12-14, the user): the cores in use on the locked Start itself ("3/4 cores, needs 4").
        char cores[64];
        std::snprintf(cores, sizeof(cores), Tr(look, kNeeds4), cores_);
        const char* wait = preparing ? Tr(look, kPreparing) : cores;
        const float tw = look.text_font->CalcTextSizeA(look.text_size, FLT_MAX, 0.0f, wait).x;
        dl->AddText(look.text_font, look.text_size, {b.x - tw - px * 0.8f, y + (button_h - look.text_size) * 0.5f},
                    Color(look.text_dim), wait);
      }
      y += button_h + px * 0.7f;
    }

    const float panel_x = edge + left + w * 0.05f, panel_r = w - edge, panel_b = h * 0.88f, pad = px * 1.1f;
    dl->AddRectFilled({panel_x, top}, {panel_r, panel_b}, Color(look.panel, 0.85f), 10.0f);
    dl->AddRect({panel_x, top}, {panel_r, panel_b}, Color(look.accent_dark), 10.0f, 0, 2.0f);
    DrawList(look, panel_x + pad, top + pad * 0.8f, panel_r - panel_x - 2.0f * pad, panel_b - pad * 0.8f);

    const char* keys = Tr(look, kKeys);
    const float kw = look.text_font->CalcTextSizeA(look.text_size, FLT_MAX, 0.0f, keys).x;
    dl->AddText(look.text_font, look.text_size, {panel_r - kw, h * 0.915f}, Color(look.text_dim), keys);
    dl->AddText(look.text_font, look.text_size, {edge, h * 0.915f}, Color(look.text_dim), RexAppBuildShort());  // tasm-nx
  }
  ImGui::End();
  ImGui::PopStyleVar(2);
  if (look.font)
    ImGui::PopFont();
  if (chosen >= 0)
    Choose(chosen);
}

}  // namespace tasm
