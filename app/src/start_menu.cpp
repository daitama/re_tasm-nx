// tasm-nx (2026-12-08): start_menu.h.
#include "start_menu.h"

#include <algorithm>
#include <chrono>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iterator>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>

#include "renut_engine/dlc_install.h"
#include "tasm_wallpaper.h"
#include "tasm_qr_codes.h"  // re_tasm-nx: the QR cards (tools/make_qr.py)
#include "renut_engine/gpu/overlay/app_integration.h"
#if defined(__SWITCH__)
#include <switch.h>
#include "switch_shortcut/forwarder.h"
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
// tasm-nx (2026-12-14): for a screenshot of the Settings from a scripted run (which presses no button). 0: off; else the
// Settings open at the start menu's first frame on this category (1-4) of the Settings tab, or 5: Achievements.
REXCVAR_DEFINE_INT32(tasm_diag_open_settings, 0, "Banjo/Diagnostics", "Scripted runs only: open the Settings at once");
// tasm-nx (2026-12-14): scripted runs only: the in-game panel N seconds after the game's first picture, on a tab
// (tasm_diag_panel_tab: 0 Settings, 1 Achievements, 2 Controls).
REXCVAR_DEFINE_BOOL(tasm_require_four_cores, true, "TASM",
                    "Start stays locked with fewer than 4 CPU cores (a homebrew launch or a 3-core forwarder): the start "
                    "menu says how to install the HOME Menu icon with 4. false: Start with any number (emulator tests)");
REXCVAR_DEFINE_INT32(tasm_diag_open_panel, 0, "Banjo/Diagnostics", "Scripted runs only: open the in-game menu after N s");
REXCVAR_DEFINE_INT32(tasm_diag_panel_tab, 0, "Banjo/Diagnostics", "Scripted runs only: the in-game menu's tab");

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
  kOtherSize, kHelpMissing, kHelpProgram, kHelpUpdate, kHelpOther, kHelpReady, kKeys, kLoading, kPreparing, kShaders, kHelpShaders, kCores, kCoresOf, kHelpCores, kNeeds4,
  kInstall, kInstalling, kInstalled, kInstallFailed, kTextCount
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
     "Only 3 CPU cores. Open re_tasm-nx once from the Album and install its HOME Menu icon there (A), then start the game from that icon.",
     "%d/4 cores, needs 4",
     "INSTALL", "Installing...", "Installed: use the HOME Menu icon", "Failed: %s"},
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
     "Seulement 3 cœurs. Ouvrez re_tasm-nx une fois depuis l'Album et installez son icône du menu HOME (A), puis lancez le jeu depuis cette icône.",
     "%d/4 cœurs, 4 requis",
     "INSTALLER", "Installation...", "Install\xC3\xA9 : ic\xC3\xB4ne du menu HOME", "\xC3\x89""chec : %s"},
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
     "Nur 3 CPU-Kerne. Öffne re_tasm-nx einmal über das Album und installiere dort sein HOME-Menü-Symbol (A); starte das Spiel dann über dieses Symbol.",
     "%d/4 Kerne, braucht 4",
     "INSTALLIEREN", "Wird installiert...", "Installiert: HOME-Men\xC3\xBC-Symbol", "Fehler: %s"},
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
     "Solo 3 core. Apri re_tasm-nx una volta dall'Album e installa lì la sua icona del menu HOME (A), poi avvia il gioco da quell'icona.",
     "%d/4 core, servono 4",
     "INSTALLA", "Installazione...", "Installato: icona del menu HOME", "Errore: %s"},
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
     "Solo 3 núcleos. Abre re_tasm-nx una vez desde el Álbum e instala allí su icono del menú HOME (A); luego inicia el juego desde ese icono.",
     "%d/4 núcleos, necesita 4",
     "INSTALAR", "Instalando...", "Instalado: icono del men\xC3\xBA HOME", "Error: %s"},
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

bool Pressed(ImGuiKey a, ImGuiKey b, ImGuiKey c, bool repeat) {
  return ImGui::IsKeyPressed(a, repeat) || ImGui::IsKeyPressed(b, repeat) || ImGui::IsKeyPressed(c, repeat);
}

}  // namespace

StartMenuDialog::StartMenuDialog(rex::ui::ImGuiDrawer* drawer, blur::GameMenuDialog* settings,
                                 std::function<rex::ui::ImmediateDrawer*()> immediate)
    : rex::ui::ImGuiDialog(drawer), settings_(settings), immediate_(std::move(immediate)) {}

