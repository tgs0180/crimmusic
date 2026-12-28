#include "UI.hpp"
#include "Icons.hpp"
#include "Library.hpp"
#include "Platform.hpp"
#include "Playback.hpp"
#include "Player.hpp"
#include "Stats.hpp"
#include "StringUtils.hpp"
#include "Theme.hpp"
#include <SDL3/SDL.h>
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <iostream>

// Everything here is drawn by hand with ImGui's draw list (shapes + text)
// instead of ImGui widgets, because widgets are made for a mouse. Positions
// are in "points": an iPhone is about 390 x 844 points.

// ------------------------------------------------------------------ colours
namespace palette = paint; // (the colours of the look you chose, see Theme.hpp)

static ImVec4 hexColor(unsigned int rgb, float alpha = 1.0f) {
    return ImVec4(((rgb >> 16) & 0xFF) / 255.0f, ((rgb >> 8) & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f, alpha);
}

static ImU32 col(unsigned int rgb, float alpha = 1.0f) {
    return ImGui::GetColorU32(hexColor(rgb, alpha));
}

// ------------------------------------------------------------------ text helpers
static float textWidth(ImFont* font, float size, const char* text) {
    return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text).x;
}

static void drawText(ImDrawList* dl, ImFont* font, float size, float x, float y, ImU32 colour, const char* text) {
    dl->AddText(font, size, ImVec2(x, y), colour, text);
}

// Cuts text off with "..." so it fits in maxWidth (careful not to cut a UTF-8 letter in half).
static std::string fitText(ImFont* font, float size, const std::string& text, float maxWidth) {
    if (textWidth(font, size, text.c_str()) <= maxWidth) return text;
    std::string cut = text;
    while (!cut.empty() && textWidth(font, size, (cut + "...").c_str()) > maxWidth) {
        cut.pop_back();
        while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80) cut.pop_back();
    }
    return cut + "...";
}

static void formatTime(float seconds, char* buffer, std::size_t size) {
    int total = std::max(0, static_cast<int>(seconds));
    std::snprintf(buffer, size, "%d:%02d", total / 60, total % 60);
}

// 4000 seconds -> "1 h 6 m", 300 -> "5 m", 40 -> "40 s".
static std::string formatDuration(double seconds) {
    long long total = static_cast<long long>(seconds);
    char buffer[32];
    if (total >= 3600) std::snprintf(buffer, sizeof(buffer), "%lld h %lld m", total / 3600, (total / 60) % 60);
    else if (total >= 60) std::snprintf(buffer, sizeof(buffer), "%lld m", total / 60);
    else std::snprintf(buffer, sizeof(buffer), "%lld s", total);
    return buffer;
}

// "2026-12-06" -> "6 Dec 2026"
static std::string formatDay(const std::string& day) {
    static const char* months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    int y = 0, m = 0, d = 0;
    if (std::sscanf(day.c_str(), "%d-%d-%d", &y, &m, &d) != 3 || m < 1 || m > 12) return day;
    return std::to_string(d) + " " + months[m - 1] + " " + std::to_string(y);
}

static std::string formatDate(long long when) {
    std::time_t t = static_cast<std::time_t>(when);
    std::tm tm{};
    localtime_r(&t, &tm);
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    return formatDay(buffer);
}

// How many covers fit next to each other.
static int gridColumns(float width, float coverSize) {
    if (coverSize == 1.0f) return std::max(3, static_cast<int>(width / 150.0f));
    return std::clamp(static_cast<int>(width / (130.0f * coverSize) + 0.5f), 2, 8);
}

static float easeOut(float t) {
    float inv = 1.0f - t;
    return 1.0f - inv * inv * inv;
}

// ------------------------------------------------------------------ setup
static void applyTheme() {
    using namespace palette;
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(0, 0);
    style.WindowBorderSize = 0.0f;
    style.WindowRounding = 0.0f;
    style.FramePadding = ImVec2(0, 0);
    style.Colors[ImGuiCol_WindowBg] = hexColor(base);
    style.Colors[ImGuiCol_Text] = hexColor(text);
    style.Colors[ImGuiCol_TextDisabled] = hexColor(muted);
    style.Colors[ImGuiCol_TextSelectedBg] = hexColor(crimson, 0.35f);
    style.Colors[ImGuiCol_FrameBg] = hexColor(base, 0.0f);
    style.Colors[ImGuiCol_FrameBgHovered] = hexColor(base, 0.0f);
    style.Colors[ImGuiCol_FrameBgActive] = hexColor(base, 0.0f);
    style.Colors[ImGuiCol_InputTextCursor] = hexColor(bright);
    style.Colors[ImGuiCol_NavCursor] = hexColor(base, 0.0f);
}

bool UI::init() {
    SDL_SetAppMetadata("crimmusic", "1.0", "com.tgs0180.crimmusic");
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "Portrait");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::cerr << "SDL_Init failed: " << SDL_GetError() << "\n";
        return false;
    }
    sdlReady = true;
    SDL_AddEventWatch(onAppEvent, this);

    // On the desktop this opens a phone-sized window; on iPhone it's full screen.
    window = SDL_CreateWindow("crimmusic", 390, 844, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (window == nullptr) {
        std::cerr << "Failed to create window: " << SDL_GetError() << "\n";
        return false;
    }
    renderer = SDL_CreateRenderer(window, nullptr);
    if (renderer == nullptr) {
        std::cerr << "Failed to create renderer: " << SDL_GetError() << "\n";
        return false;
    }
    SDL_SetRenderVSync(renderer, 1);

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;   // don't write imgui.ini into the music folder
    applyTheme();

    // Inter for text, plus Noto Sans Math merged in for symbols Inter doesn't
    // have (like the ⧸ that yt-dlp puts in file names).
    std::filesystem::path fonts = platform::assetsFolder() / "fonts";
    std::string math = (fonts / "NotoSansMath-Regular.ttf").string();
    auto load = [&](const char* file) {
        ImFont* font = io.Fonts->AddFontFromFileTTF((fonts / file).string().c_str(), 16.0f);
        if (font == nullptr) return font;
        ImFontConfig merge;
        merge.MergeMode = true;
        io.Fonts->AddFontFromFileTTF(math.c_str(), 16.0f, &merge);
        return font;
    };
    fontRegular = load("Inter_18pt-Regular.ttf");
    fontSemiBold = load("Inter_18pt-SemiBold.ttf");
    fontBold = load("Inter_18pt-Bold.ttf");
    if (fontRegular == nullptr || fontSemiBold == nullptr || fontBold == nullptr) {
        std::cerr << "Could not load fonts from " << fonts << "\n";
        return false;
    }
    io.FontDefault = fontRegular;

    ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer3_Init(renderer);
    imguiReady = true;
    return true;
}

UI::~UI() {
    covers.clear();
    bigCovers.clear();
    if (imguiReady) {
        ImGui_ImplSDLRenderer3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
    }
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
    if (sdlReady) {
        SDL_RemoveEventWatch(onAppEvent, this);
        SDL_Quit();
    }
}

// iOS sends these the moment the app is hidden or shown again. While in the
// background we must not draw (iOS doesn't allow GPU work there), but the main
// loop keeps running so the next song still starts.
bool UI::onAppEvent(void* userdata, SDL_Event* event) {
    UI* ui = static_cast<UI*>(userdata);
    switch (event->type) {
        case SDL_EVENT_WILL_ENTER_BACKGROUND:
        case SDL_EVENT_DID_ENTER_BACKGROUND:
            ui->background = true;
            break;
        case SDL_EVENT_WILL_ENTER_FOREGROUND:
        case SDL_EVENT_DID_ENTER_FOREGROUND:
            ui->background = false;
            break;
        default:
            break;
    }
    return true;
}

bool UI::processEvents() {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        ImGui_ImplSDL3_ProcessEvent(&event);
        if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_TERMINATING) return false;
        // Songs may have been added or removed in the Files app meanwhile.
        if (event.type == SDL_EVENT_DID_ENTER_FOREGROUND) rescanRequested = true;
    }
    return true;
}

bool UI::takeRescanRequest() {
    bool result = rescanRequested;
    rescanRequested = false;
    return result;
}

void UI::showToast(const std::string& message) {
    toast = message;
    toastTime = 2.5f + std::min(2.0f, message.size() * 0.02f);
}

// ------------------------------------------------------------------ touch
void UI::readTouch() {
    ImGuiIO& io = ImGui::GetIO();
    touch.down = io.MouseDown[0];
    touch.pressed = io.MouseClicked[0];
    touch.released = io.MouseReleased[0];
    touch.x = io.MousePos.x;
    touch.y = io.MousePos.y;
    if (touch.pressed) {
        touch.startX = touch.x;
        touch.startY = touch.y;
        touch.moved = false;
    }
    if (touch.down || touch.released) {
        float dx = touch.x - touch.startX;
        float dy = touch.y - touch.startY;
        if (dx * dx + dy * dy > 10.0f * 10.0f) touch.moved = true;
    }
}

// A tap: finger went down and up inside the area without dragging.
bool UI::tapped(const Area& area) const {
    return touch.released && !touch.moved && area.contains(touch.startX, touch.startY) && area.contains(touch.x, touch.y);
}

// ------------------------------------------------------------------ frame
void UI::draw(Player& player, Library& library, Session& currentSession) {
    session = &currentSession;
    covers.update(renderer);
    bigCovers.update(renderer);
    lyrics.update();

    // A song from SoundCloud/YouTube finished downloading: add it to the list.
    std::string downloaded = online.takeFinishedDownload();
    if (!downloaded.empty()) {
        rescanRequested = true;
        showToast(fitText(fontSemiBold, 15.0f, "Downloaded " + downloaded, 300.0f));
    }

    // A recommended song finished downloading: add it to the list too.
    std::string recommended = recommender.takeFinished();
    if (!recommended.empty()) {
        rescanRequested = true;
        showToast(fitText(fontSemiBold, 15.0f, "Downloaded " + recommended, 300.0f));
    }
    // A preview finished downloading: play it. Previews that stopped playing get deleted.
    std::filesystem::path preview = recommender.takePreviewToPlay();
    if (!preview.empty()) player.play(preview);
    recommender.cleanPreviews(player.file());

    // Lyrics copied from the PC: forget what we knew, so the new .lrc is read.
    for (const std::filesystem::path& song : sync.takeNewLyrics()) lyrics.forget(song);
    SyncState syncState = sync.snapshot().state;
    if (syncState != lastSyncState) {
        // New songs from the PC: add them to the list.
        if (syncState == SyncState::Done && sync.snapshot().songsReceived > 0) rescanRequested = true;
        if (!syncOpen && syncState == SyncState::Done) showToast("Sync with PC finished");
        if (!syncOpen && syncState == SyncState::Error) showToast("Sync with PC failed");
        if (syncState == SyncState::Done) statsAge = 1e9f; // other devices' stats may have come in
        lastSyncState = syncState;
    }

    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();

    // Points vs pixels: the UI is laid out in points (an iPhone is ~390 wide),
    // but the screen has 3 pixels per point. Tell ImGui the real ratio, measured
    // from the renderer itself. It's used for sharp text and, at the end of
    // draw(), for SDL_SetRenderScale.
    int pixelW = 0, pixelH = 0, pointW = 0, pointH = 0;
    SDL_GetRenderOutputSize(renderer, &pixelW, &pixelH);
    SDL_GetWindowSize(window, &pointW, &pointH);
    if (pointW > 0 && pointH > 0 && pixelW > 0 && pixelH > 0) {
        ImGui::GetIO().DisplayFramebufferScale = ImVec2(static_cast<float>(pixelW) / pointW, static_cast<float>(pixelH) / pointH);
    }

    ImGui::NewFrame();
    readTouch();

    // The look: colours, glow and background (see Theme.hpp).
    const Look& look = session->options.look;
    std::pair<unsigned int, unsigned int> coverColours{ 0, 0 };
    if (look.fromCover && !library.empty()) {
        const std::filesystem::path& song = library.song(library.currentIndex()).file;
        covers.request(song);
        coverColours = covers.colours(song);
    }
    theme::update(look, look.beat ? soundView.bass(player) : 0.0f, player.isPlaying(), coverColours.first, coverColours.second);
    applyTheme();

    float dt = std::min(ImGui::GetIO().DeltaTime, 0.05f);
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    platform::Insets insets = platform::safeArea(window);
    Area screen{ viewport->Pos.x, viewport->Pos.y, viewport->Size.x, viewport->Size.y };

    // Open/close animation of the now playing screen.
    float step = dt / 0.3f;
    sheetSlide = std::clamp(sheetSlide + (sheetOpen ? step : -step), 0.0f, 1.0f);
    bool sheetVisible = sheetSlide > 0.0f;
    // While the panel is open, only the panel reacts to your finger.
    bool covered = panels.visible() || panels.celebrations.covering();
    bool libraryInput = !sheetOpen && sheetSlide == 0.0f && !covered;

    ImGui::SetNextWindowPos(viewport->Pos);
    ImGui::SetNextWindowSize(viewport->Size);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse;
    ImGui::Begin("library", nullptr, flags);
    if (sheetSlide < 1.0f) theme::backdrop(ImGui::GetWindowDrawList(), paint::Rect{ screen.x, screen.y, screen.w, screen.h });

    Area content{ screen.x + insets.left, screen.y + insets.top, screen.w - insets.left - insets.right, screen.h - insets.top - insets.bottom };
    const float miniHeight = 64.0f;
    Area mini{ content.x + 8, content.y + content.h - miniHeight - 6, content.w - 16, miniHeight };
    float listBottom = library.empty() ? content.y + content.h : mini.y - 6;

    drawLibrary(player, library, content, listBottom, libraryInput);
    if (!library.empty()) drawMiniPlayer(player, library, mini, libraryInput);

    ImGui::End();

    if (sheetVisible) {
        float offset = (1.0f - easeOut(sheetSlide)) * screen.h + sheetDrag;
        ImGui::SetNextWindowPos(ImVec2(screen.x, screen.y + offset));
        ImGui::SetNextWindowSize(viewport->Size);
        // (no NoBringToFrontOnFocus here, or ImGui would put this window behind the library)
        ImGuiWindowFlags sheetFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                      ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoScrollWithMouse;
        ImGui::Begin("nowplaying", nullptr, sheetFlags);
        drawNowPlaying(player, library, Area{ screen.x, screen.y + offset, screen.w, screen.h });
        ImGui::End();
    }

    // The panel with the queue, playlists, sound and so on, and the animations.
    if (stats != nullptr) {
        Panels::Env env{ player, library, *session, *stats, covers, bigCovers, lyrics, window, { fontRegular, fontSemiBold, fontBold } };
        panels.draw(env, paint::Rect{ screen.x, screen.y, screen.w, screen.h }, insets.top, insets.bottom);
    }
    std::string message = panels.takeToast();
    if (!message.empty()) showToast(message);
    if (toastTime > 0.0f) {
        toastTime -= dt;
        drawToast(Area{ content.x, listBottom - 56, content.w, 44 });
    }

    ImGui::Render();
    ImVec4 clear = hexColor(palette::base);
    SDL_SetRenderDrawColorFloat(renderer, clear.x, clear.y, clear.z, 1.0f);
    SDL_RenderClear(renderer);
    // ImGui gives its shapes in points; this makes SDL multiply them by the
    // pixels-per-point ratio (3 on an iPhone 15, 1 on a normal PC screen).
    ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
    SDL_SetRenderScale(renderer, scale.x, scale.y);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
    panels.finishFrame(renderer, window);
    SDL_RenderPresent(renderer);
}

