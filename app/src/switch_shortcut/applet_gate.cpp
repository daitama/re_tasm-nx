// tasm-nx (2026-12-19, the user: "buat pengaman untuk mode applet ... kondisi saat ini ketika mode applet berjalan hanya
// terjadi freeze ... gunakan pendeteksi dari project CEMU milik naga dan implementasi install forwadernya"): started from
// the Album (applet mode: 3 cores and a few hundred MB), the port froze before its start menu came up. Cemu-nx's check
// (switch_launcher/source/main.cpp, isAppletMode: any applet type but Application and SystemApplication) now runs first
// thing in main, before the engine takes any memory. (The text screen below was the first answer; see RexSwitchEarlyGate.)
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>

#include <switch.h>

#include "forwarder.h"

extern "C" {
extern u32 __nx_applet_exit_mode;  // libnx (applet.c): 1 = ISelfController::Exit, then wait for the system
NX_NORETURN void __libnx_exit(int rc);
const char* RexCodeBlocksStatus(void);  // sdk/src/ui/switch_code_blocks.cpp
}

namespace {

bool IsAppletMode() {
  const AppletType type = appletGetAppletType();
  return type != AppletType_Application && type != AppletType_SystemApplication;
}

// tasm-nx (2026-12-22): the applet start's stages, each written and closed at once (the emulator has no applet mode, so
// the console's file is the only evidence). No file at all: it stopped before main.
void Stage(const char* what, bool first = false) {
  u64 total = 0, used = 0;
  svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
  svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
  mkdir("sdmc:/switch/re_tasm-nx", 0777);
  if (FILE* f = std::fopen("sdmc:/switch/re_tasm-nx/applet_log.txt", first ? "w" : "a")) {
    std::fprintf(f, "%llu ms: %s (applet type %d, memory %llu of %llu MB)\n",
                 static_cast<unsigned long long>(armTicksToNs(armGetSystemTick()) / 1000000), what,
                 int(appletGetAppletType()), static_cast<unsigned long long>(used >> 20),
                 static_cast<unsigned long long>(total >> 20));
    std::fclose(f);
  }
}

void Screen(const char* status, bool installed) {
  consoleClear();
  printf("\n  The Amazing Spider-Man (re_tasm-nx)\n");
  printf("  ================================\n\n");
  printf("  Started from the Album (applet mode).\n\n");
  printf("  Here the port gets only 3 CPU cores and a few hundred MB of\n");
  printf("  memory, and the game cannot run. It needs to start from its\n");
  printf("  own HOME Menu icon, which gives all 4 cores and full memory.\n\n");
  if (installed) {
    printf("  The HOME Menu icon is installed.\n\n");
    printf("  Press + to close, then start the game from its new icon\n");
    printf("  on the HOME Menu.\n");
  } else {
    printf("  A   Install the HOME Menu icon (about 1 MB on the SD card)\n");
    printf("  +   Close\n");
  }
  if (status && *status)
    printf("\n  %s\n", status);
  consoleUpdate(nullptr);
}

}  // namespace

// Called by the SDK's main (sdk/src/ui/windowed_app_main_switch.cpp) before anything else. Non-zero: the start's stages
// go to boot.txt.
// tasm-nx (2026-12-19, the user: "Dalam mode applet bisakah jika menampilkan menu launcher awal? Namun bagian start kini
// bertuliskan install"): an applet start goes on to the start menu, where START is INSTALL (start_menu.cpp), with its
// stages in boot.txt (where it stopped, if it still freezes). Holding - while it opens gave this text screen instead.
// tasm-nx (2026-12-19, Switch test 29; the user: "Plain text screen for applet mode"): that start stopped at
// SetupPresentation (boot.txt) and Atmosphere stopped qlaunch (fatal 2144-0001): the start menu is drawn by the
// engine's own renderer, which applet mode has no room for. So an applet start always shows this text screen and
// never returns to the engine (the start menu's INSTALL row is left for a start that somehow gets there).
extern "C" int RexSwitchEarlyGate(int argc, char** argv) {
  const char* self = argc > 0 && argv && argv[0] ? argv[0] : "";
  g_forwarderSelfPath = self;
  if (!IsAppletMode())
    return 0;
  Stage("main", true);
  Stage(RexCodeBlocksStatus());
  padConfigureInput(1, HidNpadStyleSet_NpadStandard);
  PadState pad;
  padInitializeDefault(&pad);
  consoleInit(nullptr);
  Stage("console ready");
  char status[320] = "";
  bool installed = false;
  Screen(status, installed);
  Stage("text screen shown");
  while (appletMainLoop()) {
    padUpdate(&pad);
    const u64 down = padGetButtonsDown(&pad);
    if (down & HidNpadButton_Plus)
      break;
    if ((down & HidNpadButton_A) && !installed) {
      std::snprintf(status, sizeof(status), "Installing...");
      Screen(status, installed);
      appletSetCpuBoostMode(ApmCpuBoostMode_FastLoad);
      char err[256] = "";
      Stage("install");
      installed = TasmInstallShortcut(self, err, sizeof(err));
      Stage(installed ? "installed" : "install failed (forwarder_log.txt)");
      appletSetCpuBoostMode(ApmCpuBoostMode_Normal);
      if (installed)
        status[0] = '\0';
      else
        std::snprintf(status, sizeof(status), "Could not install: %s", err[0] ? err : "unknown error");
      Screen(status, installed);
    }
  }
  Stage("closing");
  consoleExit(nullptr);
  // tasm-nx (2026-12-19, the test of 5daccf96: "ketika di close melalui tombol + mengakibatkan crash"): std::exit ran
  // the SDK's atexit hook (sdk/src/ui/switch_crash_hooks.c, RexSwitchExitHook: "exit() outside an orderly shutdown"),
  // which aborts with 2345-0103 on purpose (test 30's crash report and rex_crash.log). The process ends as the engine's
  // does (sdk/src/ui/windowed_app_main_switch.cpp, ExitProcess): libnx's applet exit, without exit() and its atexit
  // hooks, asks the system to close it (back to the HOME Menu).
  std::fflush(nullptr);
  __nx_applet_exit_mode = 1;
  __libnx_exit(0);
}
