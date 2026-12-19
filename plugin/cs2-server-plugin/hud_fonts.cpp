#include "hud_fonts.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <cstdio>
#include <string>

#include "hud_fonts_resources.h"
#include "log.h"

static ImFont* boldFont = nullptr;
static ImFont* semiBoldFont = nullptr;

#ifdef _WIN32
static constexpr WORD kRtRcData = 10;

static bool FindEmbeddedFont(int id, void** data, int* size) {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCWSTR)&HudLoadFonts, &module)) {
        return false;
    }
    HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(kRtRcData));
    HGLOBAL handle = resource != nullptr ? LoadResource(module, resource) : nullptr;
    *data = handle != nullptr ? LockResource(handle) : nullptr;
    *size = resource != nullptr ? (int)SizeofResource(module, resource) : 0;
    return *data != nullptr && *size > 0;
}
#else
// The same two files as hud_fonts.rc, put in the library by the assembler. The build passes -Wa,-I<their folder>.
#define HUD_EMBED_FONT(symbol, file)                                                                               \
    asm(".pushsection .rodata\n.hidden " #symbol "\n.hidden " #symbol "End\n.global " #symbol "\n.global " #symbol \
        "End\n" #symbol ":\n.incbin \"" file "\"\n" #symbol "End:\n.popsection\n");                                \
    extern "C" unsigned char symbol[];                                                                             \
    extern "C" unsigned char symbol##End[];

HUD_EMBED_FONT(hudFontBold, "SairaSemiCondensed-Bold.ttf")
HUD_EMBED_FONT(hudFontSemiBold, "SairaSemiCondensed-SemiBold.ttf")

static bool FindEmbeddedFont(int id, void** data, int* size) {
    bool isBold = id == IDR_HUD_FONT_BOLD;
    unsigned char* start = isBold ? hudFontBold : hudFontSemiBold;
    unsigned char* end = isBold ? hudFontBoldEnd : hudFontSemiBoldEnd;
    *data = start;
    *size = (int)(end - start);
    return *size > 0;
}
#endif

static void MergeGameFallback(const std::string& gameDirectory) {
    std::string path = gameDirectory + "/csgo/panorama/fonts/notosans-bold.ttf";
    // ImGui asserts on a font file it can't read.
    FILE* file = fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return;
    }
    fclose(file);
    ImFontConfig config;
    config.MergeMode = true;
    ImGui::GetIO().Fonts->AddFontFromFileTTF(path.c_str(), 0.f, &config);
}

static ImFont* LoadFace(int id, const char* gameDirectory) {
    void* data = nullptr;
    int size = 0;
    if (!FindEmbeddedFont(id, &data, &size)) {
        Log("HUD: embedded font %d not found", id);
        return nullptr;
    }
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    ImFont* font = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(data, size, 0.f, &config);
    if (font != nullptr && gameDirectory != nullptr && gameDirectory[0] != '\0') {
        MergeGameFallback(gameDirectory);
    }
    return font;
}

void HudLoadFonts(const char* gameDirectory) {
    boldFont = LoadFace(IDR_HUD_FONT_BOLD, gameDirectory);
    semiBoldFont = LoadFace(IDR_HUD_FONT_SEMIBOLD, gameDirectory);
}

ImFont* HudBoldFont() { return boldFont != nullptr ? boldFont : ImGui::GetFont(); }
ImFont* HudSemiBoldFont() { return semiBoldFont != nullptr ? semiBoldFont : HudBoldFont(); }