// ------------------------------------------------------------------ library screen
void UI::drawLibrary(Player& player, Library& library, Area content, float bottom, bool input) {
    const float headerHeight = 108.0f;
    drawHeader(library, Area{ content.x, content.y, content.w, headerHeight }, input);
    Area list{ content.x, content.y + headerHeight, content.w, bottom - (content.y + headerHeight) };

    if (statsOpen) {
        drawStats(list, input);
        return;
    }
    if (syncOpen) {
        drawSync(list, input);
        return;
    }
    if (onlineOpen) {
        drawOnline(list, input);
        return;
    }
    if (forYouOpen) {
        drawForYou(player, library, list, input);
        return;
    }
    if (library.empty()) {
        if (searchText[0] != '\0') drawSearchButtons(Area{ list.x, list.y, list.w, searchButtonsHeight }, input);
        else drawEmpty(list, "No songs yet", "Tap + to import MP3s, search SoundCloud/YouTube\nabove, or copy them into Files > On My iPhone");
        return;
    }
    drawSongList(player, library, list, input);
}

void UI::drawHeader(Library& library, Area a, bool input) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float side = 20.0f;

    // Title + song count
    paint::haloText(dl, fontBold, 32.0f, a.x + side, a.y + 8, palette::crimson, 1.0f, "Library");
    drawText(dl, fontBold, 32.0f, a.x + side, a.y + 8, col(palette::text), "Library");
    char count[32];
    std::snprintf(count, sizeof(count), library.size() == 1 ? "%zu song" : "%zu songs", library.size());
    float titleW = textWidth(fontBold, 32.0f, "Library");
    // (on narrow phones the buttons need that space, so it's left out there)
    float countEnd = a.x + side + titleW + 10 + textWidth(fontRegular, 14.0f, count);
    float buttonsStart = a.x + a.w - side - 17.0f * 10 - 10 * 4 - 4;
    if (countEnd < buttonsStart) drawText(dl, fontRegular, 14.0f, a.x + side + titleW + 10, a.y + 24, col(palette::subtle), count);

    // Import button
    const float r = 17.0f, space = 10.0f;
    // Menu button, all the way right: playlists, sound, awards...
    float ux = a.x + a.w - side - r;
    Area menuButton{ ux - r - 5, a.y + 27 - r - 6, (r + 5) * 2, (r + 6) * 2 };
    bool menuHeld = input && touch.down && menuButton.contains(touch.startX, touch.startY) && !touch.moved;
    dl->AddCircleFilled(ImVec2(ux, a.y + 27), r, col(menuHeld ? palette::overlay : palette::surface));
    icon::menu(dl, ux, a.y + 27, 19.0f, col(palette::crimson));
    if (input && tapped(menuButton)) panels.open(Page::Menu);

    float bx = ux - r * 2 - space;
    float by = a.y + 8 + 19;
    Area importButton{ bx - r - 5, by - r - 6, (r + 5) * 2, (r + 6) * 2 };
    bool held = input && touch.down && importButton.contains(touch.startX, touch.startY) && !touch.moved;
    paint::haloCircle(dl, bx, by, r, palette::crimson, 0.7f);
    dl->AddCircleFilled(ImVec2(bx, by), r, col(held ? palette::bright : palette::crimson));
    icon::plus(dl, bx, by, 19.0f, col(palette::text));
    if (input && tapped(importButton)) platform::showImportPicker(window);

    // Sync button, left of the import button (spins while a sync is running)
    float sx = bx - r * 2 - space;
    Area syncButton{ sx - r - 5, by - r - 6, (r + 5) * 2, (r + 6) * 2 };
    bool syncHeld = input && touch.down && syncButton.contains(touch.startX, touch.startY) && !touch.moved;
    dl->AddCircleFilled(ImVec2(sx, by), r, col(syncHeld || syncOpen ? palette::overlay : palette::surface));
    if (sync.busy()) icon::spinner(dl, sx, by, 19.0f, col(palette::crimson));
    else icon::sync(dl, sx, by, 19.0f, col(palette::crimson));
    if (input && tapped(syncButton)) {
        syncOpen = !syncOpen;
        statsOpen = false;
        forYouOpen = false;
        onlineOpen = false;
        online.clear();
        scroll = 0.0f;
        scrollVelocity = 0.0f;
    }

    // Stats button, left of the sync button
    float tx = sx - r * 2 - space;
    Area statsButton{ tx - r - 5, by - r - 6, (r + 5) * 2, (r + 6) * 2 };
    bool statsHeld = input && touch.down && statsButton.contains(touch.startX, touch.startY) && !touch.moved;
    dl->AddCircleFilled(ImVec2(tx, by), r, col(statsHeld || statsOpen ? palette::overlay : palette::surface));
    icon::stats(dl, tx, by, 18.0f, col(palette::crimson));
    if (input && tapped(statsButton) && stats != nullptr) {
        statsOpen = !statsOpen;
        topSongsOpen = false;
        syncOpen = false;
        forYouOpen = false;
        onlineOpen = false;
        online.clear();
        statsAge = 1e9f; // read the numbers again now
        scroll = 0.0f;
        scrollVelocity = 0.0f;
    }

    // "For you" button, left of the stats button
    float fx = tx - r * 2 - space;
    Area forYouButton{ fx - r - 5, by - r - 6, (r + 5) * 2, (r + 6) * 2 };
    bool forYouHeld = input && touch.down && forYouButton.contains(touch.startX, touch.startY) && !touch.moved;
    dl->AddCircleFilled(ImVec2(fx, by), r, col(forYouHeld || forYouOpen ? palette::overlay : palette::surface));
    icon::sparkle(dl, fx, by, 18.0f, col(palette::crimson));
    if (input && tapped(forYouButton)) {
        forYouOpen = !forYouOpen;
        statsOpen = false;
        topSongsOpen = false;
        syncOpen = false;
        onlineOpen = false;
        online.clear();
        // The first time: make a list.
        if (forYouOpen && recommender.snapshot().state == RecommendState::Idle) refreshForYou(library);
        scroll = 0.0f;
        scrollVelocity = 0.0f;
    }

    // Search field: a real ImGui text box (so the keyboard works) on top of a drawn background.
    Area field{ a.x + 16, a.y + 58, a.w - 32, 40 };
    dl->AddRectFilled(ImVec2(field.x, field.y), ImVec2(field.x + field.w, field.y + field.h), col(palette::surface), 12.0f * paint::corners);
    icon::search(dl, field.x + 22, field.y + field.h / 2, 18.0f, col(palette::subtle));

    bool hasText = searchText[0] != '\0';
    float textX = field.x + 42;
    float textW = field.w - 42 - (hasText ? 40 : 12);
    if (input) {
        ImGui::PushFont(fontRegular, 16.0f);
        ImGui::SetCursorScreenPos(ImVec2(textX, field.y + (field.h - ImGui::GetFrameHeight()) / 2));
        ImGui::SetNextItemWidth(textW);
        ImGui::PushStyleColor(ImGuiCol_TextDisabled, hexColor(palette::muted));
        // Enter on the keyboard searches again while the online results are open.
        if (ImGui::InputTextWithHint("##search", "Search songs, artists or lyrics", searchText, sizeof(searchText), ImGuiInputTextFlags_EnterReturnsTrue) &&
            onlineOpen && searchText[0] != '\0') {
            startOnlineSearch(online.snapshot().source);
        }
        if (ImGui::IsItemActivated()) {
            syncOpen = false;
            statsOpen = false;
            forYouOpen = false;
        }
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }
    else {
        const char* shown = hasText ? searchText : "Search songs, artists or lyrics";
        drawText(dl, fontRegular, 16.0f, textX, field.y + 11, col(hasText ? palette::text : palette::muted),
                 fitText(fontRegular, 16.0f, shown, textW).c_str());
    }

    if (hasText) {
        float cx = field.x + field.w - 20;
        float cy = field.y + field.h / 2;
        dl->AddCircleFilled(ImVec2(cx, cy), 9.0f, col(palette::muted));
        icon::cross(dl, cx, cy, 12.0f, col(palette::base));
        if (input && tapped(Area{ cx - 20, field.y, 40, field.h })) {
            searchText[0] = '\0';
            scroll = 0.0f;
            onlineOpen = false;
            online.clear();
        }
    }
}

void UI::drawEmpty(Area a, const char* title, const char* text) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float cy = a.y + a.h * 0.38f;
    dl->AddCircleFilled(ImVec2(a.x + a.w / 2, cy), 44.0f, col(palette::surface));
    icon::note(dl, a.x + a.w / 2, cy, 40.0f, col(palette::crimson));
    float y = cy + 64;
    drawText(dl, fontBold, 22.0f, a.x + (a.w - textWidth(fontBold, 22.0f, title)) / 2, y, col(palette::text), title);
    y += 34;
    // centre each line of the explanation
    std::string all = text;
    std::size_t start = 0;
    while (start <= all.size()) {
        std::size_t end = all.find('\n', start);
        if (end == std::string::npos) end = all.size();
        std::string line = all.substr(start, end - start);
        drawText(dl, fontRegular, 15.0f, a.x + (a.w - textWidth(fontRegular, 15.0f, line.c_str())) / 2, y, col(palette::subtle), line.c_str());
        y += 22;
        start = end + 1;
    }
}

// Finger scrolling for a list: drag, then let it glide and slow down.
// (Used by the song list and the online results.) Returns the furthest it can scroll.
float UI::updateScroll(Area a, float contentHeight, bool input) {
    float dt = std::min(ImGui::GetIO().DeltaTime, 0.05f);
    float maxScroll = std::max(0.0f, contentHeight - a.h);
    if (input && touch.pressed && a.contains(touch.x, touch.y)) {
        scrollTouch = true;
        scrollStart = scroll;
        scrollVelocity = 0.0f;
    }
    if (scrollTouch && touch.down && touch.moved) {
        float target = scrollStart - (touch.y - touch.startY);
        if (dt > 0.0f) scrollVelocity = scrollVelocity * 0.5f + ((target - scroll) / dt) * 0.5f;
        scroll = target;
    }
    if (scrollTouch && !touch.down) scrollTouch = false;
    if (!scrollTouch) {
        scroll += scrollVelocity * dt;
        scrollVelocity *= std::exp(-dt * 3.0f);
        if (std::fabs(scrollVelocity) < 4.0f) scrollVelocity = 0.0f;
    }
    if (input && a.contains(touch.x, touch.y)) scroll -= ImGui::GetIO().MouseWheel * 80.0f; // desktop mouse wheel
    if (scroll < 0.0f || scroll > maxScroll) scrollVelocity = 0.0f;
    scroll = std::clamp(scroll, 0.0f, maxScroll);
    return maxScroll;
}

