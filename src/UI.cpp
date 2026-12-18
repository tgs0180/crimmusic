#include "UI.hpp"
#include "Player.hpp"
#include "Library.hpp"
#include <SDL3/SDL.h>
#include "Soundcloud.hpp"
#include "Stats.hpp"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#include <SDL3/SDL_dialog.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_video.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <cstddef>
#include "StringUtils.hpp"
#include <string>
#include <cstdlib>
#include <cstdio>
#include <vector>
#include <fstream>
#include <sstream>
#include <ctime>

static void splitTime(float seconds, int& minutes, int& secs) {
    int total = static_cast<int>(seconds);
    minutes = total / 60;
    secs = total % 60;
}

static std::string fitText(const std::string& text, float maximumWidth){
    if (ImGui::CalcTextSize(text.c_str()).x <= maximumWidth) return text;
    std::string looptext = text;
    for (char& c : looptext) {
        looptext.pop_back();
        while (!looptext.empty() && (static_cast<unsigned char>(looptext.back()) & 0xC0) == 0x80) looptext.pop_back();
        if (ImGui::CalcTextSize((looptext + "...").c_str()).x <= maximumWidth || looptext.empty()) return looptext + "...";
    }
    return looptext + "...";
}

void UI::onFolderChosen(void *userdata, const char *const *filelist, int filter){
    if (filelist == nullptr || filelist[0] == nullptr) return;
    UI* ui = static_cast<UI*>(userdata);
    std::lock_guard<std::mutex> lock(ui->folderMutex);
    ui->chosenFolder = filelist[0];
}

bool UI::takeChosenFolder(std::filesystem::path &out) {
    std::lock_guard<std::mutex> lock(folderMutex);   
    if (chosenFolder.empty()) return false;
    out = chosenFolder;
    chosenFolder = "";
    return true;
}

static ImVec4 hexColor(unsigned int rgb, float alpha = 1.0f) {
    float r = ((rgb >> 16) & 0xFF) / 255.0f;
    float g = ((rgb >> 8) & 0xFF) / 255.0f;
    float b = (rgb & 0xFF) / 255.0f;
    return ImVec4(r, g, b, alpha);
}

namespace palette {
    constexpr unsigned int base    = 0x0d0809;
    constexpr unsigned int pink    = 0xff6b9a;
    constexpr unsigned int surface = 0x1b1114;
    constexpr unsigned int overlay = 0x2a191d;
    constexpr unsigned int muted   = 0x75595f;
    constexpr unsigned int subtle  = 0xa8898f;
    constexpr unsigned int text    = 0xefe1e3;
    constexpr unsigned int crimson = 0xe01040;
    constexpr unsigned int bright  = 0xfc0556;
    constexpr unsigned int blood   = 0x8c0a26;
}

static void applyTheme() {
    using namespace palette;
    ImGuiStyle& style = ImGui::GetStyle();

    style.Colors[ImGuiCol_WindowBg]             = hexColor(base);
    style.Colors[ImGuiCol_ChildBg]              = hexColor(base);
    style.Colors[ImGuiCol_PopupBg]              = hexColor(surface);
    style.Colors[ImGuiCol_Border]               = hexColor(blood, 0.8f);

    style.Colors[ImGuiCol_Text]                 = hexColor(text);
    style.Colors[ImGuiCol_TextDisabled]         = hexColor(subtle);
    style.Colors[ImGuiCol_TextSelectedBg]       = hexColor(crimson, 0.35f);

    style.Colors[ImGuiCol_FrameBg]              = hexColor(overlay);
    style.Colors[ImGuiCol_FrameBgHovered]       = hexColor(crimson, 0.25f);
    style.Colors[ImGuiCol_FrameBgActive]        = hexColor(crimson, 0.4f);

    style.Colors[ImGuiCol_SliderGrab]           = hexColor(crimson);
    style.Colors[ImGuiCol_SliderGrabActive]     = hexColor(bright);
    style.Colors[ImGuiCol_CheckMark]            = hexColor(crimson);

    style.Colors[ImGuiCol_Button]               = hexColor(surface);
    style.Colors[ImGuiCol_ButtonHovered]        = hexColor(crimson, 0.25f);
    style.Colors[ImGuiCol_ButtonActive]         = hexColor(crimson);

    style.Colors[ImGuiCol_Header]               = hexColor(crimson, 0.4f);
    style.Colors[ImGuiCol_HeaderHovered]        = hexColor(crimson, 0.25f);
    style.Colors[ImGuiCol_HeaderActive]         = hexColor(crimson, 0.6f);

    style.Colors[ImGuiCol_TitleBg]              = hexColor(surface);
    style.Colors[ImGuiCol_TitleBgActive]        = hexColor(blood);
    style.Colors[ImGuiCol_TitleBgCollapsed]     = hexColor(surface);

    style.Colors[ImGuiCol_ScrollbarBg]          = hexColor(base);
    style.Colors[ImGuiCol_ScrollbarGrab]        = hexColor(overlay);
    style.Colors[ImGuiCol_ScrollbarGrabHovered] = hexColor(muted);
    style.Colors[ImGuiCol_ScrollbarGrabActive]  = hexColor(crimson);

    style.Colors[ImGuiCol_TableHeaderBg]        = hexColor(overlay);
    style.Colors[ImGuiCol_TableBorderStrong]    = hexColor(blood, 0.8f);
    style.Colors[ImGuiCol_TableBorderLight]     = hexColor(overlay);
    style.Colors[ImGuiCol_TableRowBg]           = hexColor(base, 0.0f);
    style.Colors[ImGuiCol_TableRowBgAlt]        = hexColor(surface, 0.5f);

    style.Colors[ImGuiCol_Separator]            = hexColor(blood);
    style.Colors[ImGuiCol_SeparatorHovered]     = hexColor(crimson, 0.6f);
    style.Colors[ImGuiCol_SeparatorActive]      = hexColor(crimson);

    style.Colors[ImGuiCol_ResizeGrip]           = hexColor(crimson, 0.2f);
    style.Colors[ImGuiCol_ResizeGripHovered]    = hexColor(crimson, 0.6f);
    style.Colors[ImGuiCol_ResizeGripActive]     = hexColor(bright);

    style.Colors[ImGuiCol_NavCursor]            = hexColor(crimson);

    style.FrameRounding  = 6.0f;
    style.GrabRounding   = 6.0f;
    style.ChildRounding  = 6.0f;
    style.PopupRounding  = 8.0f;
    style.WindowRounding = 8.0f;
}

// where shit gets drawn
bool UI::init() {
    SDL_SetAppMetadata("crimmusic", "1.0", "crimmusic");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::cerr << "SDL_Init failed: " << SDL_GetError() << "\n";
        return false;
    }
    sdlReady = true;
    window = SDL_CreateWindow("crimmusic", 900, 600, SDL_WINDOW_RESIZABLE);
    renderer = SDL_CreateRenderer(window, NULL);
    if (!window || !renderer) {
        std::cerr << "Failed to create window: " << SDL_GetError() << "\n";
        return false;
    }
    SDL_SetRenderVSync(renderer, 1);
    icons.load(renderer, "assets/icons");
    ImGui::CreateContext();
    applyTheme();
    auto fontAtlas = ImGui::GetIO().Fonts;
    ImFontConfig config;
    config.MergeMode = true;
    fontRegular = fontAtlas->AddFontFromFileTTF("/usr/share/fonts/noto/NotoSans-Regular.ttf", 18.0f);
    fontAtlas->AddFontFromFileTTF("/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc", 18.0f, & config);
    fontAtlas->AddFontFromFileTTF("/usr/share/fonts/noto/NotoSansMath-Regular.ttf", 18.0f, &config);
    fontBold = fontAtlas->AddFontFromFileTTF("/usr/share/fonts/noto/NotoSans-Bold.ttf", 18.0f);
    fontAtlas->AddFontFromFileTTF("/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc", 18.0f, &config);
    fontAtlas->AddFontFromFileTTF("/usr/share/fonts/noto/NotoSansMath-Regular.ttf", 18.0f, &config);

    ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer3_Init(renderer);

    
    imguiReady = true;
    return true;
}

bool UI::processEvents() {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        ImGui_ImplSDL3_ProcessEvent(&event);
        if (event.type == SDL_EVENT_QUIT) return false;
    }
    if (quit) {
        return false;
    }
    return true;
}

void UI::drawQueuePopup(Player &player, Library &lib) {
    if (ImGui::BeginPopup("queue")) {
        ImGui::TextDisabled("Up next");
        ImGui::Separator();
        ImGui::BeginChild("Queuelist", ImVec2(500, 400));
        std::vector<std::size_t> next = lib.upcoming(lib.size());
        if (next.empty()) ImGui::Text("It's quiet in here...");
        else {
            float rowHeight = ImGui::GetTextLineHeightWithSpacing() * 2;
            float coverSize = 32.0f;
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(next.size()));
            while (clipper.Step()) {
            for (int k = clipper.DisplayStart; k < clipper.DisplayEnd; k++) {
                const Track& t = lib.song(next[static_cast<std::size_t>(k)]);
                ImGui::PushID(k);
                ImVec2 start = ImGui::GetCursorPos();
                bool clicked = ImGui::Selectable("##row", false, 0, ImVec2(0, rowHeight));
                ImGui::SetCursorPos(start);
                covers.request(t.file);
                SDL_Texture* tex = covers.get(t.file);
                if (tex) {
                    ImGui::Image((ImTextureID)(intptr_t)tex, ImVec2(coverSize, coverSize));
                }
                else {
                    ImGui::Dummy(ImVec2(coverSize, coverSize));
                }
                ImGui::SameLine();
                ImGui::BeginGroup();
                auto textwidth = ImGui::GetContentRegionAvail().x;
                ImGui::TextUnformatted(fitText(t.title, textwidth).c_str());
                ImGui::TextDisabled("%s", fitText(t.artist, textwidth).c_str());
                ImGui::EndGroup();
                if (clicked) {
                    int x = k + 1;
                    while(x != 0) {
                        lib.next();
                        x -= 1;
                    }
                    player.play(lib.currentSong());
                }
                ImGui::PopID();
            }
            }
        }
        ImGui::EndChild();
        ImGui::EndPopup();
    }
}

void UI::drawVolume(Player &player, float width) {
    ImGui::SetNextItemWidth(width);
    float vol = player.volume() * 100;
    if (ImGui::SliderFloat("##volume", &vol, 0.0f, 100.0f, "%.0f%%")) {
        player.setVolume(vol/100.0f);
    }
}