bool StartMenuDialog::Show(std::string game_root, std::function<void()> on_start) {
  root_ = std::move(game_root);
  const auto t0 = std::chrono::steady_clock::now();
  Check();
  REXLOG_INFO("start menu: files checked in {:.0f} ms",
              std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
  if (REXCVAR_GET(tasm_diag_skip_start_menu) && files_.Ready()) {
    watch_achievements_ = true;
    return false;
  }
  on_start_ = std::move(on_start);
  row_ = CanStart() ? 0 : 1;
  state_ = State::kMenu;
  return true;
}

bool StartMenuDialog::CoresLocked() const { return cores_ > 0 && cores_ < 4 && REXCVAR_GET(tasm_require_four_cores); }

bool StartMenuDialog::WantsFrame() const {
  // The loading text stays until the game has its Direct3D device; from then on the display keeps the last picture.
  return state_ == State::kMenu || (state_ == State::kLoading && !renut::gpu::GuestStarted()) || watch_achievements_ ||
         (!diag_panel_done_ && REXCVAR_GET(tasm_diag_open_panel) > 0);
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
  REXLOG_INFO("start menu: CPU cores: {} of 4{}", cores_,
              album_ ? " (started from the Album: Start locked)" : CoresLocked() ? " (Start locked: needs 4)" : "");
}

void StartMenuDialog::Choose(int row) {
  if (row == 1) {
    settings_->Toggle();
  } else if (album_) {
    if (install_ != 3 && install_ != 1 && install_ != 2) {
#if defined(__SWITCH__)
      REXLOG_INFO("start menu: install the HOME Menu icon ({})", g_forwarderSelfPath);
#endif
      install_ = 1;
    }
  } else if (!CanStart() || !renut::gpu::PipelineListLoaded()) {
    REXLOG_INFO("start menu: Start not ready yet ({})", !files_.Ready() ? "files missing" : album_ ? "started from the Album" : CoresLocked() ? "3 cores" : "preparing");
  } else {  // tasm-nx (2026-12-09): and the renderer's preparation done
    REXLOG_INFO("start menu: start");
    state_ = State::kLoading;
    watch_achievements_ = true;
    loading_frames_ = 0;
  }
}

// ---- tasm-nx (2026-12-14, the user: "Mulai apply design UInya"): board E's start menu --------------------------------
// Coordinates are the board's (1280x720), scaled to the display. The red band slants on the right with the title,
// Start / Settings and the files' checklist on it; the key art (the player's own nxeart) on the left; the install or
// 3-core guide over it when Start cannot start. The QR codes come later (no links yet).

namespace {

enum Text2 {
  kBaseGame, kReadyFiles, kReadyIso, kNotFound, kSelect, kCheckFiles, kDisclaimer, kFilesMissing,
  kHowTo, kHowToTitle, kStep1T, kStep1B, kStep2T, kStep2B, kStep3T, kStep3B, kStep4T, kStep4B,
  kCoreHead, kCoreTitle, kCoreText, kCore1T, kCore1B, kCore2T, kCore2B, kCore3T, kCore3B, kText2Count
};
const char* const kText2[5][kText2Count] = {
    {"Base game", "Ready \xC2\xB7 disc files", "Ready \xC2\xB7 ISO", "Not found", "Select", "Check files",
     "Unofficial fan port. Not affiliated with Activision, Marvel or Nintendo.", "files missing",
     "HOW TO INSTALL", "Copy your own copy of the game to the SD card",
     "A disc image (.iso)",
     "Copy the .iso into /switch/re_tasm-nx/game_root/. On a FAT32 card, split it first into parts of under 4 GB "
     "(name.iso.0, name.iso.1, ...).",
     "Or the extracted disc files", "Copy Default.xex and the Data and Video folders into the same folder.",
     "DLC (optional)", "Copy the extracted DLC packages into /switch/re_tasm-nx/dlc/. Any file name or subfolder works.",
     "Check again", "Press - here, or restart the port.",
     "3-CORE MODE", "Start the game from its HOME Menu icon",
     "This start has only 3 CPU cores (a homebrew launch, or a forwarder made with 3 cores). The game needs all 4 cores "
     "and the full memory of a game title.",
     "Open re_tasm-nx once from the Album",
     "Opened from the Album, it shows a text screen: press A there to add the game's icon to the HOME Menu.",
     "Start it from its HOME Menu icon", "Keep the NRO, game_root and dlc where they are: the icon opens the same files.",
     "Using sphaira instead?", "Install Forwarder with CPU Cores: 4 (Advanced) works too, and replaces a 3-core one."},
    {"Jeu de base", "Pr\xC3\xAAt \xC2\xB7 fichiers du disque", "Pr\xC3\xAAt \xC2\xB7 ISO", "Introuvable", "Choisir",
     "V\xC3\xA9rifier", "Portage non officiel fait par des fans. Sans lien avec Activision, Marvel ou Nintendo.",
     "fichiers manquants",
     "INSTALLATION", "Copiez votre propre exemplaire du jeu sur la carte SD",
     "Une image disque (.iso)",
     "Copiez le .iso dans /switch/re_tasm-nx/game_root/. Sur une carte FAT32, d\xC3\xA9""coupez-le d'abord en parties de moins "
     "de 4 Go (nom.iso.0, nom.iso.1, ...).",
     "Ou les fichiers extraits du disque", "Copiez Default.xex et les dossiers Data et Video dans ce m\xC3\xAAme dossier.",
     "DLC (facultatif)",
     "Copiez les paquets DLC extraits dans /switch/re_tasm-nx/dlc/. Tout nom de fichier ou sous-dossier convient.",
     "V\xC3\xA9rifier \xC3\xA0 nouveau", "Appuyez sur - ici, ou relancez le portage.",
     "MODE 3 C\xC5\x92URS", "Lancez le jeu depuis son ic\xC3\xB4ne du menu HOME",
     "Ce lancement n'a que 3 c\xC5\x93urs (homebrew, ou forwarder cr\xC3\xA9\xC3\xA9 avec 3 c\xC5\x93urs). Le jeu a besoin des 4 "
     "c\xC5\x93urs et de toute la m\xC3\xA9moire d'un titre.",
     "Ouvrez re_tasm-nx une fois depuis l'Album",
     "Ouvert depuis l'Album, il affiche un \xC3\xA9""cran de texte : appuyez sur A pour ajouter l'ic\xC3\xB4ne du jeu au menu HOME.",
     "Lancez-le depuis son ic\xC3\xB4ne", "Laissez le NRO, game_root et dlc o\xC3\xB9 ils sont : l'ic\xC3\xB4ne ouvre les m\xC3\xAAmes fichiers.",
     "Vous utilisez sphaira ?", "Install Forwarder avec CPU Cores : 4 (Advanced) fonctionne aussi et remplace un forwarder 3 c\xC5\x93urs."},
    {"Hauptspiel", "Bereit \xC2\xB7 Disc-Dateien", "Bereit \xC2\xB7 ISO", "Nicht gefunden", "Ausw\xC3\xA4hlen",
     "Dateien pr\xC3\xBC""fen", "Inoffizieller Fan-Port. Nicht verbunden mit Activision, Marvel oder Nintendo.",
     "Dateien fehlen",
     "INSTALLATION", "Kopiere dein eigenes Exemplar des Spiels auf die SD-Karte",
     "Ein Disc-Image (.iso)",
     "Kopiere die .iso nach /switch/re_tasm-nx/game_root/. Auf einer FAT32-Karte teile sie zuerst in Teile unter 4 GB "
     "(name.iso.0, name.iso.1, ...).",
     "Oder die entpackten Disc-Dateien", "Kopiere Default.xex und die Ordner Data und Video in denselben Ordner.",
     "DLC (optional)",
     "Kopiere die entpackten DLC-Pakete nach /switch/re_tasm-nx/dlc/. Jeder Dateiname und Unterordner geht.",
     "Erneut pr\xC3\xBC""fen", "Dr\xC3\xBC""cke hier -, oder starte den Port neu.",
     "3-KERN-MODUS", "Starte das Spiel \xC3\xBC""ber sein HOME-Men\xC3\xBC-Symbol",
     "Dieser Start hat nur 3 CPU-Kerne (Homebrew-Start oder ein Forwarder mit 3 Kernen). Das Spiel braucht alle 4 Kerne "
     "und den vollen Speicher eines Spieltitels.",
     "\xC3\x96""ffne re_tasm-nx einmal \xC3\xBC""ber das Album",
     "Aus dem Album ge\xC3\xB6""ffnet erscheint ein Textbildschirm: dort A dr\xC3\xBC""cken, um das Symbol des Spiels im HOME-Men\xC3\xBC anzulegen.",
     "Starte es \xC3\xBC""ber sein Symbol", "Lass NRO, game_root und dlc, wo sie sind: das Symbol \xC3\xB6""ffnet dieselben Dateien.",
     "Lieber sphaira?", "Install Forwarder mit CPU Cores: 4 (Advanced) geht auch und ersetzt einen 3-Kern-Forwarder."},
    {"Gioco base", "Pronto \xC2\xB7 file del disco", "Pronto \xC2\xB7 ISO", "Non trovato", "Scegli", "Controlla i file",
     "Port non ufficiale fatto da fan. Non affiliato con Activision, Marvel o Nintendo.", "file mancanti",
     "INSTALLAZIONE", "Copia la tua copia del gioco sulla scheda SD",
     "Un'immagine disco (.iso)",
     "Copia il .iso in /switch/re_tasm-nx/game_root/. Su una scheda FAT32, dividilo prima in parti sotto i 4 GB "
     "(nome.iso.0, nome.iso.1, ...).",
     "Oppure i file estratti dal disco", "Copia Default.xex e le cartelle Data e Video nella stessa cartella.",
     "DLC (facoltativi)",
     "Copia i pacchetti DLC estratti in /switch/re_tasm-nx/dlc/. Va bene qualsiasi nome di file o sottocartella.",
     "Controlla di nuovo", "Premi - qui, o riavvia il port.",
     "MODALIT\xC3\x80 3 CORE", "Avvia il gioco dalla sua icona nel menu HOME",
     "Questo avvio ha solo 3 core (homebrew, o un forwarder creato con 3 core). Il gioco ha bisogno di tutti e 4 i core "
     "e di tutta la memoria di un titolo.",
     "Apri re_tasm-nx una volta dall'Album",
     "Aperto dall'Album, mostra una schermata di testo: premi A per aggiungere l'icona del gioco al menu HOME.",
     "Avvialo dalla sua icona", "Lascia NRO, game_root e dlc dove sono: l'icona apre gli stessi file.",
     "Usi sphaira?", "Install Forwarder con CPU Cores: 4 (Advanced) funziona anche e sostituisce uno a 3 core."},
    {"Juego base", "Listo \xC2\xB7 archivos del disco", "Listo \xC2\xB7 ISO", "No encontrado", "Elegir",
     "Comprobar archivos", "Port no oficial hecho por fans. Sin relaci\xC3\xB3n con Activision, Marvel ni Nintendo.",
     "faltan archivos",
     "C\xC3\x93MO INSTALAR", "Copia tu propia copia del juego a la tarjeta SD",
     "Una imagen de disco (.iso)",
     "Copia el .iso en /switch/re_tasm-nx/game_root/. En una tarjeta FAT32, div\xC3\xAD""delo antes en partes de menos de "
     "4 GB (nombre.iso.0, nombre.iso.1, ...).",
     "O los archivos extra\xC3\xAD""dos del disco", "Copia Default.xex y las carpetas Data y Video en esa misma carpeta.",
     "DLC (opcional)",
     "Copia los paquetes DLC extra\xC3\xAD""dos en /switch/re_tasm-nx/dlc/. Sirve cualquier nombre de archivo o subcarpeta.",
     "Comprobar de nuevo", "Pulsa - aqu\xC3\xAD, o reinicia el port.",
     "MODO 3 N\xC3\x9A""CLEOS", "Inicia el juego desde su icono del men\xC3\xBA HOME",
     "Este inicio solo tiene 3 n\xC3\xBA""cleos (homebrew, o un forwarder creado con 3 n\xC3\xBA""cleos). El juego necesita los 4 "
     "n\xC3\xBA""cleos y toda la memoria de un t\xC3\xAD""tulo.",
     "Abre re_tasm-nx una vez desde el \xC3\x81""lbum",
     "Abierto desde el \xC3\x81""lbum, muestra una pantalla de texto: pulsa A para a\xC3\xB1""adir el icono del juego al men\xC3\xBA HOME.",
     "In\xC3\xAD""cialo desde su icono", "Deja el NRO, game_root y dlc donde est\xC3\xA1n: el icono abre los mismos archivos.",
     "\xC2\xBFUsas sphaira?", "Install Forwarder con CPU Cores: 4 (Advanced) tambi\xC3\xA9n sirve y sustituye uno de 3 n\xC3\xBA""cleos."},
};
const char* Tr2(const blur::MenuLook& look, Text2 id) { return kText2[look.language < 5 ? look.language : 0][id]; }
constexpr const char* kDlcShort[] = {"Rhino", "Oscorp", "Stan Lee", "Lizard Rampage"};

ImU32 Rgba(int r, int g, int b, float a = 1.0f) { return IM_COL32(r, g, b, int(a * 255.0f + 0.5f)); }
constexpr int kNavyR = 0x0d, kNavyG = 0x1b, kNavyB = 0x3d;

// Text with the letters spread (CSS letter-spacing, in ems); its width.
float SpacedWidth(ImFont* f, float size, const char* text, float em) {
  float w = 0.0f;
  for (const char* p = text; *p;) {
    const char* next = p + 1;
    while (*next && (uint8_t(*next) & 0xC0) == 0x80)
      ++next;
    w += f->CalcTextSizeA(size, FLT_MAX, 0.0f, p, next).x + (*next ? size * em : 0.0f);
    p = next;
  }
  return w;
}
void SpacedText(ImDrawList* dl, ImFont* f, float size, ImVec2 at, ImU32 col, const char* text, float em) {
  for (const char* p = text; *p;) {
    const char* next = p + 1;
    while (*next && (uint8_t(*next) & 0xC0) == 0x80)
      ++next;
    dl->AddText(f, size, at, col, p, next);
    at.x += f->CalcTextSizeA(size, FLT_MAX, 0.0f, p, next).x + size * em;
    p = next;
  }
}

void DrawCheck(ImDrawList* dl, ImVec2 a, float s, ImU32 col, float width) {
  const ImVec2 p[3] = {{a.x + s * 0.21f, a.y + s * 0.52f}, {a.x + s * 0.38f, a.y + s * 0.70f},
                       {a.x + s * 0.79f, a.y + s * 0.29f}};
  dl->AddPolyline(p, 3, col, ImDrawFlags_None, width);
}

}  // namespace

void StartMenuDialog::LoadWallpaper() {
  wallpaper_tried_ = true;
  rex::ui::ImmediateDrawer* drawer = immediate_ ? immediate_() : nullptr;
  if (!drawer)
    return;
  const std::filesystem::path cache = std::filesystem::path(root_).parent_path() / "cache" / "nxeart";
  Picture art = LoadNxeartPicture(root_, cache.string(), "nxeslot.jpg");
  if (art.empty())
    return;
  // The board's: its right edge fades out over 120 of its 945 board pixels.
  const int w = art.width, h = art.height, fade = std::max(1, w * 120 / 945);
  for (int y = 0; y < h; ++y)
    for (int x = std::max(0, w - fade); x < w; ++x) {
      uint8_t& a = art.rgba[(size_t(y) * w + x) * 4 + 3];
      a = uint8_t(a * float(w - 1 - x) / float(fade));
    }
  art_ = drawer->CreateTexture(uint32_t(w), uint32_t(h), rex::ui::ImmediateTextureFilter::kLinear, false, art.rgba.data());
  // The fill behind it: the art cut to 16:9, averaged down to 32x18 and drawn stretched (a blur, for free).
  const Picture& fill = art;  // (the fade above touched the alpha only)
  const int cw = 32, ch = 18, crop_h = std::min(h, w * 9 / 16), top = (h - crop_h) / 2;
  // tasm-nx (2026-12-15): not "small", a macro of the Windows headers (rpcndr.h) in the PC build
  std::vector<uint8_t> cells(size_t(cw) * ch * 4);
  for (int y = 0; y < ch; ++y)
    for (int x = 0; x < cw; ++x) {
      const int x0 = x * w / cw, x1 = std::max(x0 + 1, (x + 1) * w / cw);
      const int y0 = top + y * crop_h / ch, y1 = std::max(y0 + 1, top + (y + 1) * crop_h / ch);
      uint32_t sum[3] = {}, n = 0;
      for (int sy = y0; sy < y1; ++sy)
        for (int sx = x0; sx < x1; ++sx, ++n)
          for (int c = 0; c < 3; ++c)
            sum[c] += fill.rgba[(size_t(sy) * w + sx) * 4 + c];
      for (int c = 0; c < 3; ++c)
        cells[(size_t(y) * cw + x) * 4 + c] = uint8_t(sum[c] / std::max(1u, n));
      cells[(size_t(y) * cw + x) * 4 + 3] = 255;
    }
  fill_ = drawer->CreateTexture(cw, ch, rex::ui::ImmediateTextureFilter::kLinear, false, cells.data());
  // The Settings' background (board E): nxebg, the web over the buildings (1920x1080), halved.
  Picture web = LoadNxeartPicture(root_, cache.string(), "nxebg.jpg");
  if (!web.empty()) {
    const int hw = std::max(1, web.width / 2), hh = std::max(1, web.height / 2);
    std::vector<uint8_t> half(size_t(hw) * hh * 4);
    for (int y = 0; y < hh; ++y)
      for (int x = 0; x < hw; ++x)
        for (int c = 0; c < 4; ++c) {
          const auto px = [&](int dx, int dy) {
            return uint32_t(web.rgba[(size_t(std::min(web.height - 1, y * 2 + dy)) * web.width +
                                      size_t(std::min(web.width - 1, x * 2 + dx))) * 4 + c]);
          };
          half[(size_t(y) * hw + x) * 4 + c] = uint8_t((px(0, 0) + px(1, 0) + px(0, 1) + px(1, 1)) / 4);
        }
    web_ = drawer->CreateTexture(uint32_t(hw), uint32_t(hh), rex::ui::ImmediateTextureFilter::kLinear, false,
                                 half.data());
  }
}

void StartMenuDialog::DrawBack(const blur::MenuLook& look, ImDrawList* dl, float w, float h, bool settings) {
  const float s = h / 720.0f;
  if (settings) {
    // Board E's Settings: the web over the buildings under a 30 % navy, or the navy alone.
    if (files_.Ready() && web_)
      dl->AddImage(reinterpret_cast<ImTextureID>(web_.get()), {0, 0}, {w, h});
    else
      dl->AddRectFilledMultiColor({0, 0}, {w, h}, Rgba(0x1d, 0x2a, 0x44), Rgba(0x0b, 0x12, 0x24),
                                  Rgba(0x05, 0x08, 0x0f), Rgba(0x0b, 0x12, 0x24));
    dl->AddRectFilled({0, 0}, {w, h}, Rgba(10, 22, 52, 0.30f));
    (void)look;
    return;
  }
  const bool art = files_.Ready() && art_ && fill_;
  if (art) {
    dl->AddImage(reinterpret_cast<ImTextureID>(fill_.get()), {0, 0}, {w, h}, {0, 0}, {1, 1}, Rgba(150, 150, 150));
    // artX -230, artY -35, 112% of 945x720 (the board's values).
    const float aw = 945.0f * 1.12f * s, ah = 720.0f * 1.12f * s;
    const ImVec2 a(-230.0f * s, -35.0f * s);
    dl->AddImage(reinterpret_cast<ImTextureID>(art_.get()), a, {a.x + aw, a.y + ah});
  } else {
    dl->AddRectFilledMultiColor({0, 0}, {w, h}, Rgba(0x1d, 0x2a, 0x44), Rgba(0x0b, 0x12, 0x24), Rgba(0x05, 0x08, 0x0f),
                                Rgba(0x0b, 0x12, 0x24));
  }
  // The shade: 10% navy on the top half, to 70% at the bottom.
  dl->AddRectFilled({0, 0}, {w, h * 0.5f}, Rgba(10, 22, 52, 0.10f));
  dl->AddRectFilledMultiColor({0, h * 0.5f}, {w, h}, Rgba(10, 22, 52, 0.10f), Rgba(10, 22, 52, 0.10f),
                              Rgba(10, 22, 52, 0.70f), Rgba(10, 22, 52, 0.70f));
  (void)look;
}

float StartMenuDialog::DrawGuide(const blur::MenuLook& look, ImDrawList* dl, float s, bool cores) {
  ImFont* body = look.text_font;
  ImFont* bold = look.font ? look.font : ImGui::GetFont();
  const ImU32 accent = Color(look.accent), white = Rgba(255, 255, 255), soft = Rgba(0xdf, 0xe6, 0xf3);
  const float x = 40.0f * s, y0 = 60.0f * s, width = 560.0f * s, padx = 24.0f * s, pady = 22.0f * s;
  const float inner = width - 2.0f * padx - 4.0f * s, gap = 14.0f * s;
  struct Step { Text2 title, text; };
  const Step install[] = {{kStep1T, kStep1B}, {kStep2T, kStep2B}, {kStep3T, kStep3B}, {kStep4T, kStep4B}};
  const Step core[] = {{kCore1T, kCore1B}, {kCore2T, kCore2B}, {kCore3T, kCore3B}};
  const Step* steps = cores ? core : install;
  const int count = cores ? 3 : 4;
  const ImU32 head_col = cores ? Rgba(0xff, 0xd2, 0x3f) : Rgba(0xff, 0xe3, 0xe7);
  // Twice: measured, then drawn over its panel.
  float height = 0.0f;
  for (int pass = 0; pass < 2; ++pass) {
    const bool draw = pass == 1;
    if (draw) {
      const ImVec2 a(x, y0), b(x + width, y0 + height);
      dl->AddRectFilled(a, b, Rgba(kNavyR, kNavyG, kNavyB, 0.86f), 8.0f * s);
      dl->AddRect(a, b, Rgba(255, 255, 255, 0.16f), 8.0f * s, 0, 1.0f);
      dl->AddRectFilled(a, {a.x + 4.0f * s, b.y}, cores ? head_col : accent, 8.0f * s, ImDrawFlags_RoundCornersLeft);
    }
    float y = y0 + pady;
    const float tx = x + 4.0f * s + padx;
    if (draw)
      SpacedText(dl, body, 12.0f * s, {tx, y}, head_col, Tr2(look, cores ? kCoreHead : kHowTo), 0.18f);
    y += 12.0f * s * 1.3f + gap;
    const char* title = Tr2(look, cores ? kCoreTitle : kHowToTitle);
    const float th = bold->CalcTextSizeA(22.0f * s, FLT_MAX, inner, title).y;
    if (draw)
      dl->AddText(bold, 22.0f * s, {tx, y}, white, title, nullptr, inner);
    y += th + gap;
    if (cores) {
      const char* intro = Tr2(look, kCoreText);
      const float ih = body->CalcTextSizeA(13.0f * s, FLT_MAX, inner, intro).y;
      if (draw)
        dl->AddText(body, 13.0f * s, {tx, y}, soft, intro, nullptr, inner);
      y += ih + gap;
    }
    for (int i = 0; i < count; ++i) {
      const float num = 26.0f * s, sx = tx + num + 12.0f * s, sw = inner - num - 12.0f * s;
      const char* st = Tr2(look, steps[i].title);
      const char* sb = Tr2(look, steps[i].text);
      const float h1 = bold->CalcTextSizeA(15.0f * s, FLT_MAX, sw, st).y;
      const float h2 = body->CalcTextSizeA(13.0f * s, FLT_MAX, sw, sb).y;
      if (draw) {
        dl->AddCircleFilled({tx + num * 0.5f, y + num * 0.5f}, num * 0.5f, accent);
        char n[4] = {char('1' + i), 0};
        const ImVec2 ns = bold->CalcTextSizeA(13.0f * s, FLT_MAX, 0.0f, n);
        dl->AddText(bold, 13.0f * s, {tx + (num - ns.x) * 0.5f, y + (num - ns.y) * 0.5f}, white, n);
        dl->AddText(bold, 15.0f * s, {sx, y + 3.0f * s}, white, st, nullptr, sw);
        dl->AddText(body, 13.0f * s, {sx, y + 3.0f * s + h1 + 4.0f * s}, soft, sb, nullptr, sw);
      }
      y += std::max(num, 3.0f * s + h1 + 4.0f * s + h2) + (i + 1 < count ? gap : 0.0f);
    }
    height = y + pady - y0;
  }
  return y0 + height;
}

void StartMenuDialog::OnDraw(ImGuiIO& io) {
#if defined(__SWITCH__)
  // tasm-nx (2026-12-19): INSTALL, a frame after it was chosen (that frame shows "Installing..."); a few seconds.
  if (install_ == 2) {
    appletSetCpuBoostMode(ApmCpuBoostMode_FastLoad);
    char err[256] = "";
    const bool ok = TasmInstallShortcut(nullptr, err, sizeof(err));
    appletSetCpuBoostMode(ApmCpuBoostMode_Normal);
    install_ = ok ? 3 : 4;
    // The note beside INSTALL is short: the result code alone (the whole message is in the log).
    const char* code = std::strstr(err, "(0x");
    install_error_ = code ? std::string(code + 1, std::min<size_t>(10, std::strlen(code + 1))) : std::string(err).substr(0, 40);
    if (ok)
      REXLOG_INFO("start menu: the HOME Menu icon is installed");
    else
      REXLOG_ERROR("start menu: the HOME Menu icon could not be installed: {}", err);
  } else if (install_ == 1) {
    install_ = 2;
  }
#endif
  // tasm-nx (2026-12-14): while the game loads, its achievements kept for the next start's Achievements tab (the game
  // menu's dialog gets no frame while closed). A few seconds past the game's first picture at most.
  if (watch_achievements_) {
    settings_->KeepAchievementCache();
    if (settings_->AchievementsKept() || (renut::gpu::GuestStarted() && ++watch_frames_ > 600))
      watch_achievements_ = false;
  }
  if (!diag_panel_done_ && REXCVAR_GET(tasm_diag_open_panel) > 0 && renut::gpu::GuestStarted()) {
    if (!diag_panel_frames_) {
      diag_panel_frames_ = 1;
      diag_panel_since_ = ImGui::GetTime();
    }
    if (ImGui::GetTime() - diag_panel_since_ >= double(REXCVAR_GET(tasm_diag_open_panel))) {
      diag_panel_done_ = true;
      settings_->DiagOpenPanel(REXCVAR_GET(tasm_diag_panel_tab));
    }
  }
  if (!(state_ == State::kMenu || (state_ == State::kLoading && !renut::gpu::GuestStarted())))
    return;
  if (!first_frame_logged_) {  // tasm-nx (2026-12-09): when the menu is on the display
    first_frame_logged_ = true;
    REXLOG_INFO("start menu: first frame (the pipeline list {})", renut::gpu::PipelineListLoaded() ? "loaded" : "loading");
  }
  const blur::MenuLook look = blur::GetMenuLook(io);
  const float w = io.DisplaySize.x, h = io.DisplaySize.y, s = h / 720.0f;
  if (!wallpaper_tried_ && files_.program.Complete())
    LoadWallpaper();
  ImDrawList* back = ImGui::GetBackgroundDrawList();
  DrawBack(look, back, w, h, state_ == State::kMenu && settings_->WantsFrame());
  ImFont* font = look.font ? look.font : ImGui::GetFont();
  ImFont* small_font = look.text_font;
  const float px = look.size;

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
  if (!diag_settings_done_ && REXCVAR_GET(tasm_diag_open_settings) > 0) {
    diag_settings_done_ = true;
    settings_->DiagOpenCategory(REXCVAR_GET(tasm_diag_open_settings) - 1);
    Choose(1);
  }
  if (settings_->WantsFrame())
    return;  // the settings are over the background, and take every button

  // tasm-nx (2026-12-14, the user: "jika START tidak bisa dimulai, opsinya tidak bisa dipilih (nonaktif) jadi hanya bisa
  // membuka settings"): with Start locked the cursor stays on Settings. (While the renderer prepares, Start can be
  // chosen and says so: it starts by itself in a moment.)
  if (CanStart() &&
      (Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp, ImGuiKey_UpArrow, true) ||
       Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown, ImGuiKey_DownArrow, true)))
    row_ = 1 - row_;
  if (!StartUsable())
    row_ = 1;
  if (ImGui::IsKeyPressed(ImGuiKey_GamepadBack, false)) {
    Check();
    wallpaper_tried_ = false;
    if (!StartUsable())
      row_ = 1;
  }
  // The accept button as ImGui takes it (A with input_nintendo_menus or the mapping by letter, else the bottom one).
  const ImGuiKey accept = io.ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceRight : ImGuiKey_GamepadFaceDown;
  int chosen = Pressed(accept, accept, ImGuiKey_Enter, false) ? row_ : -1;

  ImGui::SetNextWindowPos({0, 0}, ImGuiCond_Always);
  ImGui::SetNextWindowSize(io.DisplaySize, ImGuiCond_Always);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  if (ImGui::Begin("##tasm_start_menu", nullptr,
                   ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                       ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus)) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 accent = Color(look.accent), white = Rgba(255, 255, 255), navy = Rgba(kNavyR, kNavyG, kNavyB);
    const ImU32 pink = Rgba(0xff, 0xe3, 0xe7), soft = Rgba(0xdf, 0xe6, 0xf3), yellow = Rgba(0xff, 0xd2, 0x3f);
    const bool light = look.accent.x * 0.3f + look.accent.y * 0.59f + look.accent.z * 0.11f > 0.6f;
    const ImU32 on_white = light ? Rgba(0x14, 0x18, 0x21) : accent;
    auto at = [&](float bx, float by) { return ImVec2(bx * s, by * s); };

    // The band: 700x820 at right -140, top -40, slanted 12 degrees about its middle; navy then white strips left of it.
    {
      const float k = 0.21256f, cy = 370.0f;  // tan(12 deg)
      auto quad = [&](float dx, ImU32 col) {
        const ImVec2 p[4] = {at(720.0f + dx + (-40.0f - cy) * k, -40.0f), at(1420.0f + dx + (-40.0f - cy) * k, -40.0f),
                             at(1420.0f + dx + (780.0f - cy) * k, 780.0f), at(720.0f + dx + (780.0f - cy) * k, 780.0f)};
        dl->AddConvexPolyFilled(p, 4, col);
      };
      quad(-24.0f, white);
      quad(-18.0f, navy);
      quad(0.0f, accent);
    }

    // The title: centred over 704-1264.
    {
      const float cx = 984.0f * s;
      const char* port = "RECOMPILED SWITCH PORT";
      const float pw = SpacedWidth(small_font, 13.0f * s, port, 0.28f);
      SpacedText(dl, small_font, 13.0f * s, {cx - pw * 0.5f, 60.0f * s}, pink, port, 0.28f);
      ImFont* tf = look.title_font ? look.title_font : font;
      const float ts = 56.0f * s, line = ts * 1.05f;
      float y = 86.0f * s;
      for (const char* l : {"THE AMAZING", "SPIDER-MAN"}) {
        const float lw = tf->CalcTextSizeA(ts, FLT_MAX, 0.0f, l).x;
        dl->AddText(tf, ts, {cx - lw * 0.5f, y}, white, l);
        y += line;
      }
      const char* by = "by DnD";
      const float bw = SpacedWidth(font, 15.0f * s, by, 0.06f);
      SpacedText(dl, font, 15.0f * s, {1264.0f * s - bw, y + 2.0f * s}, pink, by, 0.06f);
    }

    // Start and Settings: 340x62 at 814, from 240, 12 apart.
    for (int i = 0; i < 2; ++i) {
      const bool preparing = i == 0 && CanStart() && !renut::gpu::PipelineListLoaded();
      const bool off = i == 0 && !StartUsable();
      const ImVec2 a = at(814.0f, 240.0f + i * 74.0f), b(a.x + 340.0f * s, a.y + 62.0f * s);
      ImGui::SetCursorScreenPos(a);
      if (ImGui::InvisibleButton(i == 0 ? "##start" : "##settings", {b.x - a.x, b.y - a.y}) && !off) {
        row_ = i;
        chosen = i;
      }
      const bool on = row_ == i && !off;
      if (on) {
        dl->AddRectFilled({a.x + 6.0f * s, a.y + 6.0f * s}, {b.x + 6.0f * s, b.y + 6.0f * s}, navy, 4.0f * s);
        dl->AddRectFilled(a, b, white, 4.0f * s);
      } else {
        dl->AddRectFilled(a, b, Rgba(0, 0, 0, 0.25f), 4.0f * s);
      }
      const char* label = Tr(look, i == 0 ? (album_ ? kInstall : kStart) : kSettings);
      std::string upper(label);
      for (char& c : upper)
        if (c >= 'a' && c <= 'z')
          c = char(c - 'a' + 'A');
      const float ls = 24.0f * s;
      const ImU32 col = on ? on_white : off ? Rgba(255, 255, 255, 0.55f) : white;
      SpacedText(dl, font, ls, {a.x + 20.0f * s, a.y + (62.0f * s - ls) * 0.5f}, col, upper.c_str(), 0.06f);
      // The note on the right: why Start cannot start, or that it is getting ready.
      char note[160] = "";
      if (i == 0 && album_ && (install_ == 1 || install_ == 2))
        std::snprintf(note, sizeof(note), "%s", Tr(look, kInstalling));
      else if (i == 0 && album_ && install_ == 3)
        std::snprintf(note, sizeof(note), "%s", Tr(look, kInstalled));
      else if (i == 0 && album_ && install_ == 4)
        std::snprintf(note, sizeof(note), Tr(look, kInstallFailed), install_error_.c_str());
      else if (i == 0 && album_)
        std::snprintf(note, sizeof(note), Tr(look, kNeeds4), cores_);
      else if (preparing)
        std::snprintf(note, sizeof(note), "%s", Tr(look, kPreparing));
      else if (off && files_.Ready() && (album_ || CoresLocked()))
        std::snprintf(note, sizeof(note), Tr(look, kNeeds4), cores_);
      else if (off)
        std::snprintf(note, sizeof(note), "%s", Tr2(look, kFilesMissing));
      if (note[0]) {
        const float ns = 12.0f * s, nw = small_font->CalcTextSizeA(ns, FLT_MAX, 0.0f, note).x;
        dl->AddText(small_font, ns, {b.x - 20.0f * s - nw, a.y + (62.0f * s - ns) * 0.5f},
                    on ? Rgba(0x4b, 0x55, 0x63) : Rgba(0xc3, 0xcf, 0xe4, 0.85f), note);
      }
    }

    // The files: 340 wide at 814, from 418.
    {
      const float x = 814.0f * s, y0 = 418.0f * s, width = 340.0f * s, pad = 16.0f * s, inner = width - 2.0f * pad;
      const bool base = files_.program.Complete() && !files_.image_other && files_.data.Complete() &&
                        files_.video.Complete();
      // What stops Start, as the old list said it (the reason and where): only when the base game is there but
      // something is wrong; with no base game the install guide says it.
      std::string note;
      if (!files_.Ready() && files_.program.Complete()) {
        const bool program = files_.program.other_size || files_.image_other;
        const bool shaders = !program && files_.data.Complete() && files_.video.Complete() && files_.update.Complete() &&
                             !files_.update.other_size && !files_.shaders;
        const bool update = !program && !shaders && files_.data.Complete() && files_.video.Complete();
        const Text id = shaders ? kHelpShaders : program ? kHelpProgram : update ? kHelpUpdate : kHelpMissing;
        note = std::string(Tr(look, id)) + "\n" +
               (id == kHelpShaders  ? ShaderFile()
                : id == kHelpUpdate ? rex::path_to_utf8(renut::dlc::Folder())
                : !files_.data.Complete() ? files_.data.first_missing
                : !files_.video.Complete() ? files_.video.first_missing
                                           : root_);
      } else if (files_.Ready() && (files_.data.other_size || files_.video.other_size)) {
        const FileGroup& other = files_.data.other_size ? files_.data : files_.video;
        note = std::string(Tr(look, kHelpOther)) + "\n" + other.first_other;
      }
      const float note_h = note.empty() ? 0.0f : small_font->CalcTextSizeA(12.0f * s, FLT_MAX, inner, note.c_str()).y;
      const int rows = (int(dlc_.size()) + 1) / 2;
      const float height = pad + 26.0f * s + (note.empty() ? 0.0f : 10.0f * s + note_h) + 10.0f * s + 1.0f + 10.0f * s +
                           11.0f * s * 1.3f + 10.0f * s + rows * 16.0f * s + std::max(0, rows - 1) * 6.0f * s + pad;
      dl->AddRectFilled({x, y0}, {x + width, y0 + height}, Rgba(0, 0, 0, 0.28f), 8.0f * s);
      float y = y0 + pad;
      const float bx = x + pad, box = 26.0f * s;
      dl->AddRectFilled({bx, y}, {bx + box, y + box}, base ? white : yellow, 4.0f * s);
      if (base)
        DrawCheck(dl, {bx, y}, box, accent, 3.0f * s);
      const float bs = 17.0f * s;
      dl->AddText(font, bs, {bx + box + 12.0f * s, y + (box - bs) * 0.5f}, white, Tr2(look, kBaseGame));
      const char* state = !base ? Tr2(look, kNotFound) : files_.image.empty() ? Tr2(look, kReadyFiles) : Tr2(look, kReadyIso);
      const float ss = 13.0f * s, sw = small_font->CalcTextSizeA(ss, FLT_MAX, 0.0f, state).x;
      dl->AddText(small_font, ss, {x + width - pad - sw, y + (box - ss) * 0.5f}, base ? white : yellow, state);
      y += box;
      if (!note.empty()) {
        y += 10.0f * s;
        dl->AddText(small_font, 12.0f * s, {bx, y}, yellow, note.c_str(), nullptr, inner);
        y += note_h;
      }
      y += 10.0f * s;
      dl->AddLine({bx, y}, {bx + inner, y}, Rgba(255, 255, 255, 0.25f), 1.0f);
      y += 1.0f + 10.0f * s;
      SpacedText(dl, small_font, 11.0f * s, {bx, y}, pink, "DLC", 0.18f);
      y += 11.0f * s * 1.3f + 10.0f * s;
      const float col_w = (inner - 12.0f * s) * 0.5f, dbox = 16.0f * s;
      for (size_t i = 0; i < dlc_.size(); ++i) {
        const Dlc& d = dlc_[i];
        const ImVec2 a(bx + (i % 2) * (col_w + 12.0f * s), y + (i / 2) * (dbox + 6.0f * s));
        if (d.found) {
          dl->AddRectFilled(a, {a.x + dbox, a.y + dbox}, white, 3.0f * s);
          DrawCheck(dl, a, dbox, navy, 2.5f * s);
        } else {
          dl->AddRect(a, {a.x + dbox, a.y + dbox}, Rgba(255, 255, 255, 0.45f), 3.0f * s, 0, 1.5f * s);
        }
        const float ds = 13.0f * s;
        const ImU32 dc = !d.found ? Rgba(255, 255, 255, 0.6f) : (d.other_size || d.unplayable) ? yellow : white;
        dl->AddText(small_font, ds, {a.x + dbox + 8.0f * s, a.y + (dbox - ds) * 0.5f}, dc,
                    i < std::size(kDlcShort) ? kDlcShort[i] : d.name);
      }
    }

    // The bottom line: the disclaimer and the build on the left, the buttons on the right.
    {
      const float y = 656.0f * s, fs = 12.0f * s;
      dl->AddText(small_font, fs, at(40.0f, 659.0f), soft, Tr2(look, kDisclaimer));
      dl->AddText(small_font, fs, at(40.0f, 676.0f), Rgba(0xc3, 0xcf, 0xe4), RexAppBuildShort());
      float rx = 1240.0f * s;
      const char* accept_glyph = io.ConfigNavSwapGamepadButtons ? "A" : "B";  // the button ImGui takes as accept
      const struct { const char* glyph; Text2 label; } keys[] = {{"-", kCheckFiles}, {accept_glyph, kSelect}};
      for (const auto& k : keys) {
        const float ts = 13.0f * s, g = 24.0f * s;
        const char* label = Tr2(look, k.label);
        const float lw = small_font->CalcTextSizeA(ts, FLT_MAX, 0.0f, label).x;
        const float cy = y + 20.0f * s;
        dl->AddText(small_font, ts, {rx - lw, cy - ts * 0.55f}, soft, label);
        const float gx = rx - lw - 8.0f * s - g;
        dl->AddCircleFilled({gx + g * 0.5f, cy}, g * 0.5f, white);
        const float gs = 12.0f * s;
        const ImVec2 gsz = font->CalcTextSizeA(gs, FLT_MAX, 0.0f, k.glyph);
        dl->AddText(font, gs, {gx + (g - gsz.x) * 0.5f, cy - gsz.y * 0.5f}, Rgba(0x14, 0x18, 0x21), k.glyph);
        rx = gx - 22.0f * s;
      }
    }

    // The guide over the key art when Start cannot start: how to install, or how to start with four cores.
    const bool base = files_.program.Complete() || !files_.image.empty();
    float guide_bottom = 0.0f;
    if (!base)
      guide_bottom = DrawGuide(look, dl, s, false);
    else if (files_.Ready() && (album_ || CoresLocked()))
      guide_bottom = DrawGuide(look, dl, s, true);

    // re_tasm-nx (2026-12-22, the user: "penempatan dua QR tidak sesuai dengan design papan E, fontnya juga ... BOLD dan
    // uppercase ... Github Source dan Support the Dev"): board E's two cards at the bottom left (left 40, bottom 76, 16
    // apart; 12 px round a 92 px code, the text 14 px right of it), white and yellow (tools/make_qr.py writes the codes).
    // Not under a guide that reaches down to them.
    if (const float top = 528.0f * s; guide_bottom <= top - 8.0f * s) {
      // The board's three lines of text: the title on two of them (20 px), the link (11 px), 4 px apart.
      const struct { const QrCode& qr; const char* title[2]; const char* link; ImU32 card, ink; } cards[] = {
          {kQrSource, {"GITHUB", "SOURCE"}, "daitama/re_tasm-nx", white, Rgba(0x43, 0x50, 0x6e)},
          {kQrSupport, {"SUPPORT", "THE DEV"}, "dnds.carrd.co", yellow, Rgba(0x3b, 0x34, 0x12)}};
      const float box = 92.0f * s, ts = 20.0f * s, ls = 11.0f * s, gap = 4.0f * s;
      float x = 40.0f * s;
      for (const auto& c : cards) {
        const float tw = std::max({SpacedWidth(font, ts, c.title[0], 0.04f) + 1.4f * s,
                                   SpacedWidth(font, ts, c.title[1], 0.04f) + 1.4f * s,
                                   small_font->CalcTextSizeA(ls, FLT_MAX, 0.0f, c.link).x});
        const float cw = 12.0f * s + box + 14.0f * s + tw + 16.0f * s, ch = box + 24.0f * s;
        dl->AddRectFilled({x, top}, {x + cw, top + ch}, c.card, 8.0f * s);
        const ImVec2 q(x + 12.0f * s, top + 12.0f * s);
        dl->AddRectFilled(q, {q.x + box, q.y + box}, white, 6.0f * s);
        // Whole pixels a module, all the same size (a phone reads it off the screen), centred in the box.
        const float mod = std::max(1.0f, std::floor(88.0f * s / float(c.qr.size)));
        const float ox = std::floor(q.x + (box - mod * c.qr.size) * 0.5f), oy = std::floor(q.y + (box - mod * c.qr.size) * 0.5f);
        for (int r = 0; r < c.qr.size; ++r)
          for (int k = 0; k < c.qr.size; ++k)
            if ((c.qr.rows[r] >> k) & 1)
              dl->AddRectFilled({ox + k * mod, oy + r * mod}, {ox + (k + 1) * mod, oy + (r + 1) * mod},
                                Rgba(0x11, 0x11, 0x11));
        const float tx = q.x + box + 14.0f * s, ty = top + (ch - 2.0f * (ts + gap) - ls) * 0.5f;
        // Bold: the menu's font (the console's own) has one weight, so its strokes are drawn three times, 0.7 px apart.
        for (int line = 0; line < 2; ++line)
          for (int b = 0; b < 3; ++b)
            SpacedText(dl, font, ts, {tx + b * 0.7f * s, ty + line * (ts + gap)}, navy, c.title[line], 0.04f);
        dl->AddText(small_font, ls, {tx, ty + 2.0f * (ts + gap)}, c.ink, c.link);
        x += cw + 16.0f * s;
      }
    }
  }
  ImGui::End();
  ImGui::PopStyleVar(2);
  if (chosen >= 0)
    Choose(chosen);
}

}  // namespace tasm