void UI::drawSongList(Player& player, Library& library, Area a, bool input) {
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Which songs match the search?
    std::string query = toLower(searchText);
    std::vector<std::size_t> shown;
    std::vector<std::string> sung;    // the line that matched, for songs found by their lyrics
    shown.reserve(library.size());
    for (std::size_t i : session->view(library)) {
        const Track& t = library.song(i);
        if (query.empty() || toLower(t.title + " " + t.artist + " " + t.album).find(query) != std::string::npos) shown.push_back(i);
    }
    sung.resize(shown.size());
    if (!query.empty()) {
        // songs where they sing it come after the ones that are called it
        auto found = session->lyricsIndex.search(searchText);
        std::vector<std::size_t> already = shown;
        std::sort(already.begin(), already.end());
        for (std::size_t i : session->view(library)) {
            auto it = found.find(library.song(i).file);
            if (it == found.end() || std::binary_search(already.begin(), already.end(), i)) continue;
            shown.push_back(i);
            sung.push_back(it->second);
        }
    }

    const float buttonsHeight = 98.0f;
    const float rowHeight = 64.0f;
    bool hasQuery = !query.empty();
    bool grid = session->options.grid;
    const int columns = gridColumns(a.w, session->options.coverSize);
    const float tileHeight = (a.w - 32 - 12 * (columns - 1)) / columns + 50;
    float songsHeight = grid ? tileHeight * ((shown.size() + columns - 1) / columns) : rowHeight * shown.size();
    float contentHeight = buttonsHeight + songsHeight + 8.0f + (hasQuery ? searchButtonsHeight : 0.0f);
    float maxScroll = updateScroll(a, contentHeight, input);

    dl->PushClipRect(ImVec2(a.x, a.y), ImVec2(a.x + a.w, a.y + a.h), true);
    float top = a.y - scroll;

    // --- Play / Shuffle buttons
    if (top + buttonsHeight > a.y) {
        float gap = 12.0f;
        float w = (a.w - 32 - gap) / 2;
        Area playButton{ a.x + 16, top + 6, w, 44 };
        Area shuffleButton{ a.x + 16 + w + gap, top + 6, w, 44 };
        for (int b = 0; b < 2; b++) {
            Area area = b == 0 ? playButton : shuffleButton;
            bool held = input && touch.down && !touch.moved && area.contains(touch.startX, touch.startY);
            dl->AddRectFilled(ImVec2(area.x, area.y), ImVec2(area.x + area.w, area.y + area.h), col(held ? palette::overlay : palette::surface), 12.0f * paint::corners);
            const char* label = b == 0 ? "Play" : "Shuffle";
            float labelW = textWidth(fontSemiBold, 16.0f, label);
            float groupW = 20 + 8 + labelW;
            float gx = area.x + (area.w - groupW) / 2;
            float cy = area.y + area.h / 2;
            if (b == 0) icon::play(dl, gx + 10, cy, 18.0f, col(palette::crimson));
            else icon::shuffle(dl, gx + 10, cy, 18.0f, col(palette::crimson));
            drawText(dl, fontSemiBold, 16.0f, gx + 28, cy - 9, col(palette::crimson), label);
        }
        if (input && !shown.empty() && tapped(playButton) && a.contains(touch.x, touch.y)) {
            library.setShuffle(false);
            library.playFrom(shown, shown.front(), hasQuery ? searchText : "");
            player.play(library.currentSong());
        }
        if (input && !shown.empty() && tapped(shuffleButton) && a.contains(touch.x, touch.y)) {
            library.setShuffle(true);
            library.playFrom(shown, shown[static_cast<std::size_t>(SDL_rand(static_cast<Sint32>(shown.size())))], hasQuery ? searchText : "");
            player.play(library.currentSong());
        }

        // --- the order on the left, covers or list on the right
        static const char* names[] = { "File name", "Title", "Artist", "Album", "Date added", "Most played" };
        float cy = top + 74;
        std::string order = names[static_cast<int>(session->options.sort)];
        icon::chevronDown(dl, a.x + 26, cy, 16.0f, col(session->options.sortReversed ? palette::crimson : palette::subtle));
        drawText(dl, fontSemiBold, 14.0f, a.x + 40, cy - 8, col(palette::subtle), order.c_str());
        Area sortButton{ a.x + 8, cy - 18, 170, 36 };
        Area listButton{ a.x + a.w - 88, cy - 18, 40, 36 };
        Area gridButton{ a.x + a.w - 48, cy - 18, 40, 36 };
        icon::list(dl, listButton.x + 20, cy, 18.0f, col(grid ? palette::muted : palette::crimson));
        icon::grid(dl, gridButton.x + 20, cy, 18.0f, col(grid ? palette::crimson : palette::muted));
        if (input && a.contains(touch.x, touch.y)) {
            if (tapped(sortButton)) panels.open(Page::Sort);
            if (tapped(listButton) && grid) { session->options.grid = false; session->optionsChanged(); }
            if (tapped(gridButton) && !grid) { session->options.grid = true; session->optionsChanged(); }
        }
    }

    if (shown.empty()) {
        dl->PopClipRect();
        std::string message = std::string("Nothing matches \"") + searchText + "\"";
        message = fitText(fontRegular, 15.0f, message, a.w - 40);
        drawText(dl, fontRegular, 15.0f, a.x + (a.w - textWidth(fontRegular, 15.0f, message.c_str())) / 2, a.y + buttonsHeight + 30, col(palette::subtle), message.c_str());
        drawSearchButtons(Area{ a.x, a.y + buttonsHeight + 64, a.w, searchButtonsHeight }, input);
        return;
    }

    // --- song rows (only the ones on screen are drawn)
    float rowsTop = top + buttonsHeight;
    if (grid) {
        drawSongGrid(player, library, a, rowsTop, shown, sung, input);
        if (hasQuery) drawSearchButtons(Area{ a.x, rowsTop + songsHeight + 8, a.w, searchButtonsHeight }, input && a.contains(touch.x, touch.y));
        dl->PopClipRect();
        return;
    }
    int first = std::max(0, static_cast<int>((a.y - rowsTop) / rowHeight));
    int last = std::min(static_cast<int>(shown.size()) - 1, static_cast<int>((a.y + a.h - rowsTop) / rowHeight));
    const float side = 16.0f;
    const float cover = 48.0f;
    bool playing = player.isPlaying();

    for (int k = first; k <= last; k++) {
        std::size_t index = shown[static_cast<std::size_t>(k)];
        const Track& track = library.song(index);
        Area row{ a.x, rowsTop + k * rowHeight, a.w, rowHeight };
        bool isCurrent = player.loaded() && track.file == player.file();

        bool held = input && touch.down && !touch.moved && row.contains(touch.startX, touch.startY) && a.contains(touch.startX, touch.startY);
        if (held) dl->AddRectFilled(ImVec2(row.x, row.y), ImVec2(row.x + row.w, row.y + row.h), col(palette::surface));

        // cover
        float cx = row.x + side;
        float cy = row.y + (rowHeight - cover) / 2;
        if (isCurrent) paint::halo(dl, paint::Rect{ cx, cy, cover, cover }, 6.0f * paint::corners, palette::crimson, 0.9f);
        covers.request(track.file);
        SDL_Texture* tex = covers.get(track.file);
        if (tex != nullptr) {
            dl->AddImageRounded((ImTextureID)(intptr_t)tex, ImVec2(cx, cy), ImVec2(cx + cover, cy + cover), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 6.0f * paint::corners);
        }
        else {
            dl->AddRectFilled(ImVec2(cx, cy), ImVec2(cx + cover, cy + cover), col(palette::overlay), 6.0f * paint::corners);
            icon::note(dl, cx + cover / 2, cy + cover / 2, 20.0f, col(palette::muted));
        }

        // title + artist
        float tx = cx + cover + 12;
        float rightSpace = isCurrent ? 72.0f : 48.0f;
        const std::string& lyric = sung[static_cast<std::size_t>(k)];
        float tw = row.x + row.w - rightSpace - tx;
        drawText(dl, fontSemiBold, 16.0f, tx, row.y + 13, col(isCurrent ? palette::bright : palette::text), fitText(fontSemiBold, 16.0f, track.title, tw).c_str());
        if (lyric.empty()) drawText(dl, fontRegular, 14.0f, tx, row.y + 35, col(palette::subtle), fitText(fontRegular, 14.0f, track.artist, tw).c_str());
        else drawText(dl, fontRegular, 14.0f, tx, row.y + 35, col(palette::pink, 0.8f), fitText(fontRegular, 14.0f, "\"" + lyric + "\"", tw).c_str());
        Area dots{ row.x + row.w - 46, row.y, 46, rowHeight };
        bool dotsHeld = input && touch.down && !touch.moved && dots.contains(touch.startX, touch.startY);
        icon::dots(dl, row.x + row.w - 24, row.y + rowHeight / 2, 20.0f, col(dotsHeld ? palette::text : palette::muted));
        if (isCurrent) icon::equalizer(dl, row.x + row.w - 56, row.y + rowHeight / 2, 16.0f, col(palette::crimson), playing);

        // thin line between rows
        if (k + 1 < static_cast<int>(shown.size())) {
            dl->AddLine(ImVec2(tx, row.y + rowHeight - 0.5f), ImVec2(row.x + row.w, row.y + rowHeight - 0.5f), col(palette::overlay), 1.0f);
        }

        if (input && tapped(row) && a.contains(touch.x, touch.y)) {
            if (tapped(dots)) panels.openSong(track.file);
            else openSong(player, library, index);
        }
    }
    // "Search SoundCloud / YouTube" under the last song
    if (hasQuery) drawSearchButtons(Area{ a.x, rowsTop + shown.size() * rowHeight + 8, a.w, searchButtonsHeight }, input && a.contains(touch.x, touch.y));
    dl->PopClipRect();

    // small scroll indicator while moving
    if (maxScroll > 0.0f && (scrollTouch || scrollVelocity != 0.0f)) {
        float barH = std::max(40.0f, a.h * a.h / contentHeight);
        float barY = a.y + (a.h - barH) * (scroll / maxScroll);
        dl->AddRectFilled(ImVec2(a.x + a.w - 5, barY), ImVec2(a.x + a.w - 2, barY + barH), col(palette::muted, 0.8f), 2.0f);
    }
}

void UI::openSong(Player& player, Library& library, std::size_t index) {
    if (player.loaded() && library.song(index).file == player.file()) {
        sheetOpen = true;     // tapping the playing song opens the player
        return;
    }
    library.playFrom(session->view(library), index, "");
    player.play(library.currentSong());
}

// The songs as covers next to each other.
void UI::drawSongGrid(Player& player, Library& library, Area a, float top, const std::vector<std::size_t>& shown, const std::vector<std::string>& sung, bool input) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const int columns = gridColumns(a.w, session->options.coverSize);
    const float tile = (a.w - 32 - 12 * (columns - 1)) / columns;
    const float tileHeight = tile + 50;
    for (std::size_t k = 0; k < shown.size(); k++) {
        Area area{ a.x + 16 + (k % columns) * (tile + 12), top + (k / columns) * tileHeight, tile, tileHeight };
        if (area.y + area.h < a.y || area.y > a.y + a.h) continue;
        const Track& track = library.song(shown[k]);
        bool isCurrent = player.loaded() && track.file == player.file();
        bool held = input && touch.down && !touch.moved && area.contains(touch.startX, touch.startY) && a.contains(touch.startX, touch.startY);
        float shrink = held ? 3.0f : 0.0f;
        ImVec2 min(area.x + shrink, area.y + shrink), max(area.x + tile - shrink, area.y + tile - shrink);
        if (isCurrent) paint::halo(dl, paint::Rect{ min.x, min.y, max.x - min.x, max.y - min.y }, 10.0f * paint::corners, palette::crimson, 0.9f);
        covers.request(track.file);
        SDL_Texture* tex = covers.get(track.file);
        if (tex != nullptr) dl->AddImageRounded((ImTextureID)(intptr_t)tex, min, max, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 10.0f * paint::corners);
        else {
            dl->AddRectFilled(min, max, col(palette::overlay), 10.0f * paint::corners);
            icon::note(dl, (min.x + max.x) / 2, (min.y + max.y) / 2, 30.0f, col(palette::muted));
        }
        if (isCurrent) {
            dl->AddRect(ImVec2(min.x - 2, min.y - 2), ImVec2(max.x + 2, max.y + 2), col(palette::crimson), 12.0f * paint::corners, 2.5f);
            dl->AddRectFilled(ImVec2(min.x + 6, max.y - 30), ImVec2(min.x + 36, max.y - 6), col(0x000000, 0.65f), 12.0f * paint::corners);
            icon::equalizer(dl, min.x + 21, max.y - 18, 13.0f, col(palette::pink), player.isPlaying());
        }
        Area dots{ area.x + tile - 34, area.y + tile, 40, 44 };
        icon::dots(dl, area.x + tile - 9, area.y + tile + 15, 16.0f, col(palette::muted));
        drawText(dl, fontSemiBold, 13.0f, area.x, area.y + tile + 7, col(isCurrent ? palette::bright : palette::text), fitText(fontSemiBold, 13.0f, track.title, tile - 22).c_str());
        bool lyric = !sung[k].empty();
        drawText(dl, fontRegular, 12.0f, area.x, area.y + tile + 25, col(lyric ? palette::pink : palette::subtle),
                 fitText(fontRegular, 12.0f, lyric ? "\"" + sung[k] + "\"" : track.artist, tile - 4).c_str());
        if (input && tapped(area) && a.contains(touch.x, touch.y)) {
            if (dots.contains(touch.startX, touch.startY)) panels.openSong(track.file);
            else openSong(player, library, shown[k]);
        }
    }
}