void UI::drawLyrics(Player &player, Library &library, float x, float y, float width, float height) {
    const Track& track = library.song(library.currentIndex());
    const std::vector<LyricLine>& lines = lyrics.linesFor(track.file, track.artist, track.title);

    if (track.file != lyricsSong) {
        lyricsSong = track.file;
        shownLine = -1;
        previousLine = -1;
        lineSlide = 1.0f;
    }

    int current = -1;
    float position = player.position();
    for (std::size_t i = 0; i < lines.size(); i++) {
        if (lines[i].time > position) break;
        current = static_cast<int>(i);
    }

    if (current != shownLine) {
        previousLine = shownLine;
        shownLine = current;
        lineSlide = 0.0f;
    }
    lineSlide = std::clamp(lineSlide + ImGui::GetIO().DeltaTime / 0.3f, 0.0f, 1.0f);
    float t = 1.0f - lineSlide;
    float eased = 1.0f - t * t * t;

    ImVec2 windowPos = ImGui::GetWindowPos();
    ImVec2 areaMin(windowPos.x + x, windowPos.y + y);
    ImVec2 areaMax(areaMin.x + width, areaMin.y + height);
    float lineHeight = ImGui::GetTextLineHeight();
    float centreY = areaMin.y + (height - lineHeight) / 2.0f;

    ImGuiCol textColour = lyrics.isTranscribed(track.file) ? ImGuiCol_TextDisabled : ImGuiCol_Text;
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->PushClipRect(areaMin, areaMax, true);

    auto drawLine = [&](int index, float lineY, float alpha) {
        if (index < 0 || static_cast<std::size_t>(index) >= lines.size()) return;
        std::string text = fitText(lines[static_cast<std::size_t>(index)].text, width);
        if (text.empty()) return;
        float textWidth = ImGui::CalcTextSize(text.c_str()).x;
        drawList->AddText(ImVec2(areaMin.x + (width - textWidth) / 2.0f, lineY), ImGui::GetColorU32(textColour, alpha), text.c_str());
    };
    drawLine(previousLine, centreY - eased * height, 1.0f - eased);
    drawLine(shownLine, centreY + (1.0f - eased) * height, eased);

    drawList->PopClipRect();
}