// ------------------------------------------------------------------ online search
// "Not in your library?" + two buttons, shown under the search results.
void UI::drawSearchButtons(Area a, bool input) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const char* caption = "Search online";
    drawText(dl, fontSemiBold, 14.0f, a.x + 20, a.y + 8, col(palette::subtle), caption);

    float gap = 12.0f;
    float w = (a.w - 32 - gap) / 2;
    for (int b = 0; b < 2; b++) {
        Area button{ a.x + 16 + b * (w + gap), a.y + 36, w, 44 };
        bool held = input && touch.down && !touch.moved && button.contains(touch.startX, touch.startY);
        dl->AddRectFilled(ImVec2(button.x, button.y), ImVec2(button.x + button.w, button.y + button.h), col(held ? palette::overlay : palette::surface), 12.0f * paint::corners);
        const char* label = b == 0 ? "SoundCloud" : "YouTube";
        float labelW = textWidth(fontSemiBold, 16.0f, label);
        float groupW = 20 + 8 + labelW;
        float gx = button.x + (button.w - groupW) / 2;
        float cy = button.y + button.h / 2;
        icon::search(dl, gx + 10, cy, 18.0f, col(palette::crimson));
        drawText(dl, fontSemiBold, 16.0f, gx + 28, cy - 9, col(palette::crimson), label);
        if (input && tapped(button)) startOnlineSearch(b == 0 ? Source::SoundCloud : Source::YouTube);
    }
}

void UI::startOnlineSearch(Source source) {
    if (searchText[0] == '\0') return;
    online.startSearch(searchText, source);
    onlineOpen = true;
    forYouOpen = false;
    scroll = 0.0f;
    scrollVelocity = 0.0f;
}

// The online results: a back button, the server address, then the songs.
void UI::drawOnline(Area a, bool input) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    OnlineSnapshot snap = online.snapshot();
    const float side = 16.0f;
    const char* sourceName = snap.source == Source::YouTube ? "YouTube" : "SoundCloud";

    // --- top bar: "< Library" and where we searched
    Area back{ a.x, a.y, 130, 40 };
    bool backHeld = input && touch.down && !touch.moved && back.contains(touch.startX, touch.startY);
    ImU32 backColour = col(backHeld ? palette::pink : palette::crimson);
    icon::chevronLeft(dl, a.x + side + 8, a.y + 20, 22.0f, backColour);
    drawText(dl, fontSemiBold, 16.0f, a.x + side + 22, a.y + 11, backColour, "Library");
    drawText(dl, fontSemiBold, 14.0f, a.x + a.w - side - textWidth(fontSemiBold, 14.0f, sourceName), a.y + 13, col(palette::subtle), sourceName);
    if (input && tapped(back)) {
        onlineOpen = false;
        online.clear();
        scroll = 0.0f;
        return;
    }

    if (drawServerField(Area{ a.x + side, a.y + 44, a.w - side * 2, 36 }, input)) startOnlineSearch(snap.source);

    Area list{ a.x, a.y + 88, a.w, a.h - 88 };
    float cx = list.x + list.w / 2;

    // --- busy / error / nothing found
    if (snap.state == SearchState::Searching) {
        icon::spinner(dl, cx, list.y + 50, 32.0f, col(palette::crimson));
        std::string text = std::string("Searching ") + sourceName + "...";
        drawText(dl, fontRegular, 15.0f, cx - textWidth(fontRegular, 15.0f, text.c_str()) / 2, list.y + 80, col(palette::subtle), text.c_str());
        return;
    }
    if (snap.state == SearchState::Error || (snap.state == SearchState::Results && snap.results.empty())) {
        std::string text = snap.state == SearchState::Error ? snap.error : "Nothing found for \"" + snap.query + "\"";
        text = fitText(fontRegular, 15.0f, text, list.w - 40);
        drawText(dl, fontRegular, 15.0f, cx - textWidth(fontRegular, 15.0f, text.c_str()) / 2, list.y + 30, col(palette::subtle), text.c_str());
        Area retry{ cx - 70, list.y + 64, 140, 44 };
        bool held = input && touch.down && !touch.moved && retry.contains(touch.startX, touch.startY);
        dl->AddRectFilled(ImVec2(retry.x, retry.y), ImVec2(retry.x + retry.w, retry.y + retry.h), col(held ? palette::overlay : palette::surface), 12.0f * paint::corners);
        drawText(dl, fontSemiBold, 16.0f, cx - textWidth(fontSemiBold, 16.0f, "Try again") / 2, retry.y + 12, col(palette::crimson), "Try again");
        if (input && tapped(retry)) startOnlineSearch(snap.source);
        return;
    }
    if (snap.state != SearchState::Results) return;

    // --- results: tap one to download it into the library
    const float rowHeight = 64.0f;
    updateScroll(list, rowHeight * snap.results.size() + 8.0f, input);
    dl->PushClipRect(ImVec2(list.x, list.y), ImVec2(list.x + list.w, list.y + list.h), true);
    for (std::size_t k = 0; k < snap.results.size(); k++) {
        const RemoteTrack& track = snap.results[k];
        Area row{ list.x, list.y - scroll + k * rowHeight, list.w, rowHeight };
        if (row.y + row.h < list.y || row.y > list.y + list.h) continue;

        const Download* download = nullptr;
        for (const Download& d : snap.downloads) {
            if (d.url == track.url) download = &d;
        }

        bool held = input && touch.down && !touch.moved && row.contains(touch.startX, touch.startY) && list.contains(touch.startX, touch.startY);
        if (held) dl->AddRectFilled(ImVec2(row.x, row.y), ImVec2(row.x + row.w, row.y + row.h), col(palette::surface));

        // title, then "uploader · 3:45"
        float tx = row.x + 20;
        float tw = row.w - 20 - 56;
        char length[16];
        formatTime(track.duration, length, sizeof(length));
        std::string details = track.uploader + "  \xC2\xB7  " + length;
        drawText(dl, fontSemiBold, 16.0f, tx, row.y + 13, col(palette::text), fitText(fontSemiBold, 16.0f, track.title, tw).c_str());
        drawText(dl, fontRegular, 14.0f, tx, row.y + 35, col(palette::subtle), fitText(fontRegular, 14.0f, details, tw).c_str());

        // what's happening with this song on the right
        float ix = row.x + row.w - 32;
        float iy = row.y + rowHeight / 2;
        if (download == nullptr) icon::download(dl, ix, iy, 22.0f, col(palette::crimson));
        else if (download->state == DownloadState::Downloading) icon::spinner(dl, ix, iy, 24.0f, col(palette::crimson));
        else if (download->state == DownloadState::Done) icon::check(dl, ix, iy, 22.0f, col(palette::subtle));
        else icon::cross(dl, ix, iy, 20.0f, col(palette::bright)); // failed: tap to try again

        if (k + 1 < snap.results.size()) {
            dl->AddLine(ImVec2(tx, row.y + rowHeight - 0.5f), ImVec2(row.x + row.w, row.y + rowHeight - 0.5f), col(palette::overlay), 1.0f);
        }
        if (input && tapped(row) && list.contains(touch.x, touch.y)) {
            if (download == nullptr) showToast("Downloading...");
            online.startDownload(track);
        }
    }
    dl->PopClipRect();
}

// The address of crimserver on the PC. Shared by the online search and the
// sync screen. Returns true when it was just changed (and saved).
bool UI::drawServerField(Area field, bool input) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (!serverTextLoaded) {
        std::snprintf(serverText, sizeof(serverText), "%s", online.server().c_str());
        serverTextLoaded = true;
    }
    dl->AddRectFilled(ImVec2(field.x, field.y), ImVec2(field.x + field.w, field.y + field.h), col(palette::surface), 10.0f * paint::corners);
    drawText(dl, fontSemiBold, 14.0f, field.x + 12, field.y + 9, col(palette::subtle), "Server");
    float textX = field.x + 70;
    float textW = field.w - 70 - 10;
    bool changed = false;
    if (input) {
        ImGui::PushFont(fontRegular, 15.0f);
        ImGui::SetCursorScreenPos(ImVec2(textX, field.y + (field.h - ImGui::GetFrameHeight()) / 2));
        ImGui::SetNextItemWidth(textW);
        ImGui::PushStyleColor(ImGuiCol_TextDisabled, hexColor(palette::muted));
        ImGui::InputTextWithHint("##server", "192.168.1.20:8765", serverText, sizeof(serverText));
        // Save it once you're done typing.
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            online.setServer(serverText);
            std::snprintf(serverText, sizeof(serverText), "%s", online.server().c_str());
            changed = true;
        }
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }
    else {
        bool empty = serverText[0] == '\0';
        drawText(dl, fontRegular, 15.0f, textX, field.y + 9, col(empty ? palette::muted : palette::text),
                 fitText(fontRegular, 15.0f, empty ? "192.168.1.20:8765" : serverText, textW).c_str());
    }
    return changed;
}

// ------------------------------------------------------------------ sync with PC
void UI::drawSync(Area a, bool input) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    SyncSnapshot snap = sync.snapshot();
    const float side = 16.0f;
    float cx = a.x + a.w / 2;

    // --- top bar
    Area back{ a.x, a.y, 130, 40 };
    bool backHeld = input && touch.down && !touch.moved && back.contains(touch.startX, touch.startY);
    ImU32 backColour = col(backHeld ? palette::pink : palette::crimson);
    icon::chevronLeft(dl, a.x + side + 8, a.y + 20, 22.0f, backColour);
    drawText(dl, fontSemiBold, 16.0f, a.x + side + 22, a.y + 11, backColour, "Library");
    const char* title = "Sync with PC";
    drawText(dl, fontSemiBold, 14.0f, a.x + a.w - side - textWidth(fontSemiBold, 14.0f, title), a.y + 13, col(palette::subtle), title);
    if (input && tapped(back)) {
        syncOpen = false;
        return;
    }

    drawServerField(Area{ a.x + side, a.y + 44, a.w - side * 2, 36 }, input);

    // --- what it does
    float y = a.y + 100;
    const char* lines[] = { "Copies songs and lyrics that are missing", "on the phone or on the PC (crimmusic) to", "the other side. Nothing gets replaced.", "Stats, playlists and sounds go along too." };
    for (const char* line : lines) {
        drawText(dl, fontRegular, 15.0f, a.x + side + 4, y, col(palette::subtle), line);
        y += 21;
    }

    // --- the button
    bool busy = snap.state == SyncState::Checking || snap.state == SyncState::Copying;
    Area button{ a.x + side, y + 14, a.w - side * 2, 48 };
    bool held = input && !busy && touch.down && !touch.moved && button.contains(touch.startX, touch.startY);
    dl->AddRectFilled(ImVec2(button.x, button.y), ImVec2(button.x + button.w, button.y + button.h),
                      col(busy ? palette::surface : held ? palette::bright : palette::crimson), 12.0f);
    const char* label = busy ? "Syncing..." : "Sync now";
    float labelW = textWidth(fontSemiBold, 17.0f, label);
    float groupW = 22 + 8 + labelW;
    float gx = button.x + (button.w - groupW) / 2;
    float by = button.y + button.h / 2;
    ImU32 labelColour = col(busy ? palette::subtle : palette::text);
    if (busy) icon::spinner(dl, gx + 11, by, 22.0f, labelColour);
    else icon::sync(dl, gx + 11, by, 22.0f, labelColour);
    drawText(dl, fontSemiBold, 17.0f, gx + 30, by - 10, labelColour, label);
    if (input && !busy && tapped(button)) {
        // Save first, so the PC gets the newest numbers and playlists.
        std::set<std::string> deleted;
        for (const auto& [name, when] : session->collection.deletedHere()) deleted.insert(name);
        if (stats != nullptr && session->collection.save()) {
            stats->save();
            sync.start(online.server(), stats->folder(), stats->device(), session->folder(), deleted);
        }
        else showToast("Could not save your playlists");
    }

    // --- progress / result
    y = button.y + button.h + 28;
    auto centred = [&](ImFont* font, float size, unsigned int colour, const std::string& text) {
        std::string shown = fitText(font, size, text, a.w - side * 4);
        drawText(dl, font, size, cx - textWidth(font, size, shown.c_str()) / 2, y, col(colour), shown.c_str());
        y += size + 9;
    };
    if (snap.state == SyncState::Checking) {
        centred(fontRegular, 15.0f, palette::subtle, "Looking at the PC's library...");
    }
    else if (snap.state == SyncState::Copying) {
        centred(fontSemiBold, 16.0f, palette::text, "Copying " + std::to_string(snap.done + 1) + " of " + std::to_string(snap.total));
        centred(fontRegular, 14.0f, palette::subtle, snap.current);
        Area bar{ a.x + side * 2, y + 6, a.w - side * 4, 6 };
        float fraction = snap.total > 0 ? static_cast<float>(snap.done) / snap.total : 0.0f;
        dl->AddRectFilled(ImVec2(bar.x, bar.y), ImVec2(bar.x + bar.w, bar.y + bar.h), col(palette::overlay), 3.0f);
        dl->AddRectFilled(ImVec2(bar.x, bar.y), ImVec2(bar.x + bar.w * fraction, bar.y + bar.h), col(palette::crimson), 3.0f);
    }
    else if (snap.state == SyncState::Error) {
        centred(fontRegular, 15.0f, palette::bright, snap.error);
    }
    else if (snap.state == SyncState::Done) {
        icon::check(dl, cx, y + 10, 26.0f, col(palette::crimson));
        y += 32;
        auto count = [](int n, const char* one, const char* many) {
            return std::to_string(n) + " " + (n == 1 ? one : many);
        };
        if (snap.total == 0) centred(fontSemiBold, 16.0f, palette::text, "Everything is already in sync");
        else {
            centred(fontSemiBold, 16.0f, palette::text, "Sync finished");
            if (snap.songsSent > 0) centred(fontRegular, 15.0f, palette::subtle, "Sent " + count(snap.songsSent, "song", "songs"));
            if (snap.songsReceived > 0) centred(fontRegular, 15.0f, palette::subtle, "Got " + count(snap.songsReceived, "song", "songs") + " from the PC");
            if (snap.lyricsSent > 0) centred(fontRegular, 15.0f, palette::subtle, "Sent lyrics for " + count(snap.lyricsSent, "song", "songs"));
            if (snap.lyricsReceived > 0) centred(fontRegular, 15.0f, palette::subtle, "Got lyrics for " + count(snap.lyricsReceived, "song", "songs"));
            if (snap.failed > 0) centred(fontRegular, 15.0f, palette::bright, count(snap.failed, "file", "files") + " failed, try again");
        }
        if (snap.statsShared) centred(fontRegular, 15.0f, palette::subtle, "Stats added together with the PC");
        else if (!snap.statsError.empty()) centred(fontRegular, 15.0f, palette::bright, snap.statsError);
        if (snap.playlistsShared) centred(fontRegular, 15.0f, palette::subtle, "Playlists and sounds are the same now");
        else if (!snap.playlistsError.empty()) centred(fontRegular, 15.0f, palette::bright, snap.playlistsError);
    }
}

// ------------------------------------------------------------------ stats screen
void UI::drawStats(Area a, bool input) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float side = 16.0f;

    // Reading the files every frame would be wasteful; every 2 seconds is plenty.
    statsAge += ImGui::GetIO().DeltaTime;
    if (statsAge > 2.0f && stats != nullptr) {
        statsSummary = stats->summary();
        statsAge = 0.0f;
    }
    const StatsSummary& sum = statsSummary;
    if (topSongsOpen) {
        drawTopSongs(a, input);
        return;
    }

    // --- top bar
    Area back{ a.x, a.y, 130, 40 };
    bool backHeld = input && touch.down && !touch.moved && back.contains(touch.startX, touch.startY);
    ImU32 backColour = col(backHeld ? palette::pink : palette::crimson);
    icon::chevronLeft(dl, a.x + side + 8, a.y + 20, 22.0f, backColour);
    drawText(dl, fontSemiBold, 16.0f, a.x + side + 22, a.y + 11, backColour, "Library");
    const char* title = "Your stats";
    drawText(dl, fontSemiBold, 14.0f, a.x + a.w - side - textWidth(fontSemiBold, 14.0f, title), a.y + 13, col(palette::subtle), title);
    if (input && tapped(back)) {
        statsOpen = false;
        topSongsOpen = false;
        scroll = 0.0f;
        return;
    }

    Area list{ a.x, a.y + 44, a.w, a.h - 44 };
    updateScroll(list, statsHeight, input);
    dl->PushClipRect(ImVec2(list.x, list.y), ImVec2(list.x + list.w, list.y + list.h), true);
    float top = list.y - scroll;
    float y = top + 4;
    float left = a.x + side;
    float width = a.w - side * 2;

    if (sum.seconds < 1.0) {
        drawEmpty(list, "No stats yet", "Play some music, and how much you\nlisten will show up here");
        dl->PopClipRect();
        statsHeight = 0.0f;
        return;
    }

    // --- the big number
    float heroH = 132;
    dl->AddRectFilledMultiColor(ImVec2(left, y), ImVec2(left + width, y + heroH),
                                col(palette::blood), col(palette::crimson), col(palette::bright), col(palette::blood));
    drawText(dl, fontSemiBold, 15.0f, left + 18, y + 16, col(palette::text, 0.85f), "You listened for");
    std::string total = formatDuration(sum.seconds);
    drawText(dl, fontBold, 40.0f, left + 18, y + 38, col(palette::text), total.c_str());
    std::string devices;
    for (std::size_t i = 0; i < sum.devices.size(); i++) devices += (i ? " + " : "") + sum.devices[i];
    std::string since = "since " + formatDate(sum.since) + " \xC2\xB7 " + devices;
    drawText(dl, fontRegular, 14.0f, left + 18, y + 94, col(palette::text, 0.85f),
             fitText(fontRegular, 14.0f, since, width - 36).c_str());
    y += heroH + 14;

    // --- tiles, two per row
    struct Tile { std::string value; const char* label; };
    std::vector<Tile> tiles = {
        { std::to_string(sum.sessions), "sessions" },
        { formatDuration(sum.averageSession), "average session" },
        { formatDuration(sum.longestSession), "longest session" },
        { std::to_string(sum.plays), "songs played" },
        { std::to_string(sum.fullPlays), "played to the end" },
        { std::to_string(sum.skips), "skipped" },
        { std::to_string(sum.songsHeard), "different songs" },
        { std::to_string(sum.artistsHeard), "artists" },
        { std::to_string(sum.daysListened), sum.daysListened == 1 ? "day with music" : "days with music" },
        { std::to_string(sum.longestStreak), sum.longestStreak == 1 ? "day streak" : "days in a row (best)" },
    };
    float gap = 10;
    float tileW = (width - gap) / 2;
    float tileH = 70;
    for (std::size_t i = 0; i < tiles.size(); i++) {
        float tx = left + (i % 2) * (tileW + gap);
        float ty = y + (i / 2) * (tileH + gap);
        dl->AddRectFilled(ImVec2(tx, ty), ImVec2(tx + tileW, ty + tileH), col(palette::surface), 14.0f * paint::corners);
        drawText(dl, fontBold, 24.0f, tx + 14, ty + 10, col(palette::text), fitText(fontBold, 24.0f, tiles[i].value, tileW - 28).c_str());
        drawText(dl, fontRegular, 13.0f, tx + 14, ty + 44, col(palette::subtle), tiles[i].label);
    }
    y += ((tiles.size() + 1) / 2) * (tileH + gap) + 10;

    // --- top lists
    auto heading = [&](const char* text) {
        drawText(dl, fontBold, 20.0f, left, y, col(palette::text), text);
        y += 32;
    };
    auto ranking = [&](const char* name, const std::vector<StatsSummary::Entry>& entries, auto detail) {
        if (entries.empty()) return;
        heading(name);
        for (std::size_t i = 0; i < entries.size(); i++) {
            const StatsSummary::Entry& e = entries[i];
            std::string rank = std::to_string(i + 1);
            drawText(dl, fontBold, 18.0f, left + 12 - textWidth(fontBold, 18.0f, rank.c_str()) / 2, y + 8, col(i == 0 ? palette::crimson : palette::muted), rank.c_str());
            std::string line2 = detail(e);
            drawText(dl, fontSemiBold, 16.0f, left + 34, y, col(palette::text), fitText(fontSemiBold, 16.0f, e.name, width - 34).c_str());
            drawText(dl, fontRegular, 13.0f, left + 34, y + 21, col(palette::subtle), fitText(fontRegular, 13.0f, line2, width - 34).c_str());
            y += 46;
        }
        y += 14;
    };
    auto times = [](int n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); };
    ranking("Top songs", sum.topSongs, [&](const StatsSummary::Entry& e) {
        return (e.detail.empty() ? std::string() : e.detail + " \xC2\xB7 ") + times(e.plays, "play", "plays") + " \xC2\xB7 " + formatDuration(e.seconds);
    });
    // button to the full ranking
    if (!sum.allSongs.empty()) {
        Area all{ left, y - 6, width, 44 };
        bool held = input && touch.down && !touch.moved && all.contains(touch.startX, touch.startY) && list.contains(touch.startX, touch.startY);
        dl->AddRectFilled(ImVec2(all.x, all.y), ImVec2(all.x + all.w, all.y + all.h), col(held ? palette::overlay : palette::surface), 12.0f * paint::corners);
        std::string label = "See all " + std::to_string(sum.allSongs.size()) + " songs";
        drawText(dl, fontSemiBold, 16.0f, all.x + (all.w - textWidth(fontSemiBold, 16.0f, label.c_str())) / 2, all.y + 12, col(palette::crimson), label.c_str());
        if (input && tapped(all) && list.contains(touch.x, touch.y)) {
            topSongsOpen = true;
            scroll = 0.0f;
            scrollVelocity = 0.0f;
        }
        y += 56;
    }
    ranking("Top artists", sum.topArtists, [&](const StatsSummary::Entry& e) {
        return formatDuration(e.seconds) + " \xC2\xB7 " + times(e.plays, "play", "plays");
    });
    ranking("Played to the end most", sum.mostFinished, [&](const StatsSummary::Entry& e) {
        return (e.detail.empty() ? std::string() : e.detail + " \xC2\xB7 ") + times(e.fullPlays, "time", "times");
    });
    ranking("Skipped most", sum.mostSkipped, [&](const StatsSummary::Entry& e) {
        return (e.detail.empty() ? std::string() : e.detail + " \xC2\xB7 ") + times(e.skips, "skip", "skips");
    });

    // --- when you listen: a bar per hour of the day
    heading("When you listen");
    float chartH = 90;
    double most = *std::max_element(sum.hours.begin(), sum.hours.end());
    float barGap = 3;
    float barW = (width - barGap * 23) / 24;
    for (int h = 0; h < 24; h++) {
        float bx = left + h * (barW + barGap);
        float bh = most > 0 ? static_cast<float>(sum.hours[h] / most) * chartH : 0.0f;
        dl->AddRectFilled(ImVec2(bx, y), ImVec2(bx + barW, y + chartH), col(palette::surface), 2.0f);
        if (bh > 0) dl->AddRectFilled(ImVec2(bx, y + chartH - bh), ImVec2(bx + barW, y + chartH), col(h == sum.topHour ? palette::bright : palette::crimson), 2.0f);
    }
    y += chartH + 4;
    for (int h : { 0, 6, 12, 18 }) {
        char label[8];
        std::snprintf(label, sizeof(label), "%02d:00", h);
        drawText(dl, fontRegular, 12.0f, left + h * (barW + barGap), y, col(palette::muted), label);
    }
    y += 26;

    static const char* weekdays[] = { "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday" };
    auto fact = [&](const std::string& label, const std::string& value) {
        drawText(dl, fontRegular, 15.0f, left, y, col(palette::subtle), label.c_str());
        std::string shown = fitText(fontSemiBold, 15.0f, value, width * 0.55f);
        drawText(dl, fontSemiBold, 15.0f, left + width - textWidth(fontSemiBold, 15.0f, shown.c_str()), y, col(palette::text), shown.c_str());
        y += 28;
    };
    if (sum.topHour >= 0) {
        char hour[32];
        std::snprintf(hour, sizeof(hour), "%02d:00 - %02d:00", sum.topHour, (sum.topHour + 1) % 24);
        fact("Favourite hour", hour);
    }
    if (sum.topWeekday >= 0) fact("Favourite day", weekdays[sum.topWeekday]);
    if (!sum.topDay.empty()) fact("Biggest day", formatDay(sum.topDay) + " (" + formatDuration(sum.topDaySeconds) + ")");
    y += 10;

    dl->PopClipRect();
    statsHeight = y - top;
}