void UI::draw(Player &player, Library &library, SoundCloud &soundcloud, Stats &stats) {
    covers.update(renderer);
    bigCovers.update(renderer);
    lyrics.update();
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("crimmusic", nullptr, flags);
    ImGui::PopStyleVar();

    // The library screen: a top bar, the grid of covers and the player bar at the bottom.
    ImVec2 origin = ImGui::GetCursorScreenPos();
    ImVec2 size = ImGui::GetContentRegionAvail();
    const float topBar = 64.0f;
    const float playerBar = 96.0f;
    drawLibTopBar({origin.x, origin.y, size.x, topBar}, library);
    ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + topBar));
    ImGui::BeginChild("songlist", ImVec2(size.x, size.y - topBar - playerBar));
    drawLibGrid(player, library);
    ImGui::EndChild();
    drawLibPlayerBar({origin.x, origin.y + size.y - playerBar, size.x, playerBar}, player, library);

    ImGui::End();

    float step = ImGui::GetIO().DeltaTime / 0.25f;
    nowPlayingSlide += NowPlayingTarget ? step : -step;
    nowPlayingSlide = std::clamp(nowPlayingSlide, 0.0f, 1.0f);

    if (nowPlayingSlide > 0.0f) {
        if (JustOpened) {
            ImGui::SetNextWindowFocus();
            JustOpened = false;
        }
        float t = 1.0f - nowPlayingSlide;
        float eased = 1.0f - t * t * t;
        float offset = (1.0f - eased) * viewport->WorkSize.y;
        ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x, viewport->WorkPos.y + offset));
        ImGui::SetNextWindowSize(viewport->WorkSize);
        ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
        ImGui::Begin("nowplaying", nullptr, flags);

        const ImGuiStyle& style = ImGui::GetStyle();
        float left = ImGui::GetCursorPosX();
        float width = ImGui::GetContentRegionAvail().x;
        float height = ImGui::GetContentRegionAvail().y;
        ImVec2 origin = ImGui::GetCursorScreenPos();
        auto centerX = [&](float itemWidth) { ImGui::SetCursorPosX(left + (width - itemWidth) / 2.0f); };

        float ratio = width / height;
        if (!desktopLayout && ratio > 1.25f) desktopLayout=true;
        else if (desktopLayout && ratio < 1.10f) desktopLayout = false;

        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) NowPlayingTarget = false;

        if (library.empty()) {
            ImGui::Text("Nothing is playing");
        }
        
        else {
            Area full{origin.x, origin.y, width, height};
            const Track& track = library.song(library.currentIndex());
            if (desktopLayout) layoutDesktop(full, track, player, library);
            else layoutPortrait(full, track, player, library);
        }

        ImGui::End();
    }

    if (showMakeLyrics) {
        drawMakeLyrics(library);
    }

    if (showStats) {
        drawStats(stats);
    }
    if (showTopSongs) {
        // keep the numbers fresh even when the stats window is closed
        if (!showStats) {
            statsAge += ImGui::GetIO().DeltaTime;
            if (statsAge > 2.0f) {
                statsSummary = stats.summary();
                statsAge = 0.0f;
            }
        }
        drawTopSongs();
    }

    // A recommended song finished downloading: add it to the library.
    if (!recommender.takeFinished().empty()) library.rescan();
    // A preview finished downloading: play it. Previews that stopped playing get deleted.
    std::filesystem::path preview = recommender.takePreviewToPlay();
    if (!preview.empty()) player.play(preview);
    recommender.cleanPreviews(player.file());
    if (showForYou) {
        drawForYou(player, library, soundcloud, stats);
    }

    if (showEditLyrics) {
        drawEditLyrics(player, library);
    }

    if (showSoundCloud) {
        ImGui::SetNextWindowSize(ImVec2(700, 400), ImGuiCond_Appearing);
        ImGui::Begin("Search 3rd party", &showSoundCloud);
        SearchSnapshot snap = soundcloud.snapshot();
        bool busy = (snap.state == SearchState::Searching);
        ImGui::BeginDisabled(busy);
        ImGui::RadioButton("SoundCloud", &searchSource, 0);
        ImGui::SameLine();
        ImGui::RadioButton("YouTube", &searchSource, 1);
        Source source = searchSource == 1 ? Source::YouTube : Source::SoundCloud;
        const char* hint = source == Source::YouTube ? "Search YouTube..." : "Search SoundCloud...";
        bool enter = ImGui::InputTextWithHint("##scquery", hint, soundCloudQuery, sizeof(soundCloudQuery), ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        bool clicked = ImGui::Button("Search");
        ImGui::EndDisabled();
        if (enter || clicked) {
            if (soundCloudQuery[0] != '\0') {
                soundcloud.startSearch(soundCloudQuery, source);
            }
        }
        if (snap.state == SearchState::Searching) ImGui::Text("Searching...");
        else if (snap.state == SearchState::Error) ImGui::TextColored(ImVec4(1.0f, 0.0f, 0.0f, 1.0f), "%s", snap.error.c_str());
        else if (snap.state == SearchState::Results && snap.results.empty()) ImGui::Text("No results");
        else if (snap.state == SearchState::Results) {
            if (ImGui::BeginTable("scresults", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
                ImGui::TableSetupColumn("Title");
                ImGui::TableSetupColumn("Uploader");
                ImGui::TableSetupColumn("Duration");
                ImGui::TableSetupColumn("");
                ImGui::TableHeadersRow();
                for (const RemoteTrack& track : snap.results) {
                    ImGui::PushID(track.id.c_str());
                    const Download* download = nullptr;
                    for (const Download& d : snap.downloads) {
                        if (d.track.id == track.id) download = &d;
                    }
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(track.title.c_str());
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(track.uploader.c_str());
                    ImGui::TableNextColumn();
                    int minutes, seconds;
                    splitTime(track.duration, minutes, seconds);
                    ImGui::Text("%d:%02d", minutes, seconds);
                    ImGui::TableNextColumn();
                    if (download == nullptr) {
                        if (ImGui::SmallButton("Download MP3")) soundcloud.startDownload(track);
                    }
                    else if (download->state == DownloadState::Downloading) {
                        ImGui::TextDisabled("Downloading...");
                    }
                    else if (download->state == DownloadState::Done) {
                        ImGui::Text("Done");
                    }
                    else {
                        if (ImGui::SmallButton("Failed - retry")) soundcloud.startDownload(track);
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
        }
        ImGui::End();
    }

    ImGui::Render();
    SDL_SetRenderDrawColor(renderer, 0x0d, 0x08, 0x09, 255);
    SDL_RenderClear(renderer);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
    SDL_RenderPresent(renderer);
}

UI::~UI() {
    icons.clear();
    covers.clear();
    bigCovers.clear();
    lyrics.clear();
    if (imguiReady) {
        ImGui_ImplSDLRenderer3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
    }
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
    if (sdlReady) SDL_Quit();
}

static void placeNextWindow(float width, float height) {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImVec2 maxSize(std::max(200.0f, viewport->WorkSize.x - 20.0f), std::max(150.0f, viewport->WorkSize.y - 20.0f));
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(width, maxSize.x), std::min(height, maxSize.y)), ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(200.0f, 150.0f), maxSize);
}

static void keepWindowInside() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImVec2 pos = ImGui::GetWindowPos();
    ImVec2 size = ImGui::GetWindowSize();
    ImVec2 min = viewport->WorkPos;
    ImVec2 max(viewport->WorkPos.x + viewport->WorkSize.x - size.x, viewport->WorkPos.y + viewport->WorkSize.y - size.y);
    ImVec2 clamped(std::clamp(pos.x, min.x, std::max(min.x, max.x)), std::clamp(pos.y, min.y, std::max(min.y, max.y)));
    if (clamped.x != pos.x || clamped.y != pos.y) ImGui::SetWindowPos(clamped);
}

void UI::onMp3Chosen(void *userdata, const char *const *filelist, int filter) {
    if (filelist == nullptr || filelist[0] == nullptr) return;
    UI* ui = static_cast<UI*>(userdata);
    std::lock_guard<std::mutex> lock(ui->folderMutex);
    ui->pendingMp3 = filelist[0];
}

void UI::onTxtChosen(void *userdata, const char *const *filelist, int filter) {
    if (filelist == nullptr || filelist[0] == nullptr) return;
    UI* ui = static_cast<UI*>(userdata);
    std::lock_guard<std::mutex> lock(ui->folderMutex);
    ui->pendingTxt = filelist[0];
}

void UI::saveMadeLyrics(const MakerResult &result) {
    std::filesystem::path target = result.song;
    target.replace_extension(".lrc");
    std::error_code error;
    if (std::filesystem::exists(target, error)) {
        const char* home = std::getenv("HOME");
        std::filesystem::path backup = std::filesystem::path(home ? home : ".") / ".cache" / "crimmusic" / "lrc-backup" / "manual";
        std::filesystem::create_directories(backup, error);
        std::filesystem::copy_file(target, backup / target.filename(), std::filesystem::copy_options::overwrite_existing, error);
    }
    std::ofstream out(target);
    if (!out) {
        makeStatus = "Could not write " + target.filename().string();
        return;
    }
    out << result.lrc;
    out.close();
    lyrics.forget(result.song);
    makeStatus = "Saved " + target.filename().string();
}

void UI::drawMakeLyrics(Library &library) {
    {
        std::string mp3, txt;
        {
            std::lock_guard<std::mutex> lock(folderMutex);
            mp3.swap(pendingMp3);
            txt.swap(pendingTxt);
        }
        if (!mp3.empty()) {
            makeSong = mp3;
            makeStatus.clear();
        }
        if (!txt.empty()) {
            std::ifstream file(txt);
            std::stringstream contents;
            contents << file.rdbuf();
            std::string text = contents.str();
            if (text.size() >= sizeof(makeLyricsText)) text.resize(sizeof(makeLyricsText) - 1);
            std::copy(text.begin(), text.end(), makeLyricsText);
            makeLyricsText[text.size()] = '\0';
        }
    }

    placeNextWindow(640, 620);
    if (!ImGui::Begin("Make lyrics", &showMakeLyrics)) {
        ImGui::End();
        return;
    }
    keepWindowInside();

    static const SDL_DialogFileFilter mp3Filter[] = { { "MP3 audio", "mp3" } };
    static const SDL_DialogFileFilter txtFilter[] = { { "Text files", "txt;lrc" }, { "All files", "*" } };
    if (!library.empty()) dialogLocation = library.currentSong().parent_path().string();

    ImGui::TextDisabled("Song");
    ImGui::TextWrapped("%s", makeSong.empty() ? "(none chosen)" : makeSong.filename().string().c_str());
    if (ImGui::Button("Choose mp3...")) {
        SDL_ShowOpenFileDialog(onMp3Chosen, this, window, mp3Filter, 1, dialogLocation.empty() ? nullptr : dialogLocation.c_str(), false);
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(library.empty());
    if (ImGui::Button("Use current song")) {
        makeSong = library.currentSong();
        makeStatus.clear();
    }
    ImGui::EndDisabled();

    ImGui::Separator();
    ImGui::TextDisabled("Lyrics, one line per lyric line");
    if (ImGui::Button("Load text file...")) {
        SDL_ShowOpenFileDialog(onTxtChosen, this, window, txtFilter, 2, dialogLocation.empty() ? nullptr : dialogLocation.c_str(), false);
    }
    ImGui::SameLine();
    if (ImGui::Button("Clear")) makeLyricsText[0] = '\0';
    ImGui::InputTextMultiline("##makelyrics", makeLyricsText, sizeof(makeLyricsText), ImVec2(-1, 200));

    ImGui::Separator();
    MakerResult result = maker.snapshot();
    bool running = result.state == MakerState::Running;
    bool available = LyricsMaker::available();
    ImGui::BeginDisabled(running || makeSong.empty() || makeLyricsText[0] == '\0' || !available);
    if (ImGui::Button("Make timed lyrics")) {
        makeStatus.clear();
        maker.start(makeSong, makeLyricsText);
    }
    ImGui::EndDisabled();

    if (!available) {
        ImGui::TextColored(hexColor(palette::bright), "The lyrics tool is not set up. Run tools/lyrics/setup.sh first.");
    }
    if (running) {
        int dots = static_cast<int>(ImGui::GetTime() * 2.0) % 4;
        ImGui::Text("Listening to the song and placing the lines%s", std::string(dots, '.').c_str());
        ImGui::TextDisabled("This takes about 10 seconds to a minute.");
    }
    else if (result.state == MakerState::Failed) {
        ImGui::TextColored(hexColor(palette::bright), "%s", result.message.c_str());
    }
    else if (result.state == MakerState::Done) {
        ImGui::TextWrapped("%s", result.song.filename().string().c_str());
        if (result.matches) {
            ImGui::Text("%d lines timed. %.0f%% of the lyric words were heard in the song.", result.lines, result.words * 100.0f);
        }
        else {
            ImGui::TextColored(hexColor(palette::bright), "Warning: only %.0f%% of these words are heard in the song.", result.words * 100.0f);
            ImGui::TextWrapped("These lyrics probably belong to another song, or the song is very hard to understand. Check the preview before saving.");
        }
        if (result.weakLines > 0) {
            ImGui::TextDisabled("%d lines could not be heard clearly, their times are estimated.", result.weakLines);
        }
        if (!result.dropped.empty()) {
            ImGui::TextDisabled("%d repeated lines were left out because they are not sung in this version.", static_cast<int>(result.dropped.size()));
        }

        std::vector<LyricLine> preview = Lyrics::parse(result.lrc);
        ImGui::BeginChild("makepreview", ImVec2(0, 150), ImGuiChildFlags_Borders);
        for (const LyricLine& line : preview) {
            int minutes, seconds;
            splitTime(line.time, minutes, seconds);
            ImGui::TextDisabled("%d:%02d", minutes, seconds);
            ImGui::SameLine();
            ImGui::TextUnformatted(line.text.c_str());
        }
        ImGui::EndChild();

        if (ImGui::Button("Save as .lrc next to the song")) {
            saveMadeLyrics(result);
        }
    }
    if (!makeStatus.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", makeStatus.c_str());
    }

    ImGui::End();
}

static bool parseLrcTime(const char* text, float& seconds) {
    int minutes = 0;
    float secs = 0.0f;
    char extra = 0;
    if (std::sscanf(text, " %d:%f %c", &minutes, &secs, &extra) != 2) return false;
    if (minutes < 0 || secs < 0.0f || secs >= 60.0f) return false;
    seconds = minutes * 60.0f + secs;
    return true;
}

static void formatLrcTime(float seconds, char* out, std::size_t size) {
    if (seconds < 0.0f) seconds = 0.0f;
    int minutes = static_cast<int>(seconds / 60.0f);
    std::snprintf(out, size, "%02d:%05.2f", minutes, seconds - minutes * 60.0f);
}

void UI::loadEditLyrics(const std::filesystem::path &song) {
    editSong = song;
    editHeader.clear();
    editRows.clear();
    editDirty = false;
    editStatus.clear();

    std::filesystem::path lrc = song;
    lrc.replace_extension(".lrc");
    std::ifstream file(lrc);
    if (!file) {
        editStatus = "This song has no lyrics yet. Add lines below.";
        editRows.push_back(EditRow{});
        formatLrcTime(0.0f, editRows.back().time, sizeof(EditRow::time));
        return;
    }

    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<float> times;
        std::size_t pos = 0;
        while (pos < line.size() && line[pos] == '[') {
            std::size_t close = line.find(']', pos);
            if (close == std::string::npos) break;
            float seconds;
            if (!parseLrcTime(line.substr(pos + 1, close - pos - 1).c_str(), seconds)) break;
            times.push_back(seconds);
            pos = close + 1;
        }
        if (times.empty()) {
            if (line.size() > 2 && line.front() == '[' && line.back() == ']') editHeader.push_back(line);
            continue;
        }
        std::string text = line.substr(pos);
        std::size_t start = text.find_first_not_of(' ');
        text = start == std::string::npos ? "" : text.substr(start);
        for (float seconds : times) {
            EditRow row;
            formatLrcTime(seconds, row.time, sizeof(row.time));
            std::snprintf(row.text, sizeof(row.text), "%s", text.c_str());
            editRows.push_back(row);
        }
    }
    std::stable_sort(editRows.begin(), editRows.end(), [](const EditRow& a, const EditRow& b) {
        float ta = 0.0f, tb = 0.0f;
        parseLrcTime(a.time, ta);
        parseLrcTime(b.time, tb);
        return ta < tb;
    });
}

bool UI::saveEditLyrics() {
    std::vector<std::pair<float, std::string>> lines;
    for (const EditRow& row : editRows) {
        float seconds;
        if (!parseLrcTime(row.time, seconds)) {
            editStatus = "Fix the red times first (use mm:ss.xx, for example 01:23.45).";
            return false;
        }
        lines.push_back({seconds, row.text});
    }
    std::stable_sort(lines.begin(), lines.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

    std::filesystem::path target = editSong;
    target.replace_extension(".lrc");
    std::error_code error;
    if (std::filesystem::exists(target, error)) {
        const char* home = std::getenv("HOME");
        std::filesystem::path backup = std::filesystem::path(home ? home : ".") / ".cache" / "crimmusic" / "lrc-backup" / "edits";
        std::filesystem::create_directories(backup, error);
        std::filesystem::copy_file(target, backup / target.filename(), std::filesystem::copy_options::overwrite_existing, error);
    }

    std::ofstream out(target);
    if (!out) {
        editStatus = "Could not write " + target.filename().string();
        return false;
    }
    bool wroteSource = false;
    for (const std::string& header : editHeader) {
        if (header.rfind("[source:", 0) == 0) {
            out << "[source:manual edit]\n";
            wroteSource = true;
        }
        else {
            out << header << "\n";
        }
    }
    if (!wroteSource) out << "[source:manual edit]\n";
    for (const auto& line : lines) {
        char time[16];
        formatLrcTime(line.first, time, sizeof(time));
        out << "[" << time << "] " << line.second << "\n";
    }
    out.close();

    lyrics.forget(editSong);
    loadEditLyrics(editSong);
    editStatus = "Saved " + target.filename().string();
    return true;
}

void UI::drawEditLyrics(Player &player, Library &library) {
    placeNextWindow(720, 640);
    if (!ImGui::Begin("Edit lyrics", &showEditLyrics)) {
        ImGui::End();
        return;
    }
    keepWindowInside();

    ImGui::TextWrapped("%s", editSong.filename().string().c_str());
    bool isCurrent = !library.empty() && library.currentSong() == editSong;
    if (!isCurrent && !library.empty()) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Switch to current song")) {
            loadEditLyrics(library.currentSong());
            isCurrent = true;
        }
    }
    ImGui::TextDisabled("Times are mm:ss.xx. \"now\" sets a line to the current playback position.");

    float position = player.position();
    int playingRow = -1;
    if (isCurrent) {
        for (std::size_t i = 0; i < editRows.size(); i++) {
            float seconds;
            if (parseLrcTime(editRows[i].time, seconds) && seconds <= position) playingRow = static_cast<int>(i);
        }
    }

    float footer = ImGui::GetFrameHeightWithSpacing() * 2 + ImGui::GetStyle().ItemSpacing.y;
    ImGui::BeginChild("editrows", ImVec2(0, -footer), ImGuiChildFlags_Borders);
    int removeRow = -1;
    if (ImGui::BeginTable("editlyrics", 4, ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("time", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("000:00.000").x + ImGui::GetStyle().FramePadding.x * 2);
        ImGui::TableSetupColumn("text", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("now", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("remove", ImGuiTableColumnFlags_WidthFixed);
        for (std::size_t i = 0; i < editRows.size(); i++) {
            EditRow& row = editRows[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            if (static_cast<int>(i) == playingRow) {
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, ImGui::GetColorU32(hexColor(palette::crimson, 0.25f)));
            }

            ImGui::TableNextColumn();
            float seconds;
            bool valid = parseLrcTime(row.time, seconds);
            if (!valid) ImGui::PushStyleColor(ImGuiCol_FrameBg, hexColor(palette::blood));
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputText("##time", row.time, sizeof(row.time))) editDirty = true;
            if (!valid) ImGui::PopStyleColor();

            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputText("##text", row.text, sizeof(row.text))) editDirty = true;

            ImGui::TableNextColumn();
            ImGui::BeginDisabled(!isCurrent);
            if (ImGui::SmallButton("now")) {
                formatLrcTime(position, row.time, sizeof(row.time));
                editDirty = true;
            }
            ImGui::EndDisabled();

            ImGui::TableNextColumn();
            if (ImGui::SmallButton("x")) removeRow = static_cast<int>(i);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();

    if (removeRow >= 0) {
        editRows.erase(editRows.begin() + removeRow);
        editDirty = true;
    }

    if (ImGui::Button("+ Add line")) {
        EditRow row;
        float last = 0.0f;
        if (!editRows.empty()) parseLrcTime(editRows.back().time, last);
        formatLrcTime(isCurrent ? std::max(position, last) : last + 2.0f, row.time, sizeof(row.time));
        editRows.push_back(row);
        editDirty = true;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!editDirty);
    if (ImGui::Button("Save")) saveEditLyrics();
    ImGui::SameLine();
    if (ImGui::Button("Undo changes")) loadEditLyrics(editSong);
    ImGui::EndDisabled();
    if (editDirty) {
        ImGui::SameLine();
        ImGui::TextColored(hexColor(palette::bright), "unsaved changes");
    }
    if (!editStatus.empty()) {
        ImGui::TextDisabled("%s", editStatus.c_str());
    }

    ImGui::End();
}

static float textWidth(ImFont* font, float size, const char* text) {
    return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text).x;
}

static void drawText(ImFont* font, float size, float x, float y, ImU32 colour, const char* text) {
    ImGui::GetWindowDrawList()->AddText(font, size, ImVec2(x, y), colour, text);
}

static std::string fitTextIn(ImFont* font, float size, const std::string& text, float maxWidth) {
    if (textWidth(font, size, text.c_str()) <= maxWidth) return text;
    std::string cut = text;
    while (!cut.empty() && textWidth(font, size, (cut + "...").c_str()) > maxWidth) {
        cut.pop_back();
        while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80) cut.pop_back();
    }
    return cut + "...";
}

bool UI::npIcon(const char* id, const char* icon, float cx, float cy, float size, unsigned int tint) {
    float pad = 8.0f;
    ImGui::SetCursorScreenPos(ImVec2(cx - size / 2 - pad, cy - size / 2 - pad));
    bool clicked = ImGui::InvisibleButton(id, ImVec2(size + pad * 2, size + pad * 2));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (ImGui::IsItemHovered()) dl->AddCircleFilled(ImVec2(cx, cy), size * 0.5f + pad, IM_COL32(255, 255, 255, 18));
    SDL_Texture* tex = icons.get(icon);
    if (tex != nullptr) {
        dl->AddImage((ImTextureID)(intptr_t)tex, ImVec2(cx - size / 2, cy - size / 2), ImVec2(cx + size / 2, cy + size / 2), ImVec2(0, 0), ImVec2(1, 1), tint);
    }
    else {
        drawText(fontRegular, 14.0f, cx - textWidth(fontRegular, 14.0f, icon) / 2, cy - 7.0f, tint, icon);
    }
    return clicked;
}

void UI::drawNpTopBar(Area a, Library& library) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 white = ImGui::GetColorU32(ImGuiCol_Text);
    float cy = a.y + a.h / 2;

    float leftX = a.x + 36;
    ImGui::SetCursorScreenPos(ImVec2(leftX - 20, cy - 18));
    if (ImGui::InvisibleButton("##npclose", ImVec2(40, 36))) NowPlayingTarget = false;
    if (ImGui::IsItemHovered()) dl->AddCircleFilled(ImVec2(leftX, cy), 18, IM_COL32(255, 255, 255, 18));
    ImVec2 chevron[3] = { ImVec2(leftX - 10, cy - 5), ImVec2(leftX, cy + 5), ImVec2(leftX + 10, cy - 5) };
    dl->AddPolyline(chevron, 3, white, ImDrawFlags_None, 2.0f);

    float rightX = a.x + a.w - 36;
    ImGui::SetCursorScreenPos(ImVec2(rightX - 20, cy - 18));
    if (ImGui::InvisibleButton("##npmenu", ImVec2(40, 36))) ImGui::OpenPopup("npmenu");
    if (ImGui::IsItemHovered()) dl->AddCircleFilled(ImVec2(rightX, cy), 18, IM_COL32(255, 255, 255, 18));
    for (int i = -1; i <= 1; i++) dl->AddCircleFilled(ImVec2(rightX + i * 8.0f, cy), 2.5f, white);

    ImGui::SetNextWindowPos(ImVec2(rightX, cy + 18), ImGuiCond_Appearing, ImVec2(1.0f, 0.0f));
    if (ImGui::BeginPopup("npmenu")) {
        if (ImGui::MenuItem("Edit lyrics", nullptr, false, !library.empty())) {
            loadEditLyrics(library.currentSong());
            showEditLyrics = true;
        }
        if (ImGui::MenuItem("Make lyrics", nullptr, false, !library.empty())) {
            makeSong = library.currentSong();
            makeStatus.clear();
            showMakeLyrics = true;
        }
        ImGui::EndPopup();
    }
}

void UI::drawNpHeader(Area a, const Track& track) {
    ImU32 subtle = ImGui::GetColorU32(hexColor(palette::subtle));
    ImU32 text = ImGui::GetColorU32(ImGuiCol_Text);

    const char* label = "NOW PLAYING";
    const float labelSize = 13.0f;
    const float spacing = 4.0f;
    float labelWidth = 0.0f;
    for (const char* c = label; *c; c++) {
        char letter[2] = {*c, '\0'};
        labelWidth += textWidth(fontRegular, labelSize, letter) + spacing;
    }
    labelWidth -= spacing;

    float x = a.x + (a.w - labelWidth) / 2;
    float y = a.y + 6;
    for (const char* c = label; *c; c++) {
        char letter[2] = {*c, '\0'};
        drawText(fontRegular, labelSize, x, y, subtle, letter);
        x += textWidth(fontRegular, labelSize, letter) + spacing;
    }
    y += labelSize + 10;

    const float titleSize = 26.0f;
    std::string title = fitTextIn(fontRegular, titleSize, track.title, a.w);
    drawText(fontRegular, titleSize, a.x + (a.w - textWidth(fontRegular, titleSize, title.c_str())) / 2, y, text, title.c_str());
    y += titleSize + 6;

    const float artistSize = 20.0f;
    std::string artist = fitTextIn(fontRegular, artistSize, track.artist, a.w);
    drawText(fontRegular, artistSize, a.x + (a.w - textWidth(fontRegular, artistSize, artist.c_str())) / 2, y, subtle, artist.c_str());
}

void UI::drawNpCover(Area a, const Track& track) {
    bigCovers.request(track.file);
    auto tex = bigCovers.get(track.file);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 min(a.x, a.y);
    ImVec2 max(a.x + a.w, a.y + a.h);

    if (tex != nullptr) {
        dl->AddImageRounded((ImTextureID)(intptr_t)tex, min, max, ImVec2(0,0), ImVec2(1,1), IM_COL32_WHITE, 12.0f);
    }
    else dl->AddRectFilled(min, max, ImGui::GetColorU32(hexColor(palette::surface)), 12.0f);
}

void UI::drawNpTitle(Area a, const Track& track) {
    ImU32 text = ImGui::GetColorU32(ImGuiCol_Text);
    ImU32 subtle = ImGui::GetColorU32(hexColor(palette::subtle));
    drawText(fontBold, 32, a.x, a.y, text, fitTextIn(fontBold, 32, track.title, a.w).c_str());
    drawText(fontRegular, 22, a.x, a.y + 32 + 4, subtle, fitTextIn(fontRegular, 22, track.artist, a.w).c_str());
}

void UI::drawNpControls(Area a, Player& player, Library& library) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 white = ImGui::GetColorU32(ImGuiCol_Text);
    ImU32 crimson = ImGui::GetColorU32(hexColor(palette::crimson));
    float cy = a.y + a.h / 2;
    float big = std::min(a.h * 0.42f, 38.0f);
    float icon = std::min(a.h * 0.3f, 28.0f);
    float step = a.w / 4;

    if (npIcon("##npshuffle", "shuffle", a.x + icon / 2, cy, icon, library.shuffled() ? crimson : white)) {
        library.setShuffle(!library.shuffled());
    }

    if (npIcon("##npprev", "skip-back", a.x + step, cy, icon, white) && !library.empty()) {
        library.previous();
        player.play(library.currentSong());
    }

    float mx = a.x + a.w / 2;
    ImGui::SetCursorScreenPos(ImVec2(mx - big, cy - big));
    if (ImGui::InvisibleButton("##npplay", ImVec2(big * 2, big * 2))) player.togglePause();
    if (ImGui::IsItemHovered()) dl->AddCircleFilled(ImVec2(mx, cy), big, IM_COL32(224, 16, 64, 40));
    dl->AddCircle(ImVec2(mx, cy), big, crimson, 0, 2.5f);
    SDL_Texture* playTex = icons.get(player.isPlaying() ? "pause" : "play");
    float inner = big * 0.85f;
    if (playTex != nullptr) {
        dl->AddImage((ImTextureID)(intptr_t)playTex, ImVec2(mx - inner / 2, cy - inner / 2), ImVec2(mx + inner / 2, cy + inner / 2), ImVec2(0, 0), ImVec2(1, 1), white);
    }

    if (npIcon("##npnext", "skip-forward", a.x + step * 3, cy, icon, white) && !library.empty()) {
        library.next();
        player.play(library.currentSong());
    }

    RepeatMode mode = library.repeatMode();
    const char* repeatIcon = mode == RepeatMode::Off ? "repeat-off" : mode == RepeatMode::All ? "repeat" : "repeat-1";
    if (npIcon("##nprepeat", repeatIcon, a.x + a.w - icon / 2, cy, icon, mode == RepeatMode::Off ? white : crimson)) {
        if (mode == RepeatMode::All) library.setRepeatMode(RepeatMode::Off);
        else if (mode == RepeatMode::Off) library.setRepeatMode(RepeatMode::One);
        else library.setRepeatMode(RepeatMode::All);
    }
}