// ------------------------------------------------------------------ top songs (every song, ranked)
void UI::drawTopSongs(Area a, bool input) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float side = 16.0f;

    // --- top bar: "< Stats"
    Area back{ a.x, a.y, 130, 40 };
    bool backHeld = input && touch.down && !touch.moved && back.contains(touch.startX, touch.startY);
    ImU32 backColour = col(backHeld ? palette::pink : palette::crimson);
    icon::chevronLeft(dl, a.x + side + 8, a.y + 20, 22.0f, backColour);
    drawText(dl, fontSemiBold, 16.0f, a.x + side + 22, a.y + 11, backColour, "Stats");
    const char* title = "Top songs";
    drawText(dl, fontSemiBold, 14.0f, a.x + a.w - side - textWidth(fontSemiBold, 14.0f, title), a.y + 13, col(palette::subtle), title);
    if (input && tapped(back)) {
        topSongsOpen = false;
        scroll = 0.0f;
        scrollVelocity = 0.0f;
        return;
    }

    // --- what to rank by
    static const char* sorts[] = { "Plays", "Time", "Full", "Skips" };
    float gap = 8;
    float chipW = (a.w - side * 2 - gap * 3) / 4;
    for (int i = 0; i < 4; i++) {
        Area chip{ a.x + side + i * (chipW + gap), a.y + 46, chipW, 34 };
        bool active = topSongsSort == i;
        dl->AddRectFilled(ImVec2(chip.x, chip.y), ImVec2(chip.x + chip.w, chip.y + chip.h), col(active ? palette::crimson : palette::surface), 17.0f * paint::corners);
        float lw = textWidth(fontSemiBold, 14.0f, sorts[i]);
        drawText(dl, fontSemiBold, 14.0f, chip.x + (chip.w - lw) / 2, chip.y + 8, col(active ? palette::text : palette::subtle), sorts[i]);
        if (input && tapped(chip) && !active) {
            topSongsSort = i;
            scroll = 0.0f;
            scrollVelocity = 0.0f;
        }
    }

    // sort a copy of the list the way that was picked
    using E = StatsSummary::Entry;
    std::vector<E> songs = statsSummary.allSongs;
    auto key = [this](const E& e) -> double {
        switch (topSongsSort) {
            case 1: return e.seconds;
            case 2: return e.fullPlays;
            case 3: return e.skips;
            default: return e.plays;
        }
    };
    std::stable_sort(songs.begin(), songs.end(), [&](const E& x, const E& y) {
        return key(x) != key(y) ? key(x) > key(y) : x.seconds > y.seconds;
    });

    Area list{ a.x, a.y + 90, a.w, a.h - 90 };
    const float rowHeight = 64.0f;
    updateScroll(list, rowHeight * songs.size() + 8.0f, input);
    if (songs.empty()) {
        drawText(dl, fontRegular, 15.0f, list.x + side, list.y + 20, col(palette::subtle), "No songs yet");
        return;
    }

    dl->PushClipRect(ImVec2(list.x, list.y), ImVec2(list.x + list.w, list.y + list.h), true);
    float top = list.y - scroll;
    int first = std::max(0, static_cast<int>((list.y - top) / rowHeight));
    int last = std::min(static_cast<int>(songs.size()) - 1, static_cast<int>((list.y + list.h - top) / rowHeight));
    const float cover = 48.0f;
    std::filesystem::path folder = platform::musicFolder();
    auto times = [](int n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); };

    for (int k = first; k <= last; k++) {
        const E& e = songs[static_cast<std::size_t>(k)];
        float ry = top + k * rowHeight;

        // rank
        std::string rank = std::to_string(k + 1);
        float rankW = 34.0f;
        drawText(dl, fontBold, 17.0f, list.x + side + (rankW - textWidth(fontBold, 17.0f, rank.c_str())) / 2, ry + 21,
                 col(k < 3 ? palette::crimson : palette::muted), rank.c_str());

        // cover (if the song is on this phone)
        float cx = list.x + side + rankW + 6;
        float cy = ry + (rowHeight - cover) / 2;
        std::filesystem::path file = folder / e.file;
        covers.request(file);
        SDL_Texture* tex = covers.get(file);
        if (tex != nullptr) {
            dl->AddImageRounded((ImTextureID)(intptr_t)tex, ImVec2(cx, cy), ImVec2(cx + cover, cy + cover), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 6.0f * paint::corners);
        }
        else {
            dl->AddRectFilled(ImVec2(cx, cy), ImVec2(cx + cover, cy + cover), col(palette::overlay), 6.0f * paint::corners);
            icon::note(dl, cx + cover / 2, cy + cover / 2, 20.0f, col(palette::muted));
        }

        // title, artist, and the number it's ranked by
        std::string value;
        switch (topSongsSort) {
            case 1: value = formatDuration(e.seconds); break;
            case 2: value = times(e.fullPlays, "full", "full"); break;
            case 3: value = times(e.skips, "skip", "skips"); break;
            default: value = times(e.plays, "play", "plays"); break;
        }
        float valueW = textWidth(fontSemiBold, 14.0f, value.c_str());
        float tx = cx + cover + 12;
        float tw = list.x + list.w - side - valueW - 12 - tx;
        drawText(dl, fontSemiBold, 16.0f, tx, ry + 13, col(palette::text), fitText(fontSemiBold, 16.0f, e.name, tw).c_str());
        drawText(dl, fontRegular, 14.0f, tx, ry + 35, col(palette::subtle), fitText(fontRegular, 14.0f, e.detail, tw).c_str());
        drawText(dl, fontSemiBold, 14.0f, list.x + list.w - side - valueW, ry + 23, col(palette::subtle), value.c_str());

        if (k + 1 < static_cast<int>(songs.size())) {
            dl->AddLine(ImVec2(tx, ry + rowHeight - 0.5f), ImVec2(list.x + list.w - side, ry + rowHeight - 0.5f), col(palette::surface), 1.0f);
        }
    }
    dl->PopClipRect();
}

void UI::drawMiniPlayer(Player& player, Library& library, Area a, bool input) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Track& track = library.song(library.currentIndex());

    // soft shadow + card
    for (int i = 1; i <= 6; i++) {
        float g = i * 2.0f;
        dl->AddRectFilled(ImVec2(a.x - g, a.y - g + 4), ImVec2(a.x + a.w + g, a.y + a.h + g + 4), col(0x000000, 0.06f), 14.0f * paint::corners + g);
    }
    paint::halo(dl, paint::Rect{ a.x, a.y, a.w, a.h }, 14.0f * paint::corners, palette::crimson, 0.6f);
    dl->AddRectFilled(ImVec2(a.x, a.y), ImVec2(a.x + a.w, a.y + a.h), col(palette::overlay), 14.0f * paint::corners);

    // progress line along the bottom edge
    float length = player.length();
    float fraction = length > 0.0f ? std::clamp(player.position() / length, 0.0f, 1.0f) : 0.0f;
    float lineY = a.y + a.h - 3;
    dl->AddRectFilled(ImVec2(a.x + 14, lineY), ImVec2(a.x + a.w - 14, lineY + 2), col(palette::muted, 0.5f), 1.0f);
    dl->AddRectFilled(ImVec2(a.x + 14, lineY), ImVec2(a.x + 14 + (a.w - 28) * fraction, lineY + 2), col(palette::crimson), 1.0f);

    // cover
    const float cover = 44.0f;
    float cx = a.x + 10;
    float cy = a.y + (a.h - cover) / 2 - 1;
    covers.request(track.file);
    SDL_Texture* tex = covers.get(track.file);
    if (tex != nullptr) {
        dl->AddImageRounded((ImTextureID)(intptr_t)tex, ImVec2(cx, cy), ImVec2(cx + cover, cy + cover), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 8.0f * paint::corners);
    }
    else {
        dl->AddRectFilled(ImVec2(cx, cy), ImVec2(cx + cover, cy + cover), col(palette::surface), 8.0f * paint::corners);
        icon::note(dl, cx + cover / 2, cy + cover / 2, 18.0f, col(palette::muted));
    }

    // buttons on the right
    float nextX = a.x + a.w - 30;
    float playX = nextX - 50;
    float midY = a.y + a.h / 2 - 1;
    Area playButton{ playX - 24, a.y, 48, a.h };
    Area nextButton{ nextX - 24, a.y, 48, a.h };
    bool playHeld = input && touch.down && !touch.moved && playButton.contains(touch.startX, touch.startY);
    if (playHeld) dl->AddCircleFilled(ImVec2(playX, midY), 22.0f, col(palette::text, 0.08f));
    if (player.isPlaying()) icon::pause(dl, playX, midY, 26.0f, col(palette::text));
    else icon::play(dl, playX, midY, 26.0f, col(palette::text));
    icon::next(dl, nextX, midY, 22.0f, col(palette::text));

    // title + artist
    float tx = cx + cover + 12;
    float tw = playX - 28 - tx;
    drawText(dl, fontSemiBold, 15.0f, tx, a.y + 14, col(palette::text), fitText(fontSemiBold, 15.0f, track.title, tw).c_str());
    drawText(dl, fontRegular, 13.0f, tx, a.y + 34, col(palette::subtle), fitText(fontRegular, 13.0f, track.artist, tw).c_str());

    if (!input) return;
    if (tapped(playButton)) playback::toggle(player, library);
    else if (tapped(nextButton)) playback::next(player, library);
    else if (tapped(a)) sheetOpen = true;
    // swipe up on the mini player also opens the player
    else if (touch.down && touch.moved && a.contains(touch.startX, touch.startY) && touch.startY - touch.y > 30.0f) sheetOpen = true;
}

void UI::drawToast(Area above) {
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    float alpha = std::clamp(toastTime / 0.4f, 0.0f, 1.0f);
    std::string shown = fitText(fontSemiBold, 15.0f, toast, above.w - 64);
    float w = textWidth(fontSemiBold, 15.0f, shown.c_str()) + 40;
    float x = above.x + (above.w - w) / 2;
    dl->AddRectFilled(ImVec2(x, above.y), ImVec2(x + w, above.y + above.h), col(palette::crimson, 0.95f * alpha), above.h / 2);
    drawText(dl, fontSemiBold, 15.0f, x + 20, above.y + (above.h - 15) / 2 - 1, col(palette::text, alpha), shown.c_str());
}

// ------------------------------------------------------------------ now playing screen
void UI::drawNowPlaying(Player& player, Library& library, Area screen) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    platform::Insets insets = platform::safeArea(window);
    bool input = sheetOpen && sheetSlide == 1.0f && !panels.visible() && !panels.celebrations.covering();

    dl->AddRectFilled(ImVec2(screen.x, screen.y), ImVec2(screen.x + screen.w, screen.y + screen.h + sheetDrag + 50), col(palette::base));
    theme::backdrop(dl, paint::Rect{ screen.x, screen.y, screen.w, screen.h });
    if (library.empty()) return;
    float dt = std::min(ImGui::GetIO().DeltaTime, 0.05f);

    const float side = 28.0f;
    float x = screen.x + insets.left + side;
    float w = screen.w - insets.left - insets.right - side * 2;
    float y = screen.y + insets.top;
    float bottom = screen.y + screen.h - insets.bottom;

    // --- top bar: close button + label
    float barCy = y + 24;
    icon::chevronDown(dl, x + 6, barCy, 26.0f, col(palette::text));
    Area closeButton{ screen.x, y, 90, 48 };
    const char* label = "NOW PLAYING";
    float spacing = 3.0f;
    float labelW = -spacing;
    for (const char* c = label; *c; c++) { char s[2] = { *c, 0 }; labelW += textWidth(fontSemiBold, 12.0f, s) + spacing; }
    float lx = screen.x + (screen.w - labelW) / 2;
    for (const char* c = label; *c; c++) {
        char s[2] = { *c, 0 };
        drawText(dl, fontSemiBold, 12.0f, lx, barCy - 7, col(palette::subtle), s);
        lx += textWidth(fontSemiBold, 12.0f, s) + spacing;
    }
    // everything else (playlists, awards...) is behind the button on the right
    Area menuButton{ screen.x + screen.w - 70, y, 70, 48 };
    icon::menu(dl, x + w - 8, barCy, 22.0f, col(palette::text));
    if (input && tapped(menuButton)) panels.open(Page::Menu);
    y += 48 + 8;

    // --- sizes: the cover takes what's left after the fixed parts
    const float titleH = 66, progressH = 58, controlsH = 88, toolsH = 40, minLyrics = 112;
    float cover = std::clamp(bottom - y - titleH - progressH - controlsH - toolsH - minLyrics - 24, 140.0f, w);
    float coverX = x + (w - cover) / 2;
    Area coverArea{ coverX, y, cover, cover };
    // Order from top to bottom: cover, lyrics, title, time bar, buttons.
    // The lyrics get whatever height is left over.
    const float lyricsGap = 14, titleGap = 10;
    float lyricsTop = y + cover + lyricsGap;
    float lyricsH = bottom - 8 - lyricsTop - titleGap - titleH - progressH - controlsH - toolsH;
    float titleTop = lyricsTop + lyricsH + titleGap;
    float progressTop = titleTop + titleH;

    // --- gestures, decided once the finger has moved far enough:
    //   sideways on the cover            -> next / previous song
    //   downwards, above the time bar    -> pull the screen closed
    if (input && touch.pressed) gesture = SheetGesture::None;
    if (input && touch.down && touch.moved && gesture == SheetGesture::None && !seeking) {
        float dx = touch.x - touch.startX;
        float dy = touch.y - touch.startY;
        if (coverArea.contains(touch.startX, touch.startY) && std::fabs(dx) > std::fabs(dy)) gesture = SheetGesture::CoverSwipe;
        else if (touch.startY < progressTop - 4 && dy > 0) gesture = SheetGesture::PullDown;
        else gesture = SheetGesture::Ignored;
    }
    if (gesture == SheetGesture::CoverSwipe) {
        float dx = touch.x - touch.startX;
        if (touch.down) coverOffset = dx;          // the cover follows the finger
        else {
            float needed = std::min(90.0f, cover * 0.25f);
            if (dx < -needed) {                    // swiped left: next song,
                playback::next(player, library);   // which slides in from the right
                coverOffset = cover + 40;
            }
            else if (dx > needed) {                // swiped right: previous song
                playback::previousTrack(player, library);
                coverOffset = -(cover + 40);
            }
            gesture = SheetGesture::None;          // not far enough: it springs back
        }
    }
    if (gesture != SheetGesture::CoverSwipe) {
        coverOffset += (0.0f - coverOffset) * std::min(1.0f, dt * 14.0f);
        if (std::fabs(coverOffset) < 0.5f) coverOffset = 0.0f;
    }
    if (input && tapped(coverArea)) {
        playback::toggle(player, library);
        coverFlash = 0.7f;
    }

    // (read the song only now, because a swipe may just have changed it)
    const Track& track = library.song(library.currentIndex());
    // Only keep the big cover of the current song in memory.
    if (track.file != sheetSong) {
        bigCovers.forgetAllExcept(track.file);
        sheetSong = track.file;
    }

    float fade = 1.0f - 0.6f * std::min(1.0f, std::fabs(coverOffset) / cover);
    Visualizer mode = session->options.visualizer;
    if (mode == Visualizer::Ring) soundView.ring(dl, paint::Rect{ coverX + coverOffset, y, cover, cover }, player, fade, theme::record());
    else if (mode != Visualizer::Off) {
        // behind the text and the buttons
        float from = y + cover * 0.8f;
        soundView.draw(dl, paint::Rect{ screen.x, from, screen.w, screen.y + screen.h - from }, player, mode, 0.30f);
    }
    drawNpCover(Area{ coverX + coverOffset, y, cover, cover }, track, fade);

    // after a tap: briefly show what happened (playing or paused)
    if (coverFlash > 0.0f) {
        coverFlash -= dt;
        float a = std::clamp(coverFlash / 0.3f, 0.0f, 1.0f);
        float cx = coverX + cover / 2;
        float cy = y + cover / 2;
        dl->AddCircleFilled(ImVec2(cx, cy), 44.0f, col(0x000000, 0.5f * a));
        if (player.isPlaying()) icon::play(dl, cx + 3, cy, 40.0f, col(palette::text, a));
        else icon::pause(dl, cx, cy, 40.0f, col(palette::text, a));
    }

    // --- lyrics, right under the cover
    drawNpLyrics(player, track, Area{ screen.x, lyricsTop, screen.w, lyricsH }, input);

    // --- title + artist
    std::string title = fitText(fontBold, 24.0f, track.title, w - 84);
    paint::haloText(dl, fontBold, 24.0f, x, titleTop, palette::crimson, 1.0f, title);
    drawText(dl, fontBold, 24.0f, x, titleTop, col(palette::text), title.c_str());
    drawText(dl, fontRegular, 17.0f, x, titleTop + 32, col(palette::subtle), fitText(fontRegular, 17.0f, track.artist, w - 84).c_str());
    // like, and everything else you can do with this song
    std::string name = track.file.filename().string();
    bool liked = session->collection.liked(name);
    Area heartButton{ x + w - 80, titleTop + 4, 42, 48 };
    Area dotsButton{ x + w - 36, titleTop + 4, 48, 48 };
    icon::heart(dl, heartButton.x + 21, titleTop + 28, 25.0f, col(liked ? palette::crimson : palette::subtle), liked);
    icon::dots(dl, x + w - 11, titleTop + 28, 24.0f, col(palette::subtle));
    if (input && tapped(heartButton)) session->collection.setLiked(name, !liked);
    if (input && tapped(dotsButton)) panels.openSong(track.file);

    Area progress{ x, progressTop, w, progressH };
    drawNpProgress(player, progress, input);

    drawNpControls(player, library, Area{ x, progressTop + progressH, w, controlsH }, input);
    drawNpTools(library, Area{ x, progressTop + progressH + controlsH, w, toolsH }, input);

    // --- closing: tap the chevron, or pull the screen down
    if (!input) return;
    if (tapped(closeButton)) sheetOpen = false;
    if (gesture == SheetGesture::PullDown) {
        if (touch.down) sheetDrag = std::max(0.0f, touch.y - touch.startY);
        else {
            if (sheetDrag > 120.0f) {
                sheetOpen = false;
                // continue the slide from where the finger let go
                sheetSlide = std::clamp(1.0f - sheetDrag / screen.h, 0.0f, 1.0f);
            }
            sheetDrag = 0.0f;
            gesture = SheetGesture::None;
        }
    }
    if (!touch.down && gesture == SheetGesture::Ignored) gesture = SheetGesture::None;
}