// The seek bar. With timesBeside the times go left and right of the bar (library screen),
// otherwise under its ends (now playing screen).
void UI::drawNpProgress(Area a, Player& player, bool timesBeside) {
    const float timeSize = 14.0f;
    const float timeRoom = timesBeside ? 52.0f : 0.0f;
    float barX = a.x + timeRoom;
    float barW = a.w - timeRoom * 2;
    float lineY = timesBeside ? a.y + a.h / 2 : a.y + 8;
    float length = player.length();
    float fraction = length > 0 ? player.position() / length : 0.0f;

    ImGui::SetCursorScreenPos(ImVec2(barX, lineY - 10));
    ImGui::InvisibleButton("##seek", ImVec2(barW, 20));
    bool hovered = ImGui::IsItemHovered();
    bool active = ImGui::IsItemActive();

    if (active && length > 0) {
        float mouseX = ImGui::GetIO().MousePos.x;
        fraction = std::clamp((mouseX - barX) / barW, 0.0f, 1.0f);
        player.seek(fraction*length);
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    float knobX = barX + fraction * barW;
    dl->AddRectFilled(ImVec2(barX, lineY -1.5f), ImVec2(barX + barW, lineY + 1.5f), IM_COL32(255,255,255,50), 2.0f);
    dl->AddRectFilled(ImVec2(barX, lineY - 1.5f), ImVec2(knobX, lineY + 1.5f), ImGui::GetColorU32(hexColor(palette::crimson)), 2.0f);
    dl->AddCircleFilled(ImVec2(knobX, lineY), (hovered || active) ? 8.0f : 6.0f, IM_COL32_WHITE);

    ImU32 subtle = ImGui::GetColorU32(hexColor(palette::subtle));
    float timeY = timesBeside ? lineY - timeSize / 2 - 1 : a.y + 22;
    char buffer[16];
    int minutes, seconds;
    splitTime(fraction * length, minutes, seconds);
    std::snprintf(buffer, sizeof(buffer), "%d:%02d", minutes, seconds);
    float leftX = timesBeside ? barX - 12 - textWidth(fontRegular, timeSize, buffer) : a.x;
    drawText(fontRegular, timeSize, leftX, timeY, subtle, buffer);
    splitTime(length, minutes, seconds);
    std::snprintf(buffer, sizeof(buffer), "%d:%02d", minutes, seconds);
    float rightX = timesBeside ? barX + barW + 12 : a.x + a.w - textWidth(fontRegular, timeSize, buffer);
    drawText(fontRegular, timeSize, rightX, timeY, subtle, buffer);
}

void UI::drawNpLyrics(Area a, Player& player, const Track& track) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const std::vector<LyricLine>& lines = lyrics.linesFor(track.file, track.artist, track.title);
    bool transcribed = lyrics.isTranscribed(track.file);

    float lineTop = a.y + 4;
    float lineBottom = a.y + a.h - 4;
    float fadeLeft = a.x + a.w * 0.08f;
    float fadeRight = a.x + a.w * 0.92f;
    float mid = (fadeLeft + fadeRight) / 2;
    ImU32 clear = IM_COL32(224, 16, 64, 0);
    ImU32 glow = IM_COL32(224, 16, 64, 170);
    for (float ly : { lineTop, lineBottom }) {
        dl->AddRectFilledMultiColor(ImVec2(fadeLeft, ly), ImVec2(mid, ly + 1.5f), clear, glow, glow, clear);
        dl->AddRectFilledMultiColor(ImVec2(mid, ly), ImVec2(fadeRight, ly + 1.5f), glow, clear, clear, glow);
    }

    float position = player.position();
    int current = -1;
    for (std::size_t i = 0; i < lines.size(); i++) {
        if (lines[i].time > position) break;
        current = static_cast<int>(i);
    }
    if (track.file != npLyricSong) {
        npLyricSong = track.file;
        npLyricScroll = static_cast<float>(current);
    }
    float target = static_cast<float>(current);
    npLyricScroll += (target - npLyricScroll) * std::min(1.0f, ImGui::GetIO().DeltaTime * 10.0f);
    if (std::abs(target - npLyricScroll) < 0.001f) npLyricScroll = target;

    if (lines.empty()) {
        const char* none = "No lyrics for this song";
        drawText(fontRegular, 15.0f, a.x + (a.w - textWidth(fontRegular, 15.0f, none)) / 2, a.y + a.h / 2 - 8, ImGui::GetColorU32(hexColor(palette::muted)), none);
        return;
    }

    float centreY = a.y + a.h / 2;
    float spacing = (a.h - 12) / 3.0f;
    ImVec4 pink = transcribed ? hexColor(palette::subtle) : hexColor(palette::pink);
    ImVec4 grey = hexColor(palette::subtle);
    float dim = transcribed ? 0.7f : 1.0f;

    float windowLeft = ImGui::GetWindowPos().x;
    float windowRight = windowLeft + ImGui::GetWindowSize().x;
    float centreX = a.x + a.w / 2;
    float maxWidth = 2.0f * std::min(centreX - windowLeft, windowRight - centreX) - 48.0f;
    dl->PushClipRect(ImVec2(windowLeft, lineTop + 2), ImVec2(windowRight, lineBottom - 1), true);
    int first = static_cast<int>(std::floor(npLyricScroll)) - 2;
    for (int i = first; i <= first + 5; i++) {
        if (i < 0 || static_cast<std::size_t>(i) >= lines.size()) continue;
        float offset = i - npLyricScroll;
        float d = std::min(std::abs(offset), 2.0f);
        float closeness = std::max(0.0f, 1.0f - d);
        float size = 17.0f + 7.0f * closeness;
        ImFont* font = closeness > 0.5f ? fontBold : fontRegular;
        float alpha = (d <= 1.0f ? 0.6f + 0.4f * closeness : 0.6f * std::max(0.0f, 2.0f - d)) * dim;
        ImVec4 colour(grey.x + (pink.x - grey.x) * closeness, grey.y + (pink.y - grey.y) * closeness, grey.z + (pink.z - grey.z) * closeness, alpha);
        std::string text = fitTextIn(font, size, lines[static_cast<std::size_t>(i)].text, maxWidth);
        if (text.empty()) continue;
        float y = centreY + offset * spacing - size / 2;
        drawText(font, size, centreX - textWidth(font, size, text.c_str()) / 2, y, ImGui::GetColorU32(colour), text.c_str());
    }
    dl->PopClipRect();
}

static void drawSpeaker(ImDrawList* dl, float cx, float cy, ImU32 colour) {
    dl->AddRectFilled(ImVec2(cx - 9, cy - 3.5f), ImVec2(cx - 4, cy + 3.5f), colour);
    dl->AddTriangleFilled(ImVec2(cx - 5, cy - 3.5f), ImVec2(cx + 2, cy - 9), ImVec2(cx + 2, cy + 9), colour);
    dl->AddTriangleFilled(ImVec2(cx - 5, cy - 3.5f), ImVec2(cx + 2, cy + 9), ImVec2(cx - 5, cy + 3.5f), colour);
    dl->PathArcTo(ImVec2(cx + 2, cy), 6.0f, -0.9f, 0.9f);
    dl->PathStroke(colour, ImDrawFlags_None, 1.8f);
    dl->PathArcTo(ImVec2(cx + 2, cy), 10.5f, -0.9f, 0.9f);
    dl->PathStroke(colour, ImDrawFlags_None, 1.8f);
}

void UI::drawNpBottomBar(Area a, Player& player, Library& library) {
    ImU32 white = ImGui::GetColorU32(ImGuiCol_Text);
    float cy = a.y + a.h / 2;

    float leftX = a.x + 36;
    if (npIcon("##npqueue", "list-video", leftX, cy, 26.0f, white)) ImGui::OpenPopup("queue");
    ImGui::SetItemTooltip("Queue");
    ImGui::SetNextWindowPos(ImVec2(leftX - 20, a.y), ImGuiCond_Appearing, ImVec2(0.0f, 1.0f));
    drawQueuePopup(player, library);

    float rightX = a.x + a.w - 36;
    ImGui::SetCursorScreenPos(ImVec2(rightX - 20, cy - 18));
    if (ImGui::InvisibleButton("##npvolume", ImVec2(40, 36))) ImGui::OpenPopup("npvolume");
    ImGui::SetItemTooltip("Volume");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (ImGui::IsItemHovered()) dl->AddCircleFilled(ImVec2(rightX, cy), 18, IM_COL32(255, 255, 255, 18));
    drawSpeaker(dl, rightX, cy, white);
    ImGui::SetNextWindowPos(ImVec2(rightX + 20, a.y), ImGuiCond_Appearing, ImVec2(1.0f, 1.0f));
    if (ImGui::BeginPopup("npvolume")) {
        drawVolume(player, 200.0f);
        ImGui::EndPopup();
    }
}

void UI::layoutPortrait(Area full, const Track& track, Player& player, Library& library) {
    const float topBar = 50, header = 90, title = 70, progress = 50, controls = 90, lyrics = 130, bottomBar = 50;
    float fixed = topBar + header + title + progress + controls + lyrics + bottomBar;

    float colW = std::min(full.w, 520.0f);
    float colX = full.x + (full.w - colW) / 2;
    float cover = std::max(80.0f, std::min(colW, full.h - fixed));

    float y = full.y;
    drawNpTopBar({full.x, y, full.w, topBar}, library);                     y += topBar;
    drawNpHeader({colX, y, colW, header}, track);                           y += header;
    drawNpCover({colX + (colW - cover) / 2, y, cover, cover}, track);       y += cover;
    drawNpTitle({colX, y, colW, title}, track);                             y += title;
    drawNpProgress({colX, y, colW, progress}, player);                      y += progress;
    drawNpControls({colX, y, colW, controls}, player, library);             y += controls;
    drawNpLyrics({colX, y, colW, lyrics}, player, track);
    drawNpBottomBar({full.x, full.y + full.h - bottomBar, full.w, bottomBar}, player, library);
}

void UI::layoutDesktop(Area full, const Track& track, Player& player, Library& library) {
    const float topBar = 50, title = 90, progress = 50, controls = 100, lyrics = 160, bottomBar = 50;
    const float margin = full.w * 0.06f;
    const float gap = 60;

    drawNpTopBar({full.x, full.y, full.w, topBar}, library);
    drawNpBottomBar({full.x, full.y + full.h - bottomBar, full.w, bottomBar}, player, library);

    float midY = full.y + topBar;
    float midH = full.h - topBar - bottomBar;

    float cover = std::min(full.w * 0.42f, midH * 0.75f);
    float coverX = full.x + margin;
    float coverY = midY + (midH - cover) / 2;
    drawNpCover({coverX, coverY, cover, cover}, track);

    float rightX = coverX + cover + gap;
    float rightW = full.x + full.w - margin - rightX;

    float block = title + progress + controls + lyrics;
    float y = midY + (midH - block) / 2;
    drawNpTitle({rightX, y, rightW, title}, track);                 y += title;
    drawNpProgress({rightX, y, rightW, progress}, player);          y += progress;
    drawNpControls({rightX, y, rightW, controls}, player, library); y += controls;
    drawNpLyrics({rightX, y, rightW, lyrics}, player, track);
}

// ------------------------------------------------------------------ library screen
// The main screen: a top bar, a grid with every song's cover, and a player bar at the bottom.
// It's drawn the same way as the now playing screen (draw list + invisible buttons) so both look alike.

void UI::drawLibTopBar(Area a, Library& library) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 text = ImGui::GetColorU32(ImGuiCol_Text);
    ImU32 subtle = ImGui::GetColorU32(hexColor(palette::subtle));
    const float margin = 24.0f;
    float cy = a.y + a.h / 2;

    // menu button: three lines
    float mx = a.x + margin + 14;
    ImGui::SetCursorScreenPos(ImVec2(mx - 18, cy - 18));
    if (ImGui::InvisibleButton("##menu", ImVec2(36, 36))) ImGui::OpenPopup("Menu");
    if (ImGui::IsItemHovered()) dl->AddCircleFilled(ImVec2(mx, cy), 18, IM_COL32(255, 255, 255, 18));
    for (int i = -1; i <= 1; i++) dl->AddLine(ImVec2(mx - 9, cy + i * 6.0f), ImVec2(mx + 9, cy + i * 6.0f), text, 2.0f);

    ImGui::SetNextWindowPos(ImVec2(mx - 18, cy + 22), ImGuiCond_Appearing);
    if (ImGui::BeginPopup("Menu")) {
        if (ImGui::MenuItem("Choose folder")) {
            SDL_ShowOpenFolderDialog(onFolderChosen, this, window, nullptr, false);
        }
        ImGui::MenuItem("Settings");
        if (ImGui::MenuItem("Search 3rd party")) {
            showSoundCloud = true;
        }
        if (ImGui::MenuItem("Make lyrics")) {
            showMakeLyrics = true;
        }
        if (ImGui::MenuItem("Edit lyrics", nullptr, false, !library.empty())) {
            loadEditLyrics(library.currentSong());
            showEditLyrics = true;
        }
        if (ImGui::MenuItem("Your stats")) {
            showStats = true;
            statsAge = 1e9f;
        }
        if (ImGui::MenuItem("Top songs")) {
            showTopSongs = true;
            statsAge = 1e9f;
        }
        if (ImGui::MenuItem("For you")) {
            showForYou = true;
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Quit")) quit = true;
        ImGui::EndPopup();
    }

    // "Library  123 songs" (the two texts share a baseline)
    float tx = mx + 32;
    drawText(fontBold, 24, tx, cy - 17, text, "Library");
    char count[32];
    std::snprintf(count, sizeof(count), library.size() == 1 ? "%zu song" : "%zu songs", library.size());
    drawText(fontRegular, 15, tx + textWidth(fontBold, 24, "Library") + 12, cy - 7.5f, subtle, count);

    // right side: Stats and For you pills, then the search box
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 18.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(16, 8));
    float frameH = ImGui::GetFrameHeight();
    float y = cy - frameH / 2;
    float right = a.x + a.w - margin;
    float searchW = std::min(320.0f, a.w * 0.3f);

    // a pill is a rounded button that turns crimson while its window is open
    auto pill = [&](const char* label, bool on, float x) {
        ImGui::PushStyleColor(ImGuiCol_Button, on ? hexColor(palette::crimson, 0.35f) : hexColor(palette::overlay));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, on ? hexColor(palette::crimson, 0.5f) : hexColor(palette::crimson, 0.25f));
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        bool clicked = ImGui::Button(label);
        ImGui::PopStyleColor(2);
        return clicked;
    };
    float pad = ImGui::GetStyle().FramePadding.x * 2;
    float forYouX = right - searchW - 12 - (ImGui::CalcTextSize("For you").x + pad);
    if (pill("For you", showForYou, forYouX)) showForYou = !showForYou;
    float statsX = forYouX - 8 - (ImGui::CalcTextSize("Stats").x + pad);
    if (pill("Stats", showStats, statsX)) {
        showStats = !showStats;
        statsAge = 1e9f; // read the numbers again now
    }

    ImGui::SetCursorScreenPos(ImVec2(right - searchW, y));
    ImGui::SetNextItemWidth(searchW);
    ImGui::SetNextItemAllowOverlap();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_F)) ImGui::SetKeyboardFocusHere();
    ImGui::InputTextWithHint("##search", "Search...  (Ctrl+F)", searchText, sizeof(searchText));
    ImGui::PopStyleVar(2);

    // an x inside the search box to clear it
    if (searchText[0] != '\0') {
        float xx = right - 22;
        ImGui::SetCursorScreenPos(ImVec2(xx - 10, cy - 10));
        if (ImGui::InvisibleButton("##clearsearch", ImVec2(20, 20))) searchText[0] = '\0';
        ImU32 colour = ImGui::IsItemHovered() ? text : subtle;
        dl->AddLine(ImVec2(xx - 4, cy - 4), ImVec2(xx + 4, cy + 4), colour, 1.8f);
        dl->AddLine(ImVec2(xx - 4, cy + 4), ImVec2(xx + 4, cy - 4), colour, 1.8f);
    }
}

void UI::drawLibGrid(Player& player, Library& library) {
    const float margin = 24.0f;
    const float gap = 20.0f;
    const float minTile = 150.0f;      // covers get a bit bigger than this to fill the row
    const float textHeight = 52.0f;    // room for title + artist under a cover
    ImU32 text = ImGui::GetColorU32(ImGuiCol_Text);
    ImU32 subtle = ImGui::GetColorU32(hexColor(palette::subtle));

    ImVec2 start = ImGui::GetCursorScreenPos();
    ImVec2 size = ImGui::GetContentRegionAvail();
    auto centred = [&](ImFont* font, float fontSize, float y, ImU32 colour, const char* line) {
        drawText(font, fontSize, start.x + (size.x - textWidth(font, fontSize, line)) / 2, y, colour, line);
    };

    if (library.empty()) {
        centred(fontBold, 22, start.y + size.y / 2 - 30, text, "No music yet");
        centred(fontRegular, 15, start.y + size.y / 2 + 4, subtle, "Choose a folder from the menu (top left) to fill your library");
        return;
    }

    std::string query = toLower(searchText);
    std::vector<std::size_t> shown;
    for (std::size_t i = 0; i < library.size(); i++) {
        const Track& track = library.song(i);
        if (query.empty() || toLower(track.title + " - " + track.artist).find(query) != std::string::npos) shown.push_back(i);
    }
    if (shown.empty()) {
        std::string line = "No songs match \"" + std::string(searchText) + "\"";
        centred(fontRegular, 16, start.y + size.y / 2 - 12, subtle, line.c_str());
        return;
    }

    // As many columns as fit, then stretch the covers so the row fills the whole width.
    float width = size.x - margin * 2;
    int columns = std::max(1, static_cast<int>((width + gap) / (minTile + gap)));
    float tile = (width - gap * (columns - 1)) / columns;
    float rowHeight = tile + textHeight;
    int rows = (static_cast<int>(shown.size()) + columns - 1) / columns;
    float spacingY = ImGui::GetStyle().ItemSpacing.y;

    ImGui::Dummy(ImVec2(0, std::max(0.0f, 14.0f - spacingY)));
    // The clipper only gives us the rows that are on screen, so a big library stays fast.
    ImGuiListClipper clipper;
    clipper.Begin(rows, rowHeight + gap);
    while (clipper.Step()) {
        for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++) {
            ImVec2 rowStart = ImGui::GetCursorScreenPos();
            for (int col = 0; col < columns; col++) {
                std::size_t k = static_cast<std::size_t>(row * columns + col);
                if (k >= shown.size()) break;
                drawLibTile({rowStart.x + margin + col * (tile + gap), rowStart.y, tile, rowHeight}, shown[k], player, library);
            }
            ImGui::SetCursorScreenPos(rowStart);
            ImGui::Dummy(ImVec2(1.0f, rowHeight + gap - spacingY));
        }
    }
    clipper.End();
}

// One song in the grid: the cover (a.w x a.w) with the title and artist under it.
void UI::drawLibTile(Area a, std::size_t index, Player& player, Library& library) {
    const Track& track = library.song(index);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 crimson = ImGui::GetColorU32(hexColor(palette::crimson));
    const float rounding = 10.0f;

    ImGui::PushID(static_cast<int>(index));
    ImGui::SetCursorScreenPos(ImVec2(a.x, a.y));
    bool clicked = ImGui::InvisibleButton("##tile", ImVec2(a.w, a.h));
    bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();
    if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    bool current = index == library.currentIndex() && !Recommender::isPreview(player.file());
    ImVec2 min(a.x, a.y);
    ImVec2 max(a.x + a.w, a.y + a.w);
    ImVec2 centre((min.x + max.x) / 2, (min.y + max.y) / 2);

    covers.request(track.file);
    SDL_Texture* tex = covers.get(track.file);
    if (tex != nullptr) {
        dl->AddImageRounded((ImTextureID)(intptr_t)tex, min, max, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, rounding);
    }
    else {
        // no cover (yet): a dark square with a little record on it
        dl->AddRectFilled(min, max, ImGui::GetColorU32(hexColor(palette::surface)), rounding);
        dl->AddCircle(centre, a.w * 0.2f, ImGui::GetColorU32(hexColor(palette::muted)), 0, 2.0f);
        dl->AddCircleFilled(centre, a.w * 0.04f, ImGui::GetColorU32(hexColor(palette::muted)));
    }

    if (current) {
        dl->AddRect(ImVec2(min.x - 3, min.y - 3), ImVec2(max.x + 3, max.y + 3), crimson, rounding + 3, 0, 2.5f);
    }

    if (hovered) {
        // darken the cover and show a round play (or pause) button in the middle
        dl->AddRectFilled(min, max, IM_COL32(0, 0, 0, 110), rounding);
        dl->AddCircleFilled(centre, 26, crimson);
        bool pause = current && player.isPlaying();
        SDL_Texture* icon = icons.get(pause ? "pause" : "play");
        float s = 11.0f;
        float nudge = pause ? 0.0f : 1.5f; // a play triangle looks centred a bit to the right
        if (icon != nullptr) dl->AddImage((ImTextureID)(intptr_t)icon, ImVec2(centre.x - s + nudge, centre.y - s), ImVec2(centre.x + s + nudge, centre.y + s));
    }
    else if (current) {
        // little badge with jumping bars for the song that's playing
        ImVec2 badgeMin(min.x + 8, max.y - 8 - 24);
        dl->AddRectFilled(badgeMin, ImVec2(badgeMin.x + 34, badgeMin.y + 24), IM_COL32(0, 0, 0, 170), 12.0f);
        float t = static_cast<float>(ImGui::GetTime());
        ImU32 pink = ImGui::GetColorU32(hexColor(palette::pink));
        for (int b = 0; b < 3; b++) {
            float h = player.isPlaying() ? 4.0f + 8.0f * (0.5f + 0.5f * std::sin(t * (7.0f + b * 2.3f) + b * 1.7f)) : 4.0f;
            float bx = badgeMin.x + 9 + b * 6.0f;
            float bottom = badgeMin.y + 18;
            dl->AddRectFilled(ImVec2(bx, bottom - h), ImVec2(bx + 3.5f, bottom), pink, 1.5f);
        }
    }

    float ty = max.y + 9;
    ImU32 titleColour = current ? ImGui::GetColorU32(hexColor(palette::pink)) : ImGui::GetColorU32(ImGuiCol_Text);
    drawText(fontRegular, 16, a.x + 2, ty, titleColour, fitTextIn(fontRegular, 16, track.title, a.w - 4).c_str());
    drawText(fontRegular, 14, a.x + 2, ty + 22, ImGui::GetColorU32(hexColor(palette::subtle)), fitTextIn(fontRegular, 14, track.artist, a.w - 4).c_str());

    if (clicked) {
        if (current) player.togglePause();
        else {
            library.setCurrent(index);
            player.play(library.currentSong());
        }
    }
}

// A thin volume slider like the seek bar. The mouse wheel works on it too.
void UI::drawVolumeBar(Area a, Player& player) {
    ImGui::SetCursorScreenPos(ImVec2(a.x, a.y));
    ImGui::InvisibleButton("##volumebar", ImVec2(a.w, a.h));
    bool hovered = ImGui::IsItemHovered();
    bool active = ImGui::IsItemActive();
    ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);

    float volume = player.volume();
    if (active) {
        volume = std::clamp((ImGui::GetIO().MousePos.x - a.x) / a.w, 0.0f, 1.0f);
        player.setVolume(volume);
    }
    else if (hovered && ImGui::GetIO().MouseWheel != 0.0f) {
        volume = std::clamp(volume + ImGui::GetIO().MouseWheel * 0.05f, 0.0f, 1.0f);
        player.setVolume(volume);
    }
    if (hovered || active) ImGui::SetTooltip("Volume %d%%", static_cast<int>(std::round(volume * 100)));

    ImDrawList* dl = ImGui::GetWindowDrawList();
    float lineY = a.y + a.h / 2;
    float knobX = a.x + volume * a.w;
    dl->AddRectFilled(ImVec2(a.x, lineY - 1.5f), ImVec2(a.x + a.w, lineY + 1.5f), IM_COL32(255, 255, 255, 50), 2.0f);
    dl->AddRectFilled(ImVec2(a.x, lineY - 1.5f), ImVec2(knobX, lineY + 1.5f), ImGui::GetColorU32(hexColor(palette::crimson)), 2.0f);
    dl->AddCircleFilled(ImVec2(knobX, lineY), (hovered || active) ? 7.0f : 5.0f, IM_COL32_WHITE);
}