// The row under the play button.
void UI::drawNpTools(Library& library, Area a, bool input) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    struct Tool { void (*icon)(ImDrawList*, float, float, float, ImU32); Page page; bool on; };
    const Tool tools[] = {
        { icon::sliders, Page::Sound, !session->sound(library).isFlat() },
        { icon::blend, Page::Transitions, session->options.transition != Transition::Off },
        { icon::moon, Page::Sleep, session->sleeping() },
        { icon::eye, Page::Looks, session->options.visualizer != Visualizer::Off },
        { icon::queue, Page::Queue, false },
    };
    float step = (a.w - 24) / 4;
    for (int i = 0; i < 5; i++) {
        float cx = a.x + 12 + step * i;
        Area button{ cx - step / 2, a.y - 4, step, a.h + 4 };
        bool held = input && touch.down && !touch.moved && button.contains(touch.startX, touch.startY);
        tools[i].icon(dl, cx, a.y + a.h / 2 - 4, 21.0f, col(held ? palette::text : tools[i].on ? palette::crimson : palette::subtle));
        if (input && tapped(button)) panels.open(tools[i].page);
    }
}

void UI::drawNpCover(Area a, const Track& track, float alpha) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // crimson glow behind the cover (stronger for looks that glow)
    float round = theme::record() ? a.w / 2 : 16.0f * paint::corners;
    float glowing = 0.022f * (1.0f + 1.6f * paint::glow * (0.6f + paint::pulse));
    for (int i = 12; i >= 1; i--) {
        float g = i * 2.5f * (1.0f + 0.5f * paint::glow);
        dl->AddRectFilled(ImVec2(a.x - g, a.y - g + 6), ImVec2(a.x + a.w + g, a.y + a.h + g + 6), col(palette::crimson, glowing * alpha), round + g);
    }
    bigCovers.request(track.file);
    SDL_Texture* tex = bigCovers.get(track.file);
    if (tex != nullptr) {
        theme::cover(dl, paint::Rect{ a.x, a.y, a.w, a.h }, (ImTextureID)(intptr_t)tex, 16.0f, alpha);
    }
    else {
        dl->AddRectFilled(ImVec2(a.x, a.y), ImVec2(a.x + a.w, a.y + a.h), col(palette::surface, alpha), 16.0f * paint::corners);
        icon::note(dl, a.x + a.w / 2, a.y + a.h / 2, a.w * 0.3f, col(palette::muted, alpha));
    }
}

void UI::drawNpProgress(Player& player, Area a, bool input) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float length = player.length();
    float fraction = length > 0.0f ? std::clamp(player.position() / length, 0.0f, 1.0f) : 0.0f;
    float lineY = a.y + 10;
    Area hit{ a.x - 12, a.y - 10, a.w + 24, 40 };

    // Drag the knob; the song only jumps when you let go.
    if (input && touch.pressed && hit.contains(touch.x, touch.y) && length > 0.0f) seeking = true;
    if (seeking) {
        seekFraction = std::clamp((touch.x - a.x) / a.w, 0.0f, 1.0f);
        if (!touch.down) {
            player.seek(seekFraction * length);
            seeking = false;
        }
        fraction = seekFraction;
    }

    float knobX = a.x + fraction * a.w;
    if (session->options.waveform) {
        const SongShape* shape = Recommender::isPreview(player.file()) ? nullptr : session->analysis.get(player.file());
        float h = seeking ? 36.0f : 30.0f;
        paint::waveform(dl, paint::Rect{ a.x, lineY - h / 2, a.w, h }, shape, fraction);
        if (seeking) dl->AddRectFilled(ImVec2(knobX - 1.5f, lineY - h / 2 - 2), ImVec2(knobX + 1.5f, lineY + h / 2 + 2), col(palette::text), 1.5f);
    }
    else {
    float thickness = seeking ? 6.0f : 4.0f;
    dl->AddRectFilled(ImVec2(a.x, lineY - thickness / 2), ImVec2(a.x + a.w, lineY + thickness / 2), col(palette::text, 0.18f), thickness / 2);
    if (knobX > a.x + 1) paint::halo(dl, paint::Rect{ a.x, lineY - thickness / 2, knobX - a.x, thickness }, thickness / 2, palette::crimson, 0.8f);
    dl->AddRectFilled(ImVec2(a.x, lineY - thickness / 2), ImVec2(knobX, lineY + thickness / 2), col(palette::crimson), thickness / 2);
    dl->AddCircleFilled(ImVec2(knobX, lineY), seeking ? 10.0f : 7.0f, col(palette::text));
    }

    char buffer[16];
    formatTime(fraction * length, buffer, sizeof(buffer));
    drawText(dl, fontRegular, 13.0f, a.x, a.y + 30, col(palette::subtle), buffer);
    char remaining[17];
    formatTime(length - fraction * length, buffer, sizeof(buffer));
    std::snprintf(remaining, sizeof(remaining), "-%s", buffer);
    drawText(dl, fontRegular, 13.0f, a.x + a.w - textWidth(fontRegular, 13.0f, remaining), a.y + 30, col(palette::subtle), remaining);
}

void UI::drawNpControls(Player& player, Library& library, Area a, bool input) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float cy = a.y + a.h / 2 - 6;
    float mid = a.x + a.w / 2;
    ImU32 white = col(palette::text);
    ImU32 crimson = col(palette::crimson);

    auto held = [&](const Area& area) { return input && touch.down && !touch.moved && area.contains(touch.startX, touch.startY); };

    // shuffle
    Area shuffleButton{ a.x - 12, cy - 26, 48, 52 };
    icon::shuffle(dl, a.x + 12, cy, 22.0f, library.shuffled() ? crimson : col(palette::subtle));
    if (library.shuffled()) dl->AddCircleFilled(ImVec2(a.x + 12, cy + 18), 2.0f, crimson);

    // previous / next
    float skip = std::min(84.0f, a.w * 0.24f);
    Area prevButton{ mid - skip - 28, cy - 28, 56, 56 };
    Area nextButton{ mid + skip - 28, cy - 28, 56, 56 };
    if (held(prevButton)) dl->AddCircleFilled(ImVec2(mid - skip, cy), 26.0f, col(palette::text, 0.08f));
    if (held(nextButton)) dl->AddCircleFilled(ImVec2(mid + skip, cy), 26.0f, col(palette::text, 0.08f));
    icon::previous(dl, mid - skip, cy, 30.0f, white);
    icon::next(dl, mid + skip, cy, 30.0f, white);

    // big play button
    float r = 36.0f;
    Area playButton{ mid - r, cy - r, r * 2, r * 2 };
    float pr = held(playButton) ? r * 0.94f : r;
    paint::haloCircle(dl, mid, cy, pr, palette::crimson, 0.9f);
    dl->AddCircleFilled(ImVec2(mid, cy + 3), pr + 4, col(palette::blood, 0.5f));
    dl->AddCircleFilled(ImVec2(mid, cy), pr, crimson);
    if (player.isPlaying()) icon::pause(dl, mid, cy, 30.0f, white);
    else icon::play(dl, mid + 2, cy, 30.0f, white);

    // repeat (crimson = on, with a "1" when repeating one song)
    RepeatMode mode = library.repeatMode();
    float rx = a.x + a.w - 12;
    Area repeatButton{ rx - 24, cy - 26, 48, 52 };
    icon::repeat(dl, rx, cy, 22.0f, mode == RepeatMode::Off ? col(palette::subtle) : crimson);
    if (mode != RepeatMode::Off) dl->AddCircleFilled(ImVec2(rx, cy + 18), 2.0f, crimson);
    if (mode == RepeatMode::One) {
        dl->AddCircleFilled(ImVec2(rx + 10, cy - 10), 7.0f, crimson);
        drawText(dl, fontBold, 10.0f, rx + 10 - textWidth(fontBold, 10.0f, "1") / 2, cy - 16, white, "1");
    }

    if (!input) return;
    if (tapped(shuffleButton)) library.setShuffle(!library.shuffled());
    if (tapped(prevButton)) playback::previous(player, library);
    if (tapped(playButton)) playback::toggle(player, library);
    if (tapped(nextButton)) playback::next(player, library);
    if (tapped(repeatButton)) {
        if (mode == RepeatMode::All) library.setRepeatMode(RepeatMode::One);
        else if (mode == RepeatMode::One) library.setRepeatMode(RepeatMode::Off);
        else library.setRepeatMode(RepeatMode::All);
    }
}