void UI::drawLibPlayerBar(Area a, Player& player, Library& library) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 white = ImGui::GetColorU32(ImGuiCol_Text);
    ImU32 subtle = ImGui::GetColorU32(hexColor(palette::subtle));
    ImU32 crimson = ImGui::GetColorU32(hexColor(palette::crimson));
    const float margin = 24.0f;
    float cy = a.y + a.h / 2;

    // background, with a crimson line on top that fades out to the sides
    dl->AddRectFilled(ImVec2(a.x, a.y), ImVec2(a.x + a.w, a.y + a.h), ImGui::GetColorU32(hexColor(palette::surface, 0.9f)));
    float mid = a.x + a.w / 2;
    ImU32 clear = IM_COL32(224, 16, 64, 0);
    ImU32 glow = IM_COL32(224, 16, 64, 150);
    dl->AddRectFilledMultiColor(ImVec2(a.x, a.y), ImVec2(mid, a.y + 1.5f), clear, glow, glow, clear);
    dl->AddRectFilledMultiColor(ImVec2(mid, a.y), ImVec2(a.x + a.w, a.y + 1.5f), glow, clear, clear, glow);

    float centreW = std::min(560.0f, a.w * 0.4f);
    float centreX = a.x + (a.w - centreW) / 2;
    float sideW = centreX - a.x - margin * 2;

    // left: the song that's playing; click it to open the now playing screen
    if (library.empty()) {
        drawText(fontRegular, 15, a.x + margin, cy - 10, subtle, "Nothing playing");
    }
    else {
        bool preview = Recommender::isPreview(player.file());
        const Track& track = library.song(library.currentIndex());
        std::string title = preview ? player.file().stem().string() : track.title;
        std::string artist = preview ? "Preview" : track.artist;
        float cover = a.h - 32;
        ImVec2 coverMin(a.x + margin, cy - cover / 2);
        ImVec2 coverMax(coverMin.x + cover, coverMin.y + cover);

        ImGui::SetCursorScreenPos(coverMin);
        bool open = ImGui::InvisibleButton("##openplaying", ImVec2(std::max(1.0f, sideW), cover));
        bool hovered = ImGui::IsItemHovered();
        if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetItemTooltip("Open now playing");

        SDL_Texture* tex = nullptr;
        if (!preview) {
            covers.request(track.file);
            tex = covers.get(track.file);
        }
        if (tex != nullptr) dl->AddImageRounded((ImTextureID)(intptr_t)tex, coverMin, coverMax, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 8.0f);
        else dl->AddRectFilled(coverMin, coverMax, ImGui::GetColorU32(hexColor(palette::overlay)), 8.0f);

        float tx = coverMax.x + 14;
        float tw = std::max(0.0f, a.x + margin + sideW - tx);
        ImU32 titleColour = hovered ? ImGui::GetColorU32(hexColor(palette::pink)) : white;
        drawText(fontBold, 17, tx, cy - 23, titleColour, fitTextIn(fontBold, 17, title, tw).c_str());
        drawText(fontRegular, 15, tx, cy + 2, subtle, fitTextIn(fontRegular, 15, artist, tw).c_str());
        if (open) {
            NowPlayingTarget = true;
            JustOpened = true;
        }
    }

    // middle: shuffle, previous, play/pause, next, repeat, and the seek bar under them
    float row = a.y + 32;
    float step = 52.0f;
    if (npIcon("##libshuffle", "shuffle", mid - step * 2, row, 18, library.shuffled() ? crimson : white)) {
        library.setShuffle(!library.shuffled());
    }
    if (npIcon("##libprev", "skip-back", mid - step, row, 20, white) && !library.empty()) {
        library.previous();
        player.play(library.currentSong());
    }

    const float playRadius = 19.0f;
    ImGui::SetCursorScreenPos(ImVec2(mid - playRadius, row - playRadius));
    if (ImGui::InvisibleButton("##libplay", ImVec2(playRadius * 2, playRadius * 2))) player.togglePause();
    bool playHovered = ImGui::IsItemHovered();
    dl->AddCircleFilled(ImVec2(mid, row), playRadius, playHovered ? ImGui::GetColorU32(hexColor(palette::bright)) : crimson);
    bool playing = player.isPlaying();
    SDL_Texture* playTex = icons.get(playing ? "pause" : "play");
    float s = 10.0f;
    float nudge = playing ? 0.0f : 1.5f;
    if (playTex != nullptr) dl->AddImage((ImTextureID)(intptr_t)playTex, ImVec2(mid - s + nudge, row - s), ImVec2(mid + s + nudge, row + s));

    if (npIcon("##libnext", "skip-forward", mid + step, row, 20, white) && !library.empty()) {
        library.next();
        player.play(library.currentSong());
    }
    RepeatMode mode = library.repeatMode();
    const char* repeatIcon = mode == RepeatMode::Off ? "repeat-off" : mode == RepeatMode::All ? "repeat" : "repeat-1";
    if (npIcon("##librepeat", repeatIcon, mid + step * 2, row, 18, mode == RepeatMode::Off ? white : crimson)) {
        if (mode == RepeatMode::All) library.setRepeatMode(RepeatMode::Off);
        else if (mode == RepeatMode::Off) library.setRepeatMode(RepeatMode::One);
        else library.setRepeatMode(RepeatMode::All);
    }

    drawNpProgress({centreX, a.y + 58, centreW, 26}, player, true);

    // right: queue, speaker and volume
    const float volumeW = 110.0f;
    float volumeX = a.x + a.w - margin - volumeW;
    drawVolumeBar({volumeX, cy - 10, volumeW, 20}, player);
    drawSpeaker(dl, volumeX - 22, cy, subtle);

    float queueX = volumeX - 70;
    if (npIcon("##libqueue", "list-video", queueX, cy, 20, white)) ImGui::OpenPopup("queue");
    ImGui::SetItemTooltip("Queue");
    ImGui::SetNextWindowPos(ImVec2(a.x + a.w - margin, a.y - 6), ImGuiCond_Appearing, ImVec2(1.0f, 1.0f));
    drawQueuePopup(player, library);
}

// ------------------------------------------------------------------ stats window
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

void UI::drawStats(Stats& stats) {
    // Reading the files every frame would be wasteful; every 2 seconds is plenty.
    statsAge += ImGui::GetIO().DeltaTime;
    if (statsAge > 2.0f) {
        statsSummary = stats.summary();
        statsAge = 0.0f;
    }
    const StatsSummary& sum = statsSummary;

    ImGui::SetNextWindowSize(ImVec2(620, 720), ImGuiCond_Appearing);
    if (!ImGui::Begin("Your stats", &showStats)) {
        ImGui::End();
        return;
    }
    if (sum.seconds < 1.0) {
        ImGui::TextDisabled("No stats yet. Play some music and they show up here.");
        ImGui::End();
        return;
    }
    ImU32 crimson = ImGui::GetColorU32(hexColor(palette::crimson));
    ImU32 bright = ImGui::GetColorU32(hexColor(palette::bright));
    ImU32 surface = ImGui::GetColorU32(hexColor(palette::surface));
    ImU32 subtle = ImGui::GetColorU32(hexColor(palette::subtle));
    ImU32 white = ImGui::GetColorU32(hexColor(palette::text));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float width = ImGui::GetContentRegionAvail().x;

    // --- the big number
    {
        ImVec2 p = ImGui::GetCursorScreenPos();
        float h = 120.0f;
        dl->AddRectFilledMultiColor(p, ImVec2(p.x + width, p.y + h),
                                    ImGui::GetColorU32(hexColor(palette::blood)), crimson, bright, ImGui::GetColorU32(hexColor(palette::blood)));
        drawText(fontRegular, 16.0f, p.x + 18, p.y + 14, white, "You listened for");
        drawText(fontBold, 40.0f, p.x + 18, p.y + 36, white, formatDuration(sum.seconds).c_str());
        std::string devices;
        for (std::size_t i = 0; i < sum.devices.size(); i++) devices += (i ? " + " : "") + sum.devices[i];
        std::string since = "since " + formatDate(sum.since) + "  \xC2\xB7  " + devices;
        drawText(fontRegular, 15.0f, p.x + 18, p.y + 88, white, fitTextIn(fontRegular, 15.0f, since, width - 36).c_str());
        ImGui::Dummy(ImVec2(width, h));
    }
    ImGui::Spacing();

    // --- tiles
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
        { std::to_string(sum.daysListened), "days with music" },
        { std::to_string(sum.longestStreak), "days in a row (best)" },
    };
    const int columns = width > 520 ? 3 : 2;
    float gap = 8.0f;
    float tileW = (width - gap * (columns - 1)) / columns;
    float tileH = 66.0f;
    ImVec2 start = ImGui::GetCursorScreenPos();
    for (std::size_t i = 0; i < tiles.size(); i++) {
        float x = start.x + (i % columns) * (tileW + gap);
        float y = start.y + (i / columns) * (tileH + gap);
        dl->AddRectFilled(ImVec2(x, y), ImVec2(x + tileW, y + tileH), surface, 10.0f);
        drawText(fontBold, 24.0f, x + 12, y + 8, white, fitTextIn(fontBold, 24.0f, tiles[i].value, tileW - 24).c_str());
        drawText(fontRegular, 14.0f, x + 12, y + 40, subtle, tiles[i].label);
    }
    int rows = static_cast<int>((tiles.size() + columns - 1) / columns);
    ImGui::Dummy(ImVec2(width, rows * (tileH + gap)));

    // --- top lists
    auto times = [](int n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); };
    auto ranking = [&](const char* title, const std::vector<StatsSummary::Entry>& entries, auto detail) {
        if (entries.empty()) return;
        ImGui::Spacing();
        ImGui::PushFont(fontBold, 20.0f);
        ImGui::TextUnformatted(title);
        ImGui::PopFont();
        for (std::size_t i = 0; i < entries.size(); i++) {
            const StatsSummary::Entry& e = entries[i];
            ImGui::TextColored(hexColor(i == 0 ? palette::crimson : palette::muted), "%zu", i + 1);
            ImGui::SameLine(30.0f);
            ImGui::TextUnformatted(e.name.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("%s", detail(e).c_str());
        }
    };
    auto by = [](const StatsSummary::Entry& e) { return e.detail.empty() ? std::string() : e.detail + "  \xC2\xB7  "; };
    ranking("Top songs", sum.topSongs, [&](const StatsSummary::Entry& e) {
        return by(e) + times(e.plays, "play", "plays") + ", " + formatDuration(e.seconds);
    });
    if (!sum.allSongs.empty()) {
        std::string label = "See all " + std::to_string(sum.allSongs.size()) + " songs";
        if (ImGui::Button(label.c_str())) showTopSongs = true;
    }
    ranking("Top artists", sum.topArtists, [&](const StatsSummary::Entry& e) {
        return formatDuration(e.seconds) + ", " + times(e.plays, "play", "plays");
    });
    ranking("Played to the end most", sum.mostFinished, [&](const StatsSummary::Entry& e) {
        return by(e) + times(e.fullPlays, "time", "times");
    });
    ranking("Skipped most", sum.mostSkipped, [&](const StatsSummary::Entry& e) {
        return by(e) + times(e.skips, "skip", "skips");
    });

    // --- when you listen: a bar per hour of the day
    ImGui::Spacing();
    ImGui::PushFont(fontBold, 20.0f);
    ImGui::TextUnformatted("When you listen");
    ImGui::PopFont();
    {
        ImVec2 p = ImGui::GetCursorScreenPos();
        float chartH = 90.0f;
        double most = *std::max_element(sum.hours.begin(), sum.hours.end());
        float barGap = 4.0f;
        float barW = (width - barGap * 23) / 24;
        for (int h = 0; h < 24; h++) {
            float x = p.x + h * (barW + barGap);
            float bh = most > 0 ? static_cast<float>(sum.hours[h] / most) * chartH : 0.0f;
            dl->AddRectFilled(ImVec2(x, p.y), ImVec2(x + barW, p.y + chartH), surface, 2.0f);
            if (bh > 0) dl->AddRectFilled(ImVec2(x, p.y + chartH - bh), ImVec2(x + barW, p.y + chartH), h == sum.topHour ? bright : crimson, 2.0f);
            if (h % 6 == 0) {
                char label[8];
                std::snprintf(label, sizeof(label), "%02d:00", h);
                drawText(fontRegular, 13.0f, x, p.y + chartH + 4, subtle, label);
            }
        }
        ImGui::Dummy(ImVec2(width, chartH + 26));
    }
    static const char* weekdays[] = { "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday" };
    if (sum.topHour >= 0) ImGui::Text("Favourite hour:  %02d:00 - %02d:00", sum.topHour, (sum.topHour + 1) % 24);
    if (sum.topWeekday >= 0) ImGui::Text("Favourite day:  %s", weekdays[sum.topWeekday]);
    if (!sum.topDay.empty()) ImGui::Text("Biggest day:  %s (%s)", formatDay(sum.topDay).c_str(), formatDuration(sum.topDaySeconds).c_str());

    ImGui::Spacing();
    ImGui::TextDisabled("Sync on the iPhone to add its stats to these.");
    ImGui::End();
}

// Every song you listened to, in a table. Click a column header to rank by it.
void UI::drawTopSongs() {
    ImGui::SetNextWindowSize(ImVec2(760, 600), ImGuiCond_Appearing);
    if (!ImGui::Begin("Top songs", &showTopSongs)) {
        ImGui::End();
        return;
    }
    using E = StatsSummary::Entry;
    std::vector<E> songs = statsSummary.allSongs;
    if (songs.empty()) {
        ImGui::TextDisabled("No songs yet. Play some music and they show up here.");
        ImGui::End();
        return;
    }

    ImGuiTableFlags flags = ImGuiTableFlags_Sortable | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                            ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable;
    if (ImGui::BeginTable("topsongs", 7, flags)) {
        ImGui::TableSetupScrollFreeze(0, 1); // the header stays visible while scrolling
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_NoSort | ImGuiTableColumnFlags_WidthFixed, 36.0f);
        ImGui::TableSetupColumn("Song", ImGuiTableColumnFlags_WidthStretch, 2.0f);
        ImGui::TableSetupColumn("Artist", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn("Plays", ImGuiTableColumnFlags_DefaultSort | ImGuiTableColumnFlags_PreferSortDescending | ImGuiTableColumnFlags_WidthFixed, 60.0f);
        ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_PreferSortDescending | ImGuiTableColumnFlags_WidthFixed, 80.0f);
        ImGui::TableSetupColumn("Full", ImGuiTableColumnFlags_PreferSortDescending | ImGuiTableColumnFlags_WidthFixed, 50.0f);
        ImGui::TableSetupColumn("Skips", ImGuiTableColumnFlags_PreferSortDescending | ImGuiTableColumnFlags_WidthFixed, 50.0f);
        ImGui::TableHeadersRow();

        // sort the list by the column that was clicked
        if (ImGuiTableSortSpecs* specs = ImGui::TableGetSortSpecs(); specs != nullptr && specs->SpecsCount > 0) {
            const ImGuiTableColumnSortSpecs& spec = specs->Specs[0];
            bool down = spec.SortDirection == ImGuiSortDirection_Descending;
            std::stable_sort(songs.begin(), songs.end(), [&](const E& a, const E& b) {
                int c = 0;
                switch (spec.ColumnIndex) {
                    case 1: c = toLower(a.name).compare(toLower(b.name)); break;
                    case 2: c = toLower(a.detail).compare(toLower(b.detail)); break;
                    case 3: c = a.plays - b.plays; break;
                    case 4: c = a.seconds < b.seconds ? -1 : a.seconds > b.seconds ? 1 : 0; break;
                    case 5: c = a.fullPlays - b.fullPlays; break;
                    case 6: c = a.skips - b.skips; break;
                }
                if (c == 0) return a.seconds > b.seconds;
                return down ? c > 0 : c < 0;
            });
        }

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(songs.size()));
        while (clipper.Step()) {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
                const E& e = songs[static_cast<std::size_t>(i)];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (i < 3) ImGui::TextColored(hexColor(palette::crimson), "%d", i + 1);
                else ImGui::TextDisabled("%d", i + 1);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(e.name.c_str());
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%s", e.detail.c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%d", e.plays);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(formatDuration(e.seconds).c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%d", e.fullPlays);
                ImGui::TableNextColumn();
                ImGui::Text("%d", e.skips);
            }
        }
        ImGui::EndTable();
    }
    ImGui::End();
}

// ------------------------------------------------------------------ "For you"
// HTTP GET for the recommendations (Deezer), done with curl like the lyrics.
int UI::httpGet(const std::string& url, const Recommender::Query& query, std::string& body) {
    std::vector<std::string> args = { "curl", "-s", "-m", "10", "-A", "crimmusic (https://github.com/tgs0180/crimmusic)",
                                      "-w", "\n%{http_code}", "-G", url };
    for (const auto& [name, value] : query) {
        args.push_back("--data-urlencode");
        args.push_back(name + "=" + value);
    }
    std::vector<const char*> argv;
    for (const std::string& arg : args) argv.push_back(arg.c_str());
    argv.push_back(nullptr);

    SDL_Process* process = SDL_CreateProcess(argv.data(), true);
    if (process == nullptr) return 0;
    size_t size = 0;
    int exitCode = -1;
    std::string output;
    void* data = SDL_ReadProcess(process, &size, &exitCode);
    if (data != nullptr) {
        output.assign(static_cast<char*>(data), size);
        SDL_free(data);
    }
    SDL_DestroyProcess(process);
    if (exitCode != 0) return 0;

    // curl put the status code on the last line (because of -w).
    std::size_t newline = output.rfind('\n');
    if (newline == std::string::npos) return 0;
    body = output.substr(0, newline);
    return std::atoi(output.c_str() + newline + 1);
}

void UI::refreshForYou(Library& library, Stats& stats) {
    std::vector<Track> songs;
    for (std::size_t i = 0; i < library.size(); i++) songs.push_back(library.song(i));
    recommender.refresh(stats.summary(), songs);
}

// Search YouTube for the song and download the top result into folder.
// Runs on a background thread (for downloads and previews).
static bool fetchFromYouTube(const Recommendation& wanted, const std::filesystem::path& folder,
                             std::filesystem::path& saved, std::string& error) {
    std::vector<RemoteTrack> results;
    if (!SoundCloud::runSearch(wanted.searchQuery(), Source::YouTube, results, error)) return false;
    if (results.empty()) {
        error = "Nothing found on YouTube";
        return false;
    }
    std::string name = wanted.fileName();
    if (!SoundCloud::runDownload(results.front(), folder, error, name)) return false;
    saved = folder / (name + ".mp3");
    return true;
}

void UI::drawForYou(Player& player, Library& library, SoundCloud& soundcloud, Stats& stats) {
    RecommendSnapshot snap = recommender.snapshot();
    if (snap.state == RecommendState::Idle) {
        refreshForYou(library, stats); // the first time it's opened
        snap = recommender.snapshot();
    }

    ImGui::SetNextWindowSize(ImVec2(820, 560), ImGuiCond_Appearing);
    if (!ImGui::Begin("For you", &showForYou)) {
        ImGui::End();
        return;
    }

    bool loading = snap.state == RecommendState::Loading;
    ImGui::BeginDisabled(loading);
    if (ImGui::Button("New suggestions")) refreshForYou(library, stats);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (!snap.seeds.empty()) {
        std::string based = "Based on ";
        for (std::size_t i = 0; i < snap.seeds.size(); i++) based += (i ? ", " : "") + snap.seeds[i];
        ImGui::TextDisabled("%s", based.c_str());
    }

    std::filesystem::path folder = soundcloud.downloadPath();
    if (folder.empty()) ImGui::TextColored(hexColor(palette::crimson), "Choose a music folder first (menu), so downloads have somewhere to go.");

    if (loading) {
        ImGui::Text("Finding songs you might like...");
    }
    else if (snap.state == RecommendState::Error) {
        ImGui::TextColored(hexColor(palette::crimson), "%s", snap.error.c_str());
    }
    else if (snap.state == RecommendState::Ready && snap.songs.empty()) {
        ImGui::TextDisabled("No new songs found. Try again later or play some other artists.");
    }
    else if (snap.state == RecommendState::Ready) {
        ImGui::TextDisabled("Play and Download search YouTube for the song and use the top result. Played songs are deleted again when something else plays.");
        ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable;
        if (ImGui::BeginTable("foryou", 6, flags)) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 80.0f);
            ImGui::TableSetupColumn("Song", ImGuiTableColumnFlags_WidthStretch, 2.0f);
            ImGui::TableSetupColumn("Artist", ImGuiTableColumnFlags_WidthStretch, 1.3f);
            ImGui::TableSetupColumn("Because you like", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("Length", ImGuiTableColumnFlags_WidthFixed, 60.0f);
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 120.0f);
            ImGui::TableHeadersRow();
            for (std::size_t i = 0; i < snap.songs.size(); i++) {
                const Recommendation& song = snap.songs[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();

                // play: download into the temp folder, then play it
                ImGui::TableNextColumn();
                bool loaded = song.preview == Recommendation::Preview::Ready && player.file() == song.previewFile;
                switch (song.preview) {
                    case Recommendation::Preview::Loading:
                        ImGui::TextDisabled("Loading...");
                        break;
                    case Recommendation::Preview::Failed:
                        if (ImGui::SmallButton("Failed")) recommender.preview(i, fetchFromYouTube);
                        if (ImGui::IsItemHovered() && !song.previewError.empty()) ImGui::SetTooltip("%s - click to try again", song.previewError.c_str());
                        break;
                    default:
                        if (loaded) {
                            if (ImGui::SmallButton(player.isPlaying() ? "Pause" : "Resume")) player.togglePause();
                        }
                        else if (ImGui::SmallButton("Play")) recommender.preview(i, fetchFromYouTube);
                        break;
                }

                ImGui::TableNextColumn();
                if (loaded) ImGui::TextColored(hexColor(palette::crimson), "%s", song.title.c_str());
                else ImGui::TextUnformatted(song.title.c_str());
                if (!song.album.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", song.album.c_str());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(song.artist.c_str());
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%s", song.because.c_str());
                ImGui::TableNextColumn();
                int minutes, seconds;
                splitTime(song.duration, minutes, seconds);
                ImGui::Text("%d:%02d", minutes, seconds);
                ImGui::TableNextColumn();

                bool start = false;
                switch (song.download) {
                    case Recommendation::Download::None:
                        ImGui::BeginDisabled(folder.empty());
                        start = ImGui::SmallButton("Download");
                        ImGui::EndDisabled();
                        break;
                    case Recommendation::Download::Busy:
                        ImGui::TextDisabled("Downloading...");
                        break;
                    case Recommendation::Download::Done:
                        ImGui::Text("In library");
                        break;
                    case Recommendation::Download::Failed:
                        start = ImGui::SmallButton("Failed - retry");
                        if (ImGui::IsItemHovered() && !song.error.empty()) ImGui::SetTooltip("%s", song.error.c_str());
                        break;
                }
                if (start && !folder.empty()) recommender.download(i, fetchFromYouTube, folder);
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }
    ImGui::End();
}