void UI::drawNpLyrics(Player& player, const Track& track, Area a, bool input) {
    if (a.h < 40.0f) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const std::vector<LyricLine>& lines = lyrics.linesFor(track.file, track.artist, track.title);
    bool transcribed = lyrics.isTranscribed(track.file);
    bool current = player.loaded() && player.file() == track.file;
    float position = current ? player.position() : 0.0f;

    // the glowing crimson lines above and below, like on desktop
    float fadeLeft = a.x + a.w * 0.1f;
    float fadeRight = a.x + a.w * 0.9f;
    float middle = (fadeLeft + fadeRight) / 2;
    ImU32 clear = col(palette::crimson, 0.0f);
    ImU32 glow = col(palette::crimson, 0.65f);
    for (float ly : { a.y + 2, a.y + a.h - 3 }) {
        dl->AddRectFilledMultiColor(ImVec2(fadeLeft, ly), ImVec2(middle, ly + 1.5f), clear, glow, glow, clear);
        dl->AddRectFilledMultiColor(ImVec2(middle, ly), ImVec2(fadeRight, ly + 1.5f), glow, clear, clear, glow);
    }

    if (lines.empty()) {
        const char* none = "No lyrics for this song";
        drawText(dl, fontRegular, 15.0f, a.x + (a.w - textWidth(fontRegular, 15.0f, none)) / 2, a.y + a.h / 2 - 9, col(palette::muted), none);
        return;
    }

    int now = -1;
    for (std::size_t i = 0; i < lines.size(); i++) {
        if (lines[i].time > position) break;
        now = static_cast<int>(i);
    }
    if (track.file != lyricSong) {
        lyricSong = track.file;
        lyricScroll = static_cast<float>(now);
    }
    float target = static_cast<float>(now);
    lyricScroll += (target - lyricScroll) * std::min(1.0f, ImGui::GetIO().DeltaTime * 10.0f);
    if (std::fabs(target - lyricScroll) < 0.001f) lyricScroll = target;

    float centreY = a.y + a.h / 2;
    float spacing = std::clamp((a.h - 12) / 3.0f, 30.0f, 44.0f);
    ImVec4 pink = transcribed ? hexColor(palette::subtle) : hexColor(palette::pink);
    ImVec4 grey = hexColor(palette::subtle);
    float dim = transcribed ? 0.7f : 1.0f;
    float maxWidth = a.w - 40;

    // Tap a line to jump to it.
    if (input && current && tapped(a)) {
        int line = static_cast<int>(std::lround(lyricScroll + (touch.startY - centreY) / spacing));
        if (line >= 0 && line < static_cast<int>(lines.size()) && !lines[static_cast<std::size_t>(line)].text.empty()) {
            player.seek(lines[static_cast<std::size_t>(line)].time + 0.02f);
        }
    }

    dl->PushClipRect(ImVec2(a.x, a.y + 4), ImVec2(a.x + a.w, a.y + a.h - 3), true);
    int first = static_cast<int>(std::floor(lyricScroll)) - 3;
    for (int i = first; i <= first + 7; i++) {
        if (i < 0 || static_cast<std::size_t>(i) >= lines.size()) continue;
        float offset = i - lyricScroll;
        float d = std::min(std::fabs(offset), 2.5f);
        float closeness = std::max(0.0f, 1.0f - d);
        float size = 16.0f + 6.0f * closeness;
        ImFont* font = closeness > 0.5f ? fontBold : fontRegular;
        float alpha = (d <= 1.0f ? 0.55f + 0.45f * closeness : 0.55f * std::max(0.0f, 2.5f - d) / 1.5f) * dim;
        ImVec4 c(grey.x + (pink.x - grey.x) * closeness, grey.y + (pink.y - grey.y) * closeness, grey.z + (pink.z - grey.z) * closeness, alpha);
        // long lines first get a bit smaller, and only then cut off with "..."
        const std::string& full = lines[static_cast<std::size_t>(i)].text;
        float fullWidth = textWidth(font, size, full.c_str());
        if (fullWidth > maxWidth) size = std::max(size * 0.75f, size * maxWidth / fullWidth);
        std::string text = fitText(font, size, full, maxWidth);
        if (text.empty()) continue;
        float ly = centreY + offset * spacing - size / 2;
        if (closeness > 0.0f && !transcribed) paint::haloText(dl, font, size, a.x + (a.w - textWidth(font, size, text.c_str())) / 2, ly, palette::pink, closeness, text);
        drawText(dl, font, size, a.x + (a.w - textWidth(font, size, text.c_str())) / 2, ly, ImGui::GetColorU32(c), text.c_str());
    }
    dl->PopClipRect();
}

// ------------------------------------------------------------------ "For you"
int UI::deezerGet(const std::string& url, const Recommender::Query& query, std::string& body) {
    return platform::httpGet(url, query, body, 10);
}

void UI::refreshForYou(Library& library) {
    std::vector<Track> songs;
    for (std::size_t i = 0; i < library.size(); i++) songs.push_back(library.song(i));
    recommender.refresh(stats != nullptr ? stats->summary() : StatsSummary{}, songs);
}

// Songs you might like (from Deezer). Tap one to play it (downloaded into a
// temporary folder, deleted again when something else plays), or tap the
// download arrow to keep it. Both find the song on YouTube through crimserver.
void UI::drawForYou(Player& player, Library& library, Area a, bool input) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    RecommendSnapshot snap = recommender.snapshot();
    const float side = 16.0f;
    float cx = a.x + a.w / 2;

    // --- top bar
    Area back{ a.x, a.y, 130, 40 };
    bool backHeld = input && touch.down && !touch.moved && back.contains(touch.startX, touch.startY);
    ImU32 backColour = col(backHeld ? palette::pink : palette::crimson);
    icon::chevronLeft(dl, a.x + side + 8, a.y + 20, 22.0f, backColour);
    drawText(dl, fontSemiBold, 16.0f, a.x + side + 22, a.y + 11, backColour, "Library");
    const char* title = "For you";
    drawText(dl, fontSemiBold, 14.0f, a.x + a.w - side - textWidth(fontSemiBold, 14.0f, title), a.y + 13, col(palette::subtle), title);
    if (input && tapped(back)) {
        forYouOpen = false;
        scroll = 0.0f;
        scrollVelocity = 0.0f;
        return;
    }

    // Downloads go through crimserver, so it needs the address too.
    drawServerField(Area{ a.x + side, a.y + 44, a.w - side * 2, 36 }, input);

    // --- "Based on ..." and a button for a new list
    bool loading = snap.state == RecommendState::Loading;
    Area refresh{ a.x + a.w - side - 92, a.y + 90, 92, 32 };
    bool refreshHeld = input && !loading && touch.down && !touch.moved && refresh.contains(touch.startX, touch.startY);
    dl->AddRectFilled(ImVec2(refresh.x, refresh.y), ImVec2(refresh.x + refresh.w, refresh.y + refresh.h),
                      col(refreshHeld ? palette::overlay : palette::surface), 16.0f);
    const char* refreshLabel = "Refresh";
    drawText(dl, fontSemiBold, 14.0f, refresh.x + (refresh.w - textWidth(fontSemiBold, 14.0f, refreshLabel)) / 2, refresh.y + 7,
             col(loading ? palette::muted : palette::crimson), refreshLabel);
    if (input && !loading && tapped(refresh)) {
        refreshForYou(library);
        scroll = 0.0f;
        scrollVelocity = 0.0f;
    }
    if (!snap.seeds.empty()) {
        std::string based = "Based on ";
        for (std::size_t i = 0; i < snap.seeds.size(); i++) based += (i ? ", " : "") + snap.seeds[i];
        float bw = refresh.x - 10 - (a.x + side + 4);
        drawText(dl, fontRegular, 14.0f, a.x + side + 4, refresh.y + 7, col(palette::subtle), fitText(fontRegular, 14.0f, based, bw).c_str());
    }

    Area list{ a.x, a.y + 132, a.w, a.h - 132 };

    // --- busy / error / empty
    auto centred = [&](float y, const std::string& text) {
        std::string shown = fitText(fontRegular, 15.0f, text, list.w - 40);
        drawText(dl, fontRegular, 15.0f, cx - textWidth(fontRegular, 15.0f, shown.c_str()) / 2, y, col(palette::subtle), shown.c_str());
    };
    if (loading) {
        icon::spinner(dl, cx, list.y + 50, 32.0f, col(palette::crimson));
        centred(list.y + 80, "Finding songs you might like...");
        return;
    }
    if (snap.state == RecommendState::Error) {
        centred(list.y + 30, snap.error);
        return;
    }
    if (snap.state != RecommendState::Ready) return;
    if (snap.songs.empty()) {
        centred(list.y + 30, "No new songs found. Try Refresh later.");
        return;
    }

    // --- the songs: tap one to play it, tap the arrow to download it
    std::string server = online.server();
    // Search YouTube for the song and download the top result into folder (on a background thread).
    Recommender::Fetch fetch = [server](const Recommendation& wanted, const std::filesystem::path& folder,
                                        std::filesystem::path& saved, std::string& error) {
        std::vector<RemoteTrack> results;
        if (!Online::search(server, wanted.searchQuery(), Source::YouTube, results, error)) return false;
        if (results.empty()) {
            error = "Nothing found on YouTube";
            return false;
        }
        return Online::download(server, results.front(), wanted.fileName(), folder, saved, error);
    };

    const float rowHeight = 64.0f;
    updateScroll(list, rowHeight * snap.songs.size() + 8.0f, input);
    dl->PushClipRect(ImVec2(list.x, list.y), ImVec2(list.x + list.w, list.y + list.h), true);
    for (std::size_t k = 0; k < snap.songs.size(); k++) {
        const Recommendation& song = snap.songs[k];
        Area row{ list.x, list.y - scroll + k * rowHeight, list.w, rowHeight };
        if (row.y + row.h < list.y || row.y > list.y + list.h) continue;
        Area downloadArea{ row.x + row.w - 60, row.y, 60, rowHeight };
        bool loaded = song.preview == Recommendation::Preview::Ready && player.file() == song.previewFile;

        bool held = input && touch.down && !touch.moved && row.contains(touch.startX, touch.startY) && list.contains(touch.startX, touch.startY) &&
                    !downloadArea.contains(touch.startX, touch.startY);
        if (held) dl->AddRectFilled(ImVec2(row.x, row.y), ImVec2(row.x + row.w, row.y + row.h), col(palette::surface));

        // play button on the left
        float px = row.x + 34;
        float py = row.y + rowHeight / 2;
        dl->AddCircleFilled(ImVec2(px, py), 18.0f, col(loaded ? palette::crimson : palette::surface));
        switch (song.preview) {
            case Recommendation::Preview::Loading: icon::spinner(dl, px, py, 22.0f, col(palette::crimson)); break;
            case Recommendation::Preview::Failed: icon::cross(dl, px, py, 16.0f, col(palette::bright)); break;
            default:
                if (loaded && player.isPlaying()) icon::pause(dl, px, py, 16.0f, col(palette::text));
                else icon::play(dl, px + 1, py, 16.0f, col(loaded ? palette::text : palette::crimson));
                break;
        }

        // title, then "artist · like <favourite>"
        float tx = row.x + 64;
        float tw = row.w - 64 - 60;
        std::string details = song.artist + "  \xC2\xB7  like " + song.because;
        drawText(dl, fontSemiBold, 16.0f, tx, row.y + 13, col(loaded ? palette::bright : palette::text), fitText(fontSemiBold, 16.0f, song.title, tw).c_str());
        drawText(dl, fontRegular, 14.0f, tx, row.y + 35, col(palette::subtle), fitText(fontRegular, 14.0f, details, tw).c_str());

        // download state on the right
        float ix = row.x + row.w - 32;
        float iy = row.y + rowHeight / 2;
        bool downloadHeld = input && touch.down && !touch.moved && downloadArea.contains(touch.startX, touch.startY) && list.contains(touch.startX, touch.startY);
        if (downloadHeld) dl->AddCircleFilled(ImVec2(ix, iy), 20.0f, col(palette::surface));
        switch (song.download) {
            case Recommendation::Download::None: icon::download(dl, ix, iy, 22.0f, col(palette::crimson)); break;
            case Recommendation::Download::Busy: icon::spinner(dl, ix, iy, 24.0f, col(palette::crimson)); break;
            case Recommendation::Download::Done: icon::check(dl, ix, iy, 22.0f, col(palette::subtle)); break;
            case Recommendation::Download::Failed: icon::cross(dl, ix, iy, 20.0f, col(palette::bright)); break;
        }

        if (k + 1 < snap.songs.size()) {
            dl->AddLine(ImVec2(tx, row.y + rowHeight - 0.5f), ImVec2(row.x + row.w, row.y + rowHeight - 0.5f), col(palette::overlay), 1.0f);
        }
        if (!input || !list.contains(touch.x, touch.y)) continue;

        if (tapped(downloadArea)) {
            if (song.download == Recommendation::Download::Busy || song.download == Recommendation::Download::Done) continue;
            if (song.preview != Recommendation::Preview::Ready && server.empty()) {
                showToast("Fill in the server address first");
                continue;
            }
            if (song.download == Recommendation::Download::Failed && !song.error.empty()) showToast(fitText(fontSemiBold, 15.0f, song.error + " - trying again", 300.0f));
            else showToast("Downloading...");
            recommender.download(k, fetch, platform::musicFolder());
        }
        else if (tapped(row)) {
            if (loaded) {
                player.togglePause();
                continue;
            }
            if (song.preview == Recommendation::Preview::Loading) continue;
            if (song.preview != Recommendation::Preview::Ready && server.empty()) {
                showToast("Fill in the server address first");
                continue;
            }
            if (song.preview == Recommendation::Preview::Failed && !song.previewError.empty()) showToast(fitText(fontSemiBold, 15.0f, song.previewError + " - trying again", 300.0f));
            else if (song.preview != Recommendation::Preview::Ready) showToast("Loading " + fitText(fontSemiBold, 15.0f, song.title, 220.0f) + "...");
            recommender.preview(k, fetch);
        }
    }
    dl->PopClipRect();
}
