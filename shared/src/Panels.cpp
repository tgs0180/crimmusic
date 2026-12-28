#include "Panels.hpp"
#include "Artists.hpp"
#include "CoverCache.hpp"
#include "Host.hpp"
#include "Icons.hpp"
#include "Lyrics.hpp"
#include "Recommend.hpp"
#include "StringUtils.hpp"
#include "Tags.hpp"
#include "imgui_internal.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>

using namespace paint;

static std::string plural(std::size_t n, const char* one, const char* many) {
    return std::to_string(n) + " " + (n == 1 ? one : many);
}

static std::string nameOf(const Track& track) { return track.file.filename().string(); }

// ------------------------------------------------------------------ opening and closing
void Panels::open(Page page) {
    stack.clear();
    if (page != Page::Menu) stack.push_back(View{ Page::Menu, "", 0 });
    stack.push_back(View{ page, "", 0 });
    opened = justOpened = true;
    naming = sureDelete = false;
    scrollSpeed = 0;
    if (page == Page::Wrapped) { wrappedCard = 0; wrappedSince = ImGui::GetTime(); }
}

void Panels::openSong(const std::filesystem::path& song) {
    stack.assign(1, View{ Page::Song, song.filename().string(), 0 });
    opened = justOpened = true;
    naming = sureDelete = false;
    scrollSpeed = 0;
}

void Panels::shareLyrics(const std::filesystem::path& song) {
    openSong(song);
    push(Page::ShareLyrics, song.filename().string());
}

void Panels::toggle(Page page) {
    if (isOpen(page)) close();
    else open(page);
}

void Panels::push(Page page, const std::string& arg) {
    stack.push_back(View{ page, arg, 0 });
    naming = sureDelete = false;
    scrollSpeed = 0;
    grabbed.clear();
    if (page == Page::Edit) editing.clear();
    if (page == Page::ShareLyrics) lyricFrom = lyricTo = -1;
    if (page == Page::Wrapped) { wrappedCard = 0; wrappedSince = ImGui::GetTime(); }
}

void Panels::back() {
    if (stack.size() <= 1) close();
    else stack.pop_back();
    naming = sureDelete = false;
    scrollSpeed = 0;
}

std::string Panels::takeToast() {
    std::string m = celebrations.takeMessage();
    if (!m.empty()) return m;
    m.swap(message);
    return m;
}

// ------------------------------------------------------------------ touch
void Panels::readTouch() {
    ImGuiIO& io = ImGui::GetIO();
    touch.down = io.MouseDown[0];
    touch.pressed = io.MouseClicked[0] && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    touch.released = io.MouseReleased[0];
    touch.twice = io.MouseDoubleClicked[0] && ImGui::IsWindowHovered();
    touch.x = io.MousePos.x;
    touch.y = io.MousePos.y;
    if (io.MouseClicked[0]) touch.mine = touch.pressed;
    if (touch.pressed) {
        touch.startX = touch.x;
        touch.startY = touch.y;
        touch.moved = false;
        touch.since = ImGui::GetTime();
    }
    float dx = touch.x - touch.startX, dy = touch.y - touch.startY;
    if ((touch.down || touch.released) && dx * dx + dy * dy > 64) touch.moved = true;
}

bool Panels::tap(const Rect& r) const {
    return touch.mine && touch.released && !touch.moved && r.has(touch.startX, touch.startY) && clip.has(touch.startX, touch.startY);
}

bool Panels::held(const Rect& r) const {
    if (!clip.has(touch.x, touch.y)) return false;
    if (touch.mine && touch.down) return !touch.moved && r.has(touch.startX, touch.startY) && clip.has(touch.startX, touch.startY);
#ifdef SDL_PLATFORM_IOS
    return false;
#else
    return !touch.down && r.has(touch.x, touch.y) && ImGui::IsWindowHovered(); // the mouse is over it
#endif
}

void Panels::scrolling(float contentHeight) {
    float& scroll = stack.back().scroll;
    float dt = std::min(ImGui::GetIO().DeltaTime, 0.05f);
    float most = std::max(0.0f, contentHeight - clip.h);
    if (touch.pressed && clip.has(touch.x, touch.y)) {
        scrollTouch = true;
        scrollStart = scroll;
        scrollSpeed = 0;
    }
    if (!grabbed.empty() || !dragging.empty()) scrollTouch = false;
    if (scrollTouch && touch.down && touch.moved) {
        float target = scrollStart - (touch.y - touch.startY);
        if (dt > 0) scrollSpeed = scrollSpeed * 0.5f + (target - scroll) / dt * 0.5f;
        scroll = target;
    }
    if (!touch.down) scrollTouch = false;
    if (!scrollTouch) {
        scroll += scrollSpeed * dt;
        scrollSpeed *= std::exp(-dt * 3.0f);
        if (std::fabs(scrollSpeed) < 4) scrollSpeed = 0;
    }
    if (ImGui::IsWindowHovered() && clip.has(touch.x, touch.y)) scroll -= ImGui::GetIO().MouseWheel * 80.0f;
    if (!dragging.empty()) { // near the edge: keep going
        float edge = 50;
        if (touch.y < clip.y + edge) scroll -= (clip.y + edge - touch.y) * 8 * dt;
        if (touch.y > clip.y + clip.h - edge) scroll += (touch.y - clip.y - clip.h + edge) * 8 * dt;
    }
    if (scroll < 0 || scroll > most) scrollSpeed = 0;
    scroll = std::clamp(scroll, 0.0f, most);
    if (most > 0 && (scrollTouch || scrollSpeed != 0 || ImGui::IsWindowHovered())) {
        float h = std::max(36.0f, clip.h * clip.h / contentHeight);
        fill(dl, Rect{ clip.x + clip.w - 5, clip.y + (clip.h - h) * (scroll / most), 3, h }, col(muted, 0.7f), 2);
    }
}

// ------------------------------------------------------------------ the parts
void Panels::heading(const std::string& text) {
    y += 8;
    write(dl, f.bold, 19, x, y, col(paint::text), fit(f.bold, 19, text, w));
    y += 32;
}

void Panels::note(const std::string& text, unsigned int colour) {
    for (const std::string& line : wrap(f.regular, 14, text, w)) {
        write(dl, f.regular, 14, x, y, col(colour), line);
        y += 20;
    }
    y += 8;
}

bool Panels::button(const std::string& label, bool strong, bool enabled) {
    Rect r{ x, y, w, 44 };
    bool h = enabled && held(r);
    if (strong && enabled) halo(dl, r, 12 * corners, crimson, 0.7f);
    fill(dl, r, col(!enabled ? surface : strong ? (h ? bright : crimson) : (h ? overlay : surface)), 12);
    centred(dl, f.semi, 16, r.cx(), r.y + 12, col(!enabled ? muted : strong ? paint::text : crimson), fit(f.semi, 16, label, w - 20));
    y += 54;
    return enabled && tap(r);
}

int Panels::buttons(const std::vector<std::string>& labels) {
    int hit = -1;
    float space = 10, each = (w - space * (labels.size() - 1)) / labels.size();
    for (std::size_t i = 0; i < labels.size(); i++) {
        Rect r{ x + i * (each + space), y, each, 44 };
        fill(dl, r, col(held(r) ? overlay : surface), 12);
        centred(dl, f.semi, 15, r.cx(), r.y + 12, col(crimson), fit(f.semi, 15, labels[i], each - 12));
        if (tap(r)) hit = static_cast<int>(i);
    }
    y += 54;
    return hit;
}

int Panels::chips(const std::vector<std::string>& labels, int chosen) {
    int hit = -1;
    float at = x;
    for (std::size_t i = 0; i < labels.size(); i++) {
        std::string label = fit(f.semi, 14, labels[i], w - 30);
        float cw = width(f.semi, 14, label) + 26;
        if (at + cw > x + w && at > x) {
            at = x;
            y += 42;
        }
        Rect r{ at, y, cw, 34 };
        bool on = static_cast<int>(i) == chosen;
        if (on) halo(dl, r, 17 * corners, crimson, 0.6f);
        fill(dl, r, col(on ? crimson : held(r) ? overlay : surface), 17);
        centred(dl, f.semi, 14, r.cx(), r.y + 8, col(on ? paint::text : subtle), label);
        if (tap(r)) hit = static_cast<int>(i);
        at += cw + 8;
    }
    y += 46;
    return hit;
}

bool Panels::toggleRow(const std::string& label, const std::string& about, bool& value) {
    std::vector<std::string> lines = about.empty() ? std::vector<std::string>{} : wrap(f.regular, 13, about, w - 66);
    Rect r{ x, y, w, 32 + lines.size() * 18.0f };
    write(dl, f.semi, 16, x, y + 6, col(paint::text), fit(f.semi, 16, label, w - 66));
    for (std::size_t i = 0; i < lines.size(); i++) write(dl, f.regular, 13, x, y + 29 + i * 18, col(subtle), lines[i]);
    Rect track{ x + w - 48, y + 3, 48, 28 };
    bool hit = tap(r);
    if (hit) value = !value;
    // the knob slides over
    ImGuiStorage* store = ImGui::GetStateStorage();
    float* k = store->GetFloatRef(ImGui::GetID(label.c_str()), value ? 1.0f : 0.0f);
    *k += ((value ? 1.0f : 0.0f) - *k) * std::min(1.0f, ImGui::GetIO().DeltaTime * 18);
    halo(dl, track, 14 * corners, crimson, 0.6f * *k);
    fill(dl, track, col(mix(overlay, crimson, *k)), 14);
    dl->AddCircleFilled(ImVec2(track.x + 14 + 20 * *k, track.cy()), 10.5f, col(paint::text));
    y += r.h + 14;
    return hit;
}

bool Panels::slider(const char* id, const std::string& label, float& value, float low, float high, float normal, const std::function<std::string(float)>& show) {
    write(dl, f.semi, 15, x, y, col(paint::text), label);
    Rect bar{ x + 8, y + 34, w - 16, 4 };
    Rect hit{ x, y + 18, w, 36 };
    float before = value;
    bool here = touch.mine && hit.has(touch.startX, touch.startY) && clip.has(touch.startX, touch.startY);
    float dx = std::fabs(touch.x - touch.startX), dy = std::fabs(touch.y - touch.startY);
    // Only when the finger moves sideways, so scrolling over a slider is safe.
    if (grabbed.empty() && here && touch.down && dx > 5 && dx > dy) grabbed = id;
    bool mine = grabbed == id;
    if (mine || (here && tap(hit))) {
        value = low + (high - low) * std::clamp((touch.x - bar.x) / bar.w, 0.0f, 1.0f);
        if (std::fabs(value - normal) < (high - low) * 0.025f) value = normal; // sticks to the middle
    }
    if (touch.twice && hit.has(touch.x, touch.y) && clip.has(touch.x, touch.y)) value = normal;
    std::string shown = show(value);
    write(dl, f.regular, 14, x + w - width(f.regular, 14, shown), y + 1, col(value == normal ? subtle : pink), shown);
    auto at = [&](float v) { return bar.x + bar.w * (v - low) / (high - low); };
    fill(dl, bar, col(paint::text, 0.16f), 2);
    float from = std::min(at(normal), at(value)), to = std::max(at(normal), at(value));
    if (to - from > 1) halo(dl, Rect{ from, bar.y, to - from, bar.h }, 2, crimson, 0.6f);
    fill(dl, Rect{ from, bar.y, to - from, bar.h }, col(crimson), 2);
    if (normal > low && normal < high) fill(dl, Rect{ at(normal) - 1, bar.y - 4, 2, 12 }, col(muted), 1);
    dl->AddCircleFilled(ImVec2(at(value), bar.cy()), mine ? 11.0f : 8.5f, col(paint::text));
    y += 64;
    return value != before;
}

bool Panels::row(IconFn icon, const std::string& label, const std::string& about, const std::string& right, unsigned int colour) {
    Rect r{ x - 8, y, w + 16, 52 };
    if (onScreen(r.y, r.h)) {
        if (held(r)) fill(dl, r, col(surface), 12);
        float tx = x;
        if (icon != nullptr) {
            icon(dl, x + 12, r.cy(), 22, col(colour == paint::text ? crimson : colour));
            tx += 38;
        }
        float rw = right.empty() ? 0 : width(f.regular, 14, right) + 8;
        float tw = x + w - rw - tx;
        if (about.empty()) write(dl, f.semi, 16, tx, r.y + 16, col(colour), fit(f.semi, 16, label, tw));
        else {
            write(dl, f.semi, 16, tx, r.y + 7, col(colour), fit(f.semi, 16, label, tw));
            write(dl, f.regular, 13, tx, r.y + 28, col(subtle), fit(f.regular, 13, about, tw));
        }
        if (!right.empty()) write(dl, f.regular, 14, x + w - rw + 8, r.y + 17, col(subtle), right);
    }
    y += 52;
    return tap(r);
}

bool Panels::field(const char* id, const char* hint, char* text, std::size_t size, bool secret) {
    Rect r{ x, y, w, 42 };
    fill(dl, r, col(surface), 10);
    ImGui::PushFont(f.regular, 16);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, col(muted));
    ImGui::SetCursorScreenPos(ImVec2(r.x + 12, r.y + (r.h - ImGui::GetFrameHeight()) / 2));
    ImGui::SetNextItemWidth(r.w - 24);
    if (focusField) {
        ImGui::SetKeyboardFocusHere();
        focusField = false;
    }
    bool enter = ImGui::InputTextWithHint(id, hint, text, size, ImGuiInputTextFlags_EnterReturnsTrue | (secret ? ImGuiInputTextFlags_Password : 0));
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar();
    ImGui::PopFont();
    y += 52;
    return enter;
}

void Panels::songCover(const std::filesystem::path& file, const Rect& r, float rounding) {
    env->covers.request(file);
    SDL_Texture* texture = env->covers.get(file);
    if (texture != nullptr) dl->AddImageRounded((ImTextureID)(intptr_t)texture, r.min(), r.max(), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, rounding * corners);
    else {
        fill(dl, r, col(overlay), rounding);
        icon::note(dl, r.cx(), r.cy(), r.w * 0.42f, col(muted));
    }
}

void Panels::songText(const Track& track, float tx, float top, float tw, bool current) {
    write(dl, f.semi, 15, tx, top + 9, col(current ? bright : paint::text), fit(f.semi, 15, track.title, tw));
    write(dl, f.regular, 13, tx, top + 30, col(subtle), fit(f.regular, 13, track.artist, tw));
}

// ------------------------------------------------------------------ dragging rows
bool Panels::dragHandle(const char* list, int index, int count, float rowsTop, float rowHeight) {
    Rect grip{ x + w - 34, rowsTop + index * rowHeight, 44, rowHeight };
    if (dragging.empty() && touch.pressed && grip.has(touch.x, touch.y) && clip.has(touch.x, touch.y)) {
        dragging = list;
        dragFrom = dragTo = index;
        dropped = false;
    }
    if (dragging != list || dragFrom != index) return false;
    dragY = touch.y - rowHeight / 2;
    dragTo = std::clamp(static_cast<int>(std::floor((touch.y - rowsTop) / rowHeight)), 0, count - 1);
    if (!touch.down) dropped = true;
    return true;
}

// The other rows make room for the one that's being dragged.
float Panels::dragShift(const char* list, int index, float rowHeight) const {
    if (dragging != list || index == dragFrom) return 0;
    if (index > dragFrom && index <= dragTo) return -rowHeight;
    if (index < dragFrom && index >= dragTo) return rowHeight;
    return 0;
}

bool Panels::takeDrop(const char* list, int& from, int& to) {
    if (dragging != list) return false;
    if (!touch.down && !dropped) dropped = true; // (its row scrolled out of sight)
    if (!dropped) return false;
    from = dragFrom;
    to = dragTo;
    dragging.clear();
    dragFrom = dragTo = -1;
    dropped = false;
    return from != to;
}

// ------------------------------------------------------------------ lists of songs
void Panels::playButtons(const std::vector<std::size_t>& list, const std::string& name) {
    int hit = buttons({ "Play", "Shuffle" });
    if (hit < 0 || list.empty()) return;
    Library& library = env->library;
    if (hit == 0) {
        library.setShuffle(false);
        library.playFrom(list, list.front(), name);
    }
    else {
        library.setShuffle(true);
        library.playFrom(list, list[static_cast<std::size_t>(SDL_rand(static_cast<Sint32>(list.size())))], name);
    }
    env->player.play(library.currentSong());
}

void Panels::songs(const std::vector<std::size_t>& list, const std::string& name, const std::string& ownList) {
    const float h = 58;
    const float top = y;
    Library& library = env->library;
    int from = 0, to = 0;
    if (!ownList.empty() && takeDrop("songs", from, to)) {
        // The playlist can also hold songs that aren't on this device, so look up the real places.
        const Playlist* p = env->session.collection.playlist(ownList);
        auto place = [&](int i) { return static_cast<std::size_t>(std::find(p->songs.begin(), p->songs.end(), nameOf(library.song(list[i]))) - p->songs.begin()); };
        if (p != nullptr && from < static_cast<int>(list.size()) && to < static_cast<int>(list.size())) env->session.collection.move(ownList, place(from), place(to));
        y = top + list.size() * h;
        return;
    }
    for (int pass = 0; pass < 2; pass++) { // the dragged row is drawn last, on top
        for (int i = 0; i < static_cast<int>(list.size()); i++) {
            bool lifted = dragging == "songs" && dragFrom == i;
            if (lifted != (pass == 1)) continue;
            float rowTop = top + i * h;
            if (!lifted && !onScreen(rowTop - h, h * 3)) continue;
            if (!ownList.empty()) dragHandle("songs", i, static_cast<int>(list.size()), top, h);
            lifted = dragging == "songs" && dragFrom == i;
            if (lifted && pass == 0) continue;
            rowTop = lifted ? dragY : rowTop + dragShift("songs", i, h);

            const Track& track = library.song(list[i]);
            bool current = env->player.file() == track.file;
            Rect r{ x - 8, rowTop, w + 16, h };
            float right = ownList.empty() ? 36 : 72;
            Rect dots{ x + w - right - 2, rowTop, 38, h };
            Rect body{ r.x, r.y, dots.x - r.x, h };
            if (lifted) fill(dl, r, col(overlay), 12);
            else if (dragging.empty() && held(body)) fill(dl, r, col(surface), 12);
            songCover(track.file, Rect{ x, rowTop + 7, 44, 44 }, 6);
            songText(track, x + 56, rowTop + 2, w - 56 - right - 8, current);
            icon::dots(dl, dots.cx(), dots.cy(), 20, col(held(dots) ? paint::text : muted));
            if (!ownList.empty()) icon::grip(dl, x + w - 14, r.cy(), 20, col(lifted ? pink : muted));
            if (!dragging.empty()) continue;
            if (tap(dots)) push(Page::Song, nameOf(track));
            else if (tap(body)) {
                if (current) env->player.togglePause();
                else {
                    library.playFrom(list, list[i], name);
                    env->player.play(library.currentSong());
                }
            }
            if (stack.back().page == Page::Song) return;
        }
    }
    y = top + list.size() * h;
}

// ------------------------------------------------------------------ the window
std::string Panels::title(const View& view) const {
    switch (view.page) {
        case Page::Menu: return "More";
        case Page::Sound: return "Sound";
        case Page::Transitions: return "Transitions";
        case Page::Sleep: return "Sleep timer";
        case Page::Queue: return "Queue";
        case Page::Playlists: return "Playlists";
        case Page::Playlist: {
            const Playlist* p = env->session.collection.playlist(view.arg);
            return p == nullptr ? "Playlist" : p->name;
        }
        case Page::Auto: return Session::autoListName(static_cast<AutoList>(std::atoi(view.arg.c_str())));
        case Page::Artists: return "Artists";
        case Page::Albums: return "Albums";
        case Page::Artist:
        case Page::Album: return view.arg;
        case Page::Song: return "Song";
        case Page::AddTo: return "Add to playlist";
        case Page::Edit: return "Edit song";
        case Page::ShareLyrics: return "Share lyrics";
        case Page::Awards: return "Awards";
        case Page::Wrapped: return "Wrapped";
        case Page::Looks: return "Looks";
        case Page::Adjust: return "Adjust look";
        case Page::Scrobble: return "ListenBrainz";
        case Page::Backup: return "Backup";
        case Page::Sort: return "Order";
    }
    return "";
}

void Panels::draw(Env& e, const Rect& screen, float insetTop, float insetBottom) {
    env = &e;
    f = e.fonts;
    celebrations.check(e.session);
    if (std::string news = e.session.takeNews(); !news.empty()) toast(news);

    float dt = std::min(ImGui::GetIO().DeltaTime, 0.05f);
    slide = std::clamp(slide + (opened ? dt : -dt) / 0.22f, 0.0f, 1.0f);

    // A picture or backup that was picked while a dialog was open.
    std::filesystem::path picked;
    host::Pick kind = host::takePicked(picked);
    if (kind == host::Pick::Picture) newCover = picked;
    if (kind == host::Pick::Backup) toast(e.session.restoreBackup(picked, e.stats));

    if (slide > 0 && !stack.empty()) {
        bool whole = screen.w < 640;
        float pw = whole ? screen.w : 430;
        float shown = opened ? easeOut(slide) : slide * slide;
        Rect panel{ screen.x + screen.w - pw * shown, screen.y, pw, screen.h };
        ImGui::SetNextWindowPos(panel.min());
        ImGui::SetNextWindowSize(ImVec2(panel.w, panel.h));
        if (justOpened) ImGui::SetNextWindowFocus();
        justOpened = false;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, col(base));
        ImGui::Begin("panel", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(3);
        // Stay on top of the now playing screen when that gets clicked (but under menus).
        if (!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        dl = ImGui::GetWindowDrawList();
        theme::backdrop(dl, panel, whole ? 0.7f : 0.45f); // (softer, there's a lot to read here)
        readTouch();
        if (!opened) touch.mine = false;
        if (!whole) {
            dl->AddRectFilledMultiColor(panel.min(), ImVec2(panel.x + 1.5f, panel.y + panel.h / 2), col(crimson, 0), col(crimson, 0), col(crimson, 0.7f), col(crimson, 0.7f));
            dl->AddRectFilledMultiColor(ImVec2(panel.x, panel.y + panel.h / 2), ImVec2(panel.x + 1.5f, panel.y + panel.h), col(crimson, 0.7f), col(crimson, 0.7f), col(crimson, 0), col(crimson, 0));
        }

        // --- title bar: back, title, close
        const float side = 20, bar = 56;
        float cy = panel.y + insetTop + bar / 2;
        clip = panel; // (so the buttons up here can be tapped)
        View view = stack.back();
        Rect backButton{ panel.x, cy - 28, 52, 56 };
        Rect closeButton{ panel.x + panel.w - 52, cy - 28, 52, 56 };
        bool canGoBack = stack.size() > 1;
        if (canGoBack) icon::chevronLeft(dl, panel.x + 26, cy, 24, col(held(backButton) ? pink : crimson));
        float tx = panel.x + (canGoBack ? 50 : side);
        std::string heading = fit(f.bold, 24, title(view), closeButton.x - tx - 6);
        haloText(dl, f.bold, 24, tx, cy - 14, crimson, 1, heading);
        write(dl, f.bold, 24, tx, cy - 14, col(paint::text), heading);
        icon::cross(dl, closeButton.cx(), cy, 24, col(held(closeButton) ? paint::text : subtle));
        bool goBack = canGoBack && tap(backButton);
        bool goAway = tap(closeButton) || (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::GetIO().WantTextInput);

        // --- the screen itself
        clip = Rect{ panel.x, panel.y + insetTop + bar, panel.w, panel.h - insetTop - bar };
        x = panel.x + side;
        w = panel.w - side * 2;
        float start = clip.y + 6 - view.scroll;
        y = start;
        if (!touch.down && grabbed.size() > 0 && !touch.released) grabbed.clear();
        dl->PushClipRect(clip.min(), clip.max(), true);
        std::size_t depth = stack.size();
        drawPage(view);
        float height = y - start + insetBottom + 24;
        if (touch.released) grabbed.clear();
        if (depth == stack.size()) scrolling(height);
        dl->PopClipRect();

        if (goBack) back();
        else if (goAway) close();
        ImGui::End();
    }
    if (!opened && slide <= 0) { stack.clear(); dragging.clear(); grabbed.clear(); }

    celebrations.draw(screen, insetTop, f);
    env = nullptr;
}

void Panels::finishFrame(SDL_Renderer* renderer, SDL_Window* window) {
    std::filesystem::path file = pictures.finish(renderer);
    if (file.empty()) {
        if (pictures.failed()) toast("Could not make the picture");
        return;
    }
    toast(host::shareFile(window, file));
    std::error_code error;
#ifndef SDL_PLATFORM_IOS
    std::filesystem::remove(file, error); // (on iPhone the share sheet still needs it)
#endif
}

void Panels::drawPage(const View& view) {
    switch (view.page) {
        case Page::Menu: pageMenu(); break;
        case Page::Sound: pageSound(); break;
        case Page::Transitions: pageTransitions(); break;
        case Page::Sleep: pageSleep(); break;
        case Page::Queue: pageQueue(); break;
        case Page::Playlists: pagePlaylists(); break;
        case Page::Playlist: pagePlaylist(view.arg); break;
        case Page::Auto: pageAuto(view.arg); break;
        case Page::Artists: pageGroups(true); break;
        case Page::Albums: pageGroups(false); break;
        case Page::Artist: pageGroup(true, view.arg); break;
        case Page::Album: pageGroup(false, view.arg); break;
        case Page::Song: pageSong(view.arg); break;
        case Page::AddTo: pageAddTo(view.arg); break;
        case Page::Edit: pageEdit(view.arg); break;
        case Page::ShareLyrics: pageShareLyrics(view.arg); break;
        case Page::Awards: pageAwards(); break;
        case Page::Wrapped: pageWrapped(); break;
        case Page::Looks: pageLooks(); break;
        case Page::Adjust: pageAdjust(); break;
        case Page::Scrobble: pageScrobble(); break;
        case Page::Backup: pageBackup(); break;
        case Page::Sort: pageSort(); break;
    }
}

// ------------------------------------------------------------------ menu
void Panels::pageMenu() {
    Session& s = env->session;
    static const char* transitions[] = { "Off", "Gapless", "Crossfade", "Smart" };
    static const char* scopes[] = { "", "This artist", "This song" };
    std::string sleep = s.sleepsAfterSong() ? "After this song" : s.sleeping() ? clock(s.sleepSecondsLeft()) : "Off";
    std::string sound = scopes[static_cast<int>(s.soundScope(env->library))];
    if (sound.empty()) sound = s.sound(env->library).isFlat() ? "" : "On";
    int earned = 0;
    for (const Award& a : allAwards()) if (awardValue(a, s.numbers(), s.collection) >= a.goal) earned++;

    heading("Music");
    if (row(icon::queue, "Queue", "", plural(env->library.queue().size(), "song", "songs"))) push(Page::Queue);
    if (row(icon::heart_, "Playlists", "", std::to_string(s.collection.playlists().size()))) push(Page::Playlists);
    if (row(icon::person, "Artists")) push(Page::Artists);
    if (row(icon::disc, "Albums")) push(Page::Albums);
    heading("Listening");
    if (row(icon::sliders, "Sound", "Equalizer, bass, reverb, speed", sound)) push(Page::Sound);
    if (row(icon::blend, "Transitions", "How songs follow each other", transitions[static_cast<int>(s.options.transition)])) push(Page::Transitions);
    if (row(icon::moon, "Sleep timer", "", sleep)) push(Page::Sleep);
    if (row(icon::eye, "Looks", "Colours, glow, backgrounds, visualizer", fit(f.regular, 14, s.options.look.name, 120))) push(Page::Looks);
    heading("You");
    if (row(icon::trophy, "Awards", "Streak, daily goal and calendar", std::to_string(earned) + "/" + std::to_string(allAwards().size()))) push(Page::Awards);
    if (row(icon::sparkle, "Wrapped", "Your year in music")) push(Page::Wrapped);
    if (row(icon::cloud, "ListenBrainz", "Keep your history online", s.scrobbler.hasToken() ? "On" : "Off")) push(Page::Scrobble);
    if (row(icon::box, "Backup", "Playlists, stats and settings in one file")) push(Page::Backup);
}

// ------------------------------------------------------------------ sound
void Panels::equalizer(SoundSettings& sound, bool& changed) {
    const float h = 170;
    Rect area{ x, y, w, h };
    fill(dl, area, col(surface), 14);
    const auto& bands = SoundSettings::bandFrequencies();
    float step = (w - 16) / SoundSettings::bandCount;
    float top = y + 22, bottom = y + h - 34;
    dl->AddLine(ImVec2(x + 12, (top + bottom) / 2), ImVec2(x + w - 12, (top + bottom) / 2), col(muted, 0.4f), 1);
    for (int i = 0; i < SoundSettings::bandCount; i++) {
        float cx = x + 8 + step * (i + 0.5f);
        Rect hit{ cx - step / 2, y, step, h };
        std::string id = "eq" + std::to_string(i);
        if (touch.pressed && hit.has(touch.x, touch.y) && clip.has(touch.x, touch.y)) grabbed = id;
        float& value = sound.eq[i];
        float before = value;
        if (grabbed == id && (touch.moved || touch.released)) {
            value = 12 - 24 * std::clamp((touch.y - top) / (bottom - top), 0.0f, 1.0f);
            if (std::fabs(value) < 0.6f) value = 0;
        }
        if (touch.twice && hit.has(touch.x, touch.y)) { value = 0; grabbed.clear(); }
        if (value != before) changed = true;
        float at = top + (bottom - top) * (12 - value) / 24;
        fill(dl, Rect{ cx - 2, top, 4, bottom - top }, col(paint::text, 0.12f), 2);
        float middle = (top + bottom) / 2;
        fill(dl, Rect{ cx - 2, std::min(at, middle), 4, std::fabs(at - middle) }, col(crimson), 2);
        dl->AddCircleFilled(ImVec2(cx, at), grabbed == id ? 9.0f : 7.0f, col(paint::text));
        std::string label = bands[i] >= 1000 ? std::to_string(static_cast<int>(bands[i] / 1000)) + "k" : std::to_string(static_cast<int>(bands[i]));
        centred(dl, f.regular, 11, cx, y + h - 20, col(subtle), label);
        if (value != 0) {
            char number[8];
            std::snprintf(number, sizeof(number), "%+.0f", value);
            centred(dl, f.regular, 11, cx, y + 5, col(pink), number);
        }
    }
    y += h + 16;
}

void Panels::pageSound() {
    Session& s = env->session;
    Library& library = env->library;
    Session::Scope scope = s.soundScope(library);
    SoundSettings sound = s.sound(library);
    bool changed = false;

    if (!library.empty()) {
        const Track& track = library.song(library.currentIndex());
        note("These settings are for:");
        y -= 6;
        int hit = chips({ "Everything", fit(f.semi, 14, track.artist, 150), "This song" }, static_cast<int>(scope));
        if (hit >= 0 && hit != static_cast<int>(scope)) {
            // To something wider: forget the special settings. Otherwise: start from what you hear now.
            if (hit <= 1) s.dropSound(library, Session::Scope::Song);
            if (hit == 0) s.dropSound(library, Session::Scope::Artist);
            else s.setSound(library, static_cast<Session::Scope>(hit), sound);
            return;
        }
        if (scope == Session::Scope::Song) note("Only \"" + track.title + "\" sounds like this. Tap Everything to undo.", muted);
        if (scope == Session::Scope::Artist) note("Only songs by " + track.artist + " sound like this. Tap Everything to undo.", muted);
    }

    heading("Presets");
    std::vector<std::string> names;
    std::vector<SoundSettings> values;
    for (const auto& [name, preset] : SoundSettings::builtInPresets()) { names.push_back(name); values.push_back(preset); }
    std::size_t builtIn = names.size();
    for (const auto& [name, saved] : s.collection.presets) if (!saved.deleted) { names.push_back(name); values.push_back(saved.sound); }
    int chosen = -1;
    for (std::size_t i = 0; i < values.size(); i++) if (values[i] == sound) chosen = static_cast<int>(i);
    int hit = chips(names, chosen);
    if (hit >= 0) { sound = values[hit]; changed = true; }
    if (naming) {
        bool enter = field("##presetname", "Name of your preset", nameText, sizeof(nameText));
        int b = buttons({ "Save", "Cancel" });
        if ((enter || b == 0) && nameText[0] != '\0') {
            s.collection.setSound(s.collection.presets, nameText, sound);
            toast(std::string("Saved \"") + nameText + "\"");
            naming = false;
        }
        if (b == 1) naming = false;
    }
    else if (chosen >= static_cast<int>(builtIn)) {
        if (button("Delete preset \"" + names[chosen] + "\"")) s.collection.dropSound(s.collection.presets, names[chosen]);
    }
    else if (chosen < 0 && button("Save as preset")) {
        naming = focusField = true;
        nameText[0] = '\0';
    }

    auto percent = [](float v) { return std::to_string(static_cast<int>(std::round(v * 100))) + "%"; };
    auto decibel = [](float v) { char t[16]; std::snprintf(t, sizeof(t), "%+.1f dB", v); return std::string(v == 0 ? "0 dB" : t); };
    heading("Tone");
    changed |= slider("boost", "Bass boost", sound.bassBoost, 0, 1, 0, percent);
    changed |= slider("bass", "Bass", sound.bass, -12, 12, 0, decibel);
    changed |= slider("mid", "Mid", sound.mid, -12, 12, 0, decibel);
    changed |= slider("treble", "Treble", sound.treble, -12, 12, 0, decibel);
    heading("Equalizer");
    equalizer(sound, changed);
    heading("Speed");
    changed |= slider("speed", "Speed", sound.speed, 0.5f, 2.0f, 1.0f, [](float v) { char t[16]; std::snprintf(t, sizeof(t), "%.2fx", v); return std::string(t); });
    changed |= toggleRow("Keep the pitch", "Off: faster also sounds higher and slower sounds deeper, like nightcore and slowed songs.", sound.keepPitch);
    heading("Effects");
    changed |= slider("reverb", "Reverb", sound.reverb, 0, 1, 0, percent);
    changed |= slider("echo", "Echo", sound.echo, 0, 1, 0, percent);
    changed |= slider("around", "8D (use headphones)", sound.around, 0, 1, 0, percent);
    changed |= toggleRow("Limiter", "Keeps loud bass from crackling. Best left on.", sound.limiter);
    if (button("Back to normal", false, !sound.isFlat())) { sound = SoundSettings{}; changed = true; }

    if (changed) s.setSound(library, scope, sound);
}

// ------------------------------------------------------------------ transitions
void Panels::pageTransitions() {
    Session& s = env->session;
    AppOptions& o = s.options;
    bool changed = false;
    note("How one song goes over into the next.");
    int hit = chips({ "Off", "Gapless", "Crossfade", "Smart" }, static_cast<int>(o.transition));
    if (hit >= 0) { o.transition = static_cast<Transition>(hit); changed = true; }
    static const char* about[] = {
        "The next song starts when this one is over.",
        "No pause at all between songs. Good for albums and live recordings.",
        "The end of a song fades into the start of the next one.",
        "Like a DJ: if both songs have a clear beat and about the same tempo, the beats are put on top of each other. Otherwise it's a normal crossfade.",
    };
    note(about[static_cast<int>(o.transition)], muted);
    if (o.transition == Transition::Crossfade || o.transition == Transition::Smart) {
        changed |= slider("blend", "Length", o.blendSeconds, 1, 15, 6, [](float v) { return std::to_string(static_cast<int>(std::round(v))) + " s"; });
        o.blendSeconds = std::round(o.blendSeconds);
    }
    heading("More");
    changed |= toggleRow("Skip silence", "Leaves out the silence at the start and end of songs.", o.skipSilence);
    changed |= toggleRow("Soft pause and skip", "Fades out for a moment instead of stopping at once.", o.softPause);
    if (changed) s.optionsChanged();

    heading("Up next");
    std::size_t next = env->library.repeatMode() == RepeatMode::One ? env->library.currentIndex() : env->library.peekNext();
    if (next < env->library.size()) {
        const Track& t = env->library.song(next);
        songCover(t.file, Rect{ x, y, 48, 48 }, 6);
        songText(t, x + 60, y - 2, w - 60, false);
        y += 60;
        const SongShape* now = s.analysis.get(env->player.file());
        const SongShape* then = s.analysis.get(t.file);
        auto tempo = [](const SongShape* shape) { return shape == nullptr ? std::string("...") : shape->bpm > 0 ? std::to_string(static_cast<int>(std::round(shape->bpm))) + " BPM" : std::string("no clear beat"); };
        if (o.transition == Transition::Smart) note("Tempo: " + tempo(now) + " now, " + tempo(then) + " next." + (s.planText.empty() ? "" : " Plan: " + s.planText + "."), muted);
    }
    else note("Nothing planned.", muted);
}

// ------------------------------------------------------------------ sleep timer
void Panels::pageSleep() {
    Session& s = env->session;
    if (s.sleeping()) {
        float cy = y + 90;
        icon::moon(dl, x + w / 2, cy - 30, 60, col(crimson));
        centred(dl, f.bold, 34, x + w / 2, cy + 16, col(paint::text), s.sleepsAfterSong() ? "After this song" : clock(s.sleepSecondsLeft()));
        y += 170;
        note(s.sleepsAfterSong() ? "The music stops when this song is over." : "The music fades out during the last 20 seconds.");
        if (button("Turn off", true)) s.cancelSleep();
        heading("Change it");
    }
    else note("Stop the music after a while.");
    static const int minutes[] = { 5, 10, 15, 20, 30, 45, 60, 90, 120 };
    std::vector<std::string> labels;
    for (int m : minutes) labels.push_back(std::to_string(m) + " min");
    labels.push_back("End of this song");
    int hit = chips(labels, -1);
    if (hit == 9) s.sleepAfterSong();
    else if (hit >= 0) s.sleepIn(static_cast<float>(minutes[hit]));
    if (hit >= 0) toast(hit == 9 ? "Stopping after this song" : "Good night in " + labels[hit]);
}

// ------------------------------------------------------------------ queue
void Panels::pageQueue() {
    Library& library = env->library;
    if (library.empty()) { note("It's quiet in here..."); return; }
    int from = 0, to = 0;
    if (takeDrop("queue", from, to)) library.moveInQueue(from, to);
    std::vector<QueueItem> queue = library.queue();

    write(dl, f.semi, 14, x, y, col(subtle), "Now");
    y += 24;
    const Track& now = library.song(library.currentIndex());
    songCover(now.file, Rect{ x, y, 48, 48 }, 6);
    songText(now, x + 60, y - 2, w - 60, true);
    y += 62;
    std::string source;
    if (!library.playingFrom().empty()) source = "From " + library.playingFrom() + ", ";
    write(dl, f.semi, 14, x, y, col(subtle), fit(f.semi, 14, source + plural(queue.size(), "song", "songs") + " to go", w));
    y += 26;
    bool manual = std::any_of(queue.begin(), queue.end(), [](const QueueItem& i) { return i.manual; });
    if (manual && button("Remove what I added")) { library.clearQueued(); return; }
    if (queue.empty()) { note("Nothing after this song.", muted); return; }

    const float h = 58, top = y;
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < static_cast<int>(queue.size()); i++) {
            float rowTop = top + i * h;
            bool lifted = dragging == "queue" && dragFrom == i;
            if (!lifted && !onScreen(rowTop - h, h * 3)) continue;
            if (pass == 0) dragHandle("queue", i, static_cast<int>(queue.size()), top, h);
            else if (lifted) dragHandle("queue", i, static_cast<int>(queue.size()), top, h);
            lifted = dragging == "queue" && dragFrom == i;
            if (lifted != (pass == 1)) continue;
            rowTop = lifted ? dragY : rowTop + dragShift("queue", i, h);
            const Track& track = library.song(queue[i].song);
            Rect r{ x - 8, rowTop, w + 16, h };
            Rect remove{ x + w - 74, rowTop, 38, h };
            Rect body{ r.x, r.y, remove.x - r.x, h };
            if (lifted) fill(dl, r, col(overlay), 12);
            else if (dragging.empty() && held(body)) fill(dl, r, col(surface), 12);
            songCover(track.file, Rect{ x, rowTop + 7, 44, 44 }, 6);
            songText(track, x + 56, rowTop + 2, w - 56 - 82, false);
            if (queue[i].manual) dl->AddCircleFilled(ImVec2(x + 44, rowTop + 9), 5, col(crimson)); // added by you
            icon::cross(dl, remove.cx(), remove.cy(), 18, col(held(remove) ? bright : muted));
            icon::grip(dl, x + w - 14, r.cy(), 20, col(lifted ? pink : muted));
            if (!dragging.empty()) continue;
            if (tap(remove)) { library.removeFromQueue(i); y = top + queue.size() * h; return; }
            if (tap(body)) {
                library.skipTo(i);
                env->player.play(library.currentSong());
                y = top + queue.size() * h;
                return;
            }
        }
    }
    y = top + queue.size() * h;
}

// ------------------------------------------------------------------ playlists
void Panels::pagePlaylists() {
    Session& s = env->session;
    if (naming) {
        bool enter = field("##listname", "Name of the playlist", nameText, sizeof(nameText));
        int b = buttons({ "Make it", "Cancel" });
        if ((enter || b == 0) && nameText[0] != '\0') {
            std::string id = s.collection.create(nameText);
            naming = false;
            push(Page::Playlist, id);
            return;
        }
        if (b == 1) naming = false;
    }
    else if (button("New playlist", true)) {
        naming = focusField = true;
        nameText[0] = '\0';
    }
    heading("Yours");
    for (const Playlist* p : s.collection.playlists()) {
        bool likes = p->id == Collection::likesId;
        std::vector<std::size_t> list = s.songsOf(env->library, *p);
        Rect art{ x, y + 4, 44, 44 };
        if (likes || list.empty()) {
            fill(dl, art, col(likes ? crimson : overlay), 8);
            if (likes) icon::heart(dl, art.cx(), art.cy(), 24, col(paint::text), true);
            else icon::note(dl, art.cx(), art.cy(), 20, col(muted));
        }
        else songCover(env->library.song(list.front()).file, art, 8);
        Rect r{ x - 8, y, w + 16, 54 };
        if (held(r)) dl->AddRect(r.min(), r.max(), col(overlay), 12, 1.5f);
        write(dl, f.semi, 16, x + 56, y + 7, col(paint::text), fit(f.semi, 16, p->name, w - 60));
        write(dl, f.regular, 13, x + 56, y + 29, col(subtle), plural(list.size(), "song", "songs"));
        y += 56;
        if (tap(r)) { push(Page::Playlist, p->id); return; }
    }
    heading("Made for you");
    const IconFn icons[] = { icon::repeat, icon::plus, icon::moon, icon::sparkle };
    for (int i = 0; i < 4; i++) {
        AutoList which = static_cast<AutoList>(i);
        static const char* about[] = { "The 50 you play the most", "The 50 newest", "Not heard in the last month", "Still waiting for their first time" };
        if (row(icons[i], Session::autoListName(which), about[i])) push(Page::Auto, std::to_string(i));
    }
}

void Panels::pagePlaylist(const std::string& id) {
    Session& s = env->session;
    const Playlist* p = s.collection.playlist(id);
    if (p == nullptr) { note("This playlist is gone."); return; }
    std::string name = p->name;
    std::vector<std::size_t> list = s.songsOf(env->library, *p);
    std::size_t missing = p->songs.size() - list.size();
    note(plural(list.size(), "song", "songs") + (missing > 0 ? ", and " + std::to_string(missing) + " not on this device" : ""));
    if (!list.empty()) playButtons(list, name);
    if (id != Collection::likesId) {
        if (naming) {
            bool enter = field("##rename", "New name", nameText, sizeof(nameText));
            int b = buttons({ "Save", "Cancel" });
            if ((enter || b == 0) && nameText[0] != '\0') { s.collection.rename(id, nameText); naming = false; }
            if (b == 1) naming = false;
        }
        else if (sureDelete) {
            note("Delete this playlist? The songs stay in your library.", bright);
            int b = buttons({ "Delete", "Keep it" });
            if (b == 0) { s.collection.remove(id); back(); toast("Deleted \"" + name + "\""); return; }
            if (b == 1) sureDelete = false;
        }
        else {
            int b = buttons({ "Rename", "Delete" });
            if (b == 0) { naming = focusField = true; std::snprintf(nameText, sizeof(nameText), "%s", name.c_str()); }
            if (b == 1) sureDelete = true;
        }
    }
    if (list.empty()) { note("Empty. Open a song's menu (the three dots) and pick Add to playlist.", muted); return; }
    songs(list, name, id);
}

void Panels::pageAuto(const std::string& which) {
    AutoList kind = static_cast<AutoList>(std::clamp(std::atoi(which.c_str()), 0, 3));
    std::vector<std::size_t> list = env->session.autoList(env->library, kind);
    note(plural(list.size(), "song", "songs") + ". This list updates itself.");
    if (list.empty()) {
        note(kind == AutoList::Forgotten ? "No forgotten songs yet. Songs show up here when you haven't heard them for a month." : "Nothing here.", muted);
        return;
    }
    playButtons(list, Session::autoListName(kind));
    songs(list, Session::autoListName(kind), "");
}

// ------------------------------------------------------------------ artists and albums
void Panels::pageGroups(bool artists) {
    struct Group { std::string name; std::vector<std::size_t> songs; std::size_t cover = 0; bool own = false; };
    std::map<std::string, Group> groups;
    ArtistSpelling spelling;
    for (std::size_t i = 0; i < env->library.size(); i++) {
        const Track& t = env->library.song(i);
        auto put = [&](const std::string& name, bool main) {
            if (name.empty()) return;
            Group& g = groups[toLower(name)];
            if (g.name.empty()) g.name = name;
            // (rather the cover of their own song than of one they're featured on)
            if (g.songs.empty() || (main && !g.own)) g.cover = i;
            g.own = g.own || main;
            g.songs.push_back(i);
        };
        if (!artists) { put(t.album, true); continue; }
        for (std::size_t k = 0; k < t.artists.size(); k++) {
            spelling.add(t.artists[k], k == 0);
            put(t.artists[k], k == 0);
        }
    }
    if (artists) for (auto& [key, g] : groups) g.name = spelling.best(g.name);
    note(plural(groups.size(), artists ? "artist" : "album", artists ? "artists" : "albums"));
    if (groups.empty()) note("Your songs have no album names. You can add them with Edit in a song's menu.", muted);
    for (const auto& [key, g] : groups) {
        if (onScreen(y, 58)) {
            Rect r{ x - 8, y, w + 16, 58 };
            if (held(r)) fill(dl, r, col(surface), 12);
            songCover(env->library.song(g.cover).file, Rect{ x, y + 6, 46, 46 }, artists ? 23.0f : 6.0f);
            write(dl, f.semi, 16, x + 58, y + 10, col(paint::text), fit(f.semi, 16, g.name, w - 62));
            std::string about = plural(g.songs.size(), "song", "songs");
            if (!artists) about = env->library.song(g.songs.front()).artist + "  \xC2\xB7  " + about;
            write(dl, f.regular, 13, x + 58, y + 32, col(subtle), fit(f.regular, 13, about, w - 62));
            if (tap(r)) { push(artists ? Page::Artist : Page::Album, g.name); return; }
        }
        y += 58;
    }
}

void Panels::pageGroup(bool artists, const std::string& name) {
    std::string wanted = toLower(name);
    std::vector<std::size_t> list;
    std::map<std::string, std::pair<std::string, std::size_t>> albums; // albums of this artist
    std::size_t cover = 0;
    bool own = false;  // found a song of their own, not just a feature
    for (std::size_t i = 0; i < env->library.size(); i++) {
        const Track& t = env->library.song(i);
        if (artists) {
            auto on = std::find_if(t.artists.begin(), t.artists.end(), [&](const std::string& a) { return toLower(a) == wanted; });
            if (on == t.artists.end()) continue;
            if (list.empty() || (!own && on == t.artists.begin())) cover = i;
            own = own || on == t.artists.begin();
        }
        else {
            if (toLower(t.album) != wanted) continue;
            if (list.empty()) cover = i;
        }
        list.push_back(i);
        if (artists && !t.album.empty()) albums.emplace(toLower(t.album), std::make_pair(t.album, i));
    }
    if (list.empty()) { note("No songs here anymore."); return; }

    double seconds = 0;
    int plays = 0;
    std::map<std::string, bool> mine;
    for (std::size_t i : list) mine[nameOf(env->library.song(i))] = true;
    for (const StatsSummary::Entry& e : env->session.numbers().allSongs) if (mine.count(e.file) != 0) { seconds += e.seconds; plays += e.plays; }
    Rect art{ x, y, 92, 92 };
    songCover(env->library.song(cover).file, art, artists ? 46.0f : 10.0f);
    write(dl, f.bold, 20, x + 108, y + 14, col(paint::text), fit(f.bold, 20, name, w - 108));
    write(dl, f.regular, 14, x + 108, y + 42, col(subtle), plural(list.size(), "song", "songs") + "  \xC2\xB7  " + plural(plays, "play", "plays"));
    write(dl, f.regular, 14, x + 108, y + 62, col(subtle), duration(seconds) + " listened");
    y += 108;
    playButtons(list, name);
    if (albums.size() > 1) {
        heading("Albums");
        std::vector<std::string> names;
        for (const auto& [key, album] : albums) names.push_back(album.first);
        int hit = chips(names, -1);
        if (hit >= 0) { push(Page::Album, names[hit]); return; }
        heading("Songs");
    }
    songs(list, name, "");
}

// ------------------------------------------------------------------ one song
void Panels::pageSong(const std::string& file) {
    Session& s = env->session;
    Library& library = env->library;
    std::size_t index = library.find(file);
    if (index >= library.size()) { note("This song isn't here anymore."); return; }
    const Track track = library.song(index);
    songCover(track.file, Rect{ x, y, 72, 72 }, 10);
    write(dl, f.bold, 19, x + 86, y + 12, col(paint::text), fit(f.bold, 19, track.title, w - 86));
    write(dl, f.regular, 15, x + 86, y + 38, col(subtle), fit(f.regular, 15, track.artist, w - 86));
    y += 88;
    bool liked = s.collection.liked(file);
    bool current = library.currentIndex() == index;
    if (row(icon::play, "Play next")) { library.playNext(index); toast("Plays next"); close(); }
    if (row(icon::queue, "Add to queue")) { library.addToQueue(index); toast("Added to the queue"); close(); }
    if (row(liked ? icon::heart_ : icon::heartEmpty, liked ? "Remove from likes" : "Add to likes")) s.collection.setLiked(file, !liked);
    if (row(icon::plus, "Add to playlist")) { push(Page::AddTo, file); return; }
    if (stack.size() > 1 && stack[stack.size() - 2].page == Page::Playlist) {
        std::string list = stack[stack.size() - 2].arg;
        const Playlist* p = s.collection.playlist(list);
        if (p != nullptr && p->has(file) && list != Collection::likesId && row(icon::cross, "Remove from " + p->name)) {
            s.collection.take(list, file);
            back();
            return;
        }
    }
    for (const std::string& artist : track.artists) {
        if (row(icon::person, "Go to artist", artist)) { push(Page::Artist, artist); return; }
    }
    if (!track.album.empty() && row(icon::disc, "Go to album", track.album)) { push(Page::Album, track.album); return; }
    if (current && row(icon::sliders, "Sound", "Equalizer and effects")) { push(Page::Sound); return; }
    if (row(icon::share, "Share lyrics", "Make a picture of a few lines")) { push(Page::ShareLyrics, file); return; }
    if (row(icon::pencil, "Edit title, artist and cover")) { push(Page::Edit, file); return; }
    if (sureDelete) {
        gap(8);
#ifdef SDL_PLATFORM_IOS
        note("Delete this song from your iPhone?", bright);
#else
        note("Move this song to the trash?", bright);
#endif
        int b = buttons({ "Delete", "Keep it" });
        if (b == 0) {
            bool ok = s.deleteSong(env->player, library, index);
            toast(ok ? "Deleted " + track.title : "Could not delete this song");
            if (ok) back();
            return;
        }
        if (b == 1) sureDelete = false;
    }
    else if (row(icon::trash, "Delete song", "", "", bright)) sureDelete = true;
}

void Panels::pageAddTo(const std::string& file) {
    Session& s = env->session;
    if (naming) {
        bool enter = field("##addname", "Name of the playlist", nameText, sizeof(nameText));
        int b = buttons({ "Make it", "Cancel" });
        if ((enter || b == 0) && nameText[0] != '\0') {
            s.collection.add(s.collection.create(nameText), file);
            toast(std::string("Added to ") + nameText);
            naming = false;
        }
        if (b == 1) naming = false;
    }
    else if (button("New playlist", true)) { naming = focusField = true; nameText[0] = '\0'; }
    for (const Playlist* p : s.collection.playlists()) {
        bool in = p->has(file);
        std::string id = p->id, name = p->name;
        if (row(in ? icon::check : icon::plus, name, "", in ? "In it" : "")) {
            if (in) s.collection.take(id, file);
            else s.collection.add(id, file);
            toast((in ? "Removed from " : "Added to ") + name);
            return;
        }
    }
}

void Panels::pageEdit(const std::string& file) {
    Library& library = env->library;
    std::size_t index = library.find(file);
    if (index >= library.size()) { note("This song isn't here anymore."); return; }
    const Track track = library.song(index);
    if (editing != file) {
        editing = file;
        newCover.clear();
        std::snprintf(titleText, sizeof(titleText), "%s", track.title.c_str());
        std::snprintf(artistText, sizeof(artistText), "%s", track.artist.c_str());
        std::snprintf(albumText, sizeof(albumText), "%s", track.album.c_str());
    }
    note("Title");
    y -= 6;
    field("##title", "Title", titleText, sizeof(titleText));
    note("Artist");
    y -= 6;
    field("##artist", "Artist", artistText, sizeof(artistText));
    note("Album");
    y -= 6;
    field("##album", "Album", albumText, sizeof(albumText));
    songCover(track.file, Rect{ x, y, 64, 64 }, 8);
    Rect pick{ x + 78, y + 10, w - 78, 44 };
    fill(dl, pick, col(held(pick) ? overlay : surface), 12);
    centred(dl, f.semi, 15, pick.cx(), pick.y + 12, col(crimson), newCover.empty() ? "Choose another cover" : "New cover chosen");
    if (tap(pick)) host::pickFile(env->window, host::Pick::Picture);
    y += 80;
    if (button("Save", true, titleText[0] != '\0')) {
        std::string problem = writeTags(track.file, TagEdit{ titleText, artistText, albumText, newCover });
        if (!problem.empty()) { toast(problem); return; }
        env->covers.forget(track.file);
        env->bigCovers.forget(track.file);
        env->session.songEdited(library, env->stats, file, titleText, artistText, albumText);
        toast("Saved");
        back();
    }
}

// ------------------------------------------------------------------ sharing lyrics
void Panels::pageShareLyrics(const std::string& file) {
    Library& library = env->library;
    std::size_t index = library.find(file);
    if (index >= library.size()) { note("This song isn't here anymore."); return; }
    const Track track = library.song(index);
    const std::vector<LyricLine>& lines = env->lyrics.linesFor(track.file, track.artist, track.title);
    if (lines.empty()) { note("No lyrics for this song."); return; }
    const int most = 6;
    if (lyricFrom < 0 || lyricTo >= static_cast<int>(lines.size())) {
        // Start with the line that's being sung.
        lyricFrom = 0;
        if (env->player.file() == track.file) for (std::size_t i = 0; i < lines.size() && lines[i].time <= env->player.position(); i++) lyricFrom = static_cast<int>(i);
        while (lines[lyricFrom].text.empty() && lyricFrom + 1 < static_cast<int>(lines.size())) lyricFrom++;
        lyricTo = lyricFrom;
    }
    std::vector<std::string> chosen;
    for (int i = lyricFrom; i <= lyricTo; i++) if (!lines[i].text.empty()) chosen.push_back(lines[i].text);

    env->bigCovers.request(track.file);
    SDL_Texture* cover = env->bigCovers.get(track.file);
    float size = std::min(w, 340.0f);
    Rect card{ x + (w - size) / 2, y, size, size };
    cards::lyric(dl, f, card, chosen, track.title, track.artist, cover, lyricStyle);
    y += size + 14;
    int hit = chips({ accentTurn == 0 ? "Crimson" : "Colour", "Dark", "Light", "Cover" }, lyricStyle);
    if (hit >= 0) lyricStyle = hit;
    if (button("Share picture", true, !chosen.empty())) {
        Fonts fonts = f;
        int style = lyricStyle;
        pictures.start(1080, 1080, "crimmusic lyrics.png", [=](ImDrawList* list, const Rect& r) {
            cards::lyric(list, fonts, r, chosen, track.title, track.artist, cover, style);
        });
    }
    heading("Pick the lines");
    note("Tap the first and the last line (up to " + std::to_string(most) + ").");
    for (int i = 0; i < static_cast<int>(lines.size()); i++) {
        if (lines[i].text.empty()) continue;
        Rect r{ x - 8, y, w + 16, 34 };
        if (onScreen(r.y, r.h)) {
            bool on = i >= lyricFrom && i <= lyricTo;
            if (on) fill(dl, r, col(crimson, 0.28f), 8);
            else if (held(r)) fill(dl, r, col(surface), 8);
            write(dl, on ? f.semi : f.regular, 15, x, y + 8, col(on ? paint::text : subtle), fit(on ? f.semi : f.regular, 15, lines[i].text, w));
            if (tap(r)) {
                if (lyricFrom == lyricTo && i != lyricFrom && std::abs(i - lyricFrom) < most) {
                    lyricTo = std::max(i, lyricFrom);
                    lyricFrom = std::min(i, lyricFrom);
                }
                else lyricFrom = lyricTo = i;
            }
        }
        y += 34;
    }
}

// ------------------------------------------------------------------ awards
void Panels::pageAwards() {
    Session& s = env->session;
    const StatsSummary& n = s.numbers();
    float t = static_cast<float>(ImGui::GetTime());

    // --- streak and daily goal next to each other; tap one to see its animation
    float half = (w - 12) / 2, h = 170;
    Rect streak{ x, y, half, h }, goal{ x + half + 12, y, half, h };
    fill(dl, streak, col(held(streak) ? overlay : surface), 16);
    fill(dl, goal, col(held(goal) ? overlay : surface), 16);
    bool burning = n.streak > 0;
    icon::flame(dl, streak.cx(), y + 52, 66, col(burning ? 0xff7a2f : muted), col(burning ? gold : overlay), burning ? t : 0);
    centred(dl, f.bold, 26, streak.cx(), y + 94, col(paint::text), plural(static_cast<std::size_t>(n.streak), "day", "days"));
    centred(dl, f.regular, 13, streak.cx(), y + 126, col(subtle), "in a row");
    centred(dl, f.regular, 12, streak.cx(), y + 145, col(muted), "best: " + std::to_string(n.longestStreak));

    int minutes = s.options.goalMinutes;
    float done = minutes > 0 ? std::min(1.0f, static_cast<float>(n.todaySeconds / (minutes * 60))) : 0;
    dl->AddCircle(ImVec2(goal.cx(), y + 54), 33, col(overlay), 0, 8);
    if (done > 0) {
        dl->PathArcTo(ImVec2(goal.cx(), y + 54), 33, -1.5708f, -1.5708f + 6.28318f * done, 64);
        dl->PathStroke(col(done >= 1 ? pink : crimson), 8);
    }
    if (done >= 1) icon::check(dl, goal.cx(), y + 54, 28, col(paint::text));
    else centred(dl, f.bold, 17, goal.cx(), y + 45, col(paint::text), minutes > 0 ? std::to_string(static_cast<int>(done * 100)) + "%" : "-");
    centred(dl, f.bold, 20, goal.cx(), y + 100, col(paint::text), std::to_string(static_cast<int>(n.todaySeconds / 60)) + (minutes > 0 ? " / " + std::to_string(minutes) : "") + " min");
    centred(dl, f.regular, 13, goal.cx(), y + 128, col(subtle), "today");
    if (tap(streak)) celebrations.showStreak(std::max(2, n.streak));
    if (tap(goal)) celebrations.showGoal(std::max(1, minutes));
    y += h + 14;

    note("Daily goal");
    y -= 4;
    static const int goals[] = { 0, 15, 30, 60, 90, 120 };
    int chosen = -1;
    for (int i = 0; i < 6; i++) if (goals[i] == minutes) chosen = i;
    int hit = chips({ "None", "15 min", "30 min", "1 hour", "1.5 hours", "2 hours" }, chosen);
    if (hit >= 0) { s.options.goalMinutes = goals[hit]; s.optionsChanged(); }

    heading("Calendar");
    heatmap();

    int earned = 0;
    for (const Award& a : allAwards()) if (awardValue(a, n, s.collection) >= a.goal) earned++;
    heading("Awards  " + std::to_string(earned) + "/" + std::to_string(allAwards().size()));
    note("Tap anything here to see its animation, also the ones you don't have yet.");
    const int columns = 3;
    float cell = w / columns, cellH = 138;
    int index = 0;
    for (int pass = 0; pass < 2; pass++) { // the earned ones first
        for (const Award& a : allAwards()) {
            double value = awardValue(a, n, s.collection);
            bool got = value >= a.goal;
            if (got != (pass == 0)) continue;
            Rect r{ x + (index % columns) * cell, y + (index / columns) * cellH, cell, cellH };
            index++;
            if (!onScreen(r.y, r.h)) continue;
            bool over = held(r);
            if (over) fill(dl, Rect{ r.x + 3, r.y, r.w - 6, r.h - 4 }, col(surface), 14);
            drawBadge(dl, f, r.cx(), r.y + 44, over ? 70.0f : 66.0f, a, got || over ? t + index * 0.37f : 0, !got);
            centred(dl, f.semi, 13, r.cx(), r.y + 84, col(got ? paint::text : muted), fit(f.semi, 13, a.name, cell - 8));
            if (got) centred(dl, f.regular, 11, r.cx(), r.y + 104, col(subtle), fit(f.regular, 11, a.about, cell - 8));
            else {
                Rect bar{ r.x + 18, r.y + 108, r.w - 36, 5 };
                fill(dl, bar, col(overlay), 2.5f);
                fill(dl, Rect{ bar.x, bar.y, bar.w * static_cast<float>(std::min(1.0, value / a.goal)), bar.h }, col(crimson), 2.5f);
                centred(dl, f.regular, 11, r.cx(), r.y + 117, col(muted), std::to_string(static_cast<int>(value)) + " / " + std::to_string(static_cast<int>(a.goal)));
            }
            if (tap(r)) celebrations.showAward(a);
        }
    }
    y += ((index + columns - 1) / columns) * cellH;
}

// One square per day, a column per week, like GitHub's.
void Panels::heatmap() {
    const StatsSummary& n = env->session.numbers();
    const float cell = 14, space = 3, labels = 30;
    int weeks = static_cast<int>((w - labels) / (cell + space));
    // days since 1970; day 0 was a Thursday, so +3 makes Monday the first day
    long long today = statsDayNumber(statsDay(0));
    int weekday = static_cast<int>((today + 3) % 7);
    int firstDaysAgo = weekday + (weeks - 1 + heatWeeksBack) * 7;
    static const char* months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    double most = std::max(3600.0, n.topDaySeconds);
    float gridTop = y + 20;
    int lastMonth = -1;
    float lastLabel = -100;
    for (int week = 0; week < weeks; week++) {
        for (int d = 0; d < 7; d++) {
            int ago = firstDaysAgo - week * 7 - d;
            if (ago < 0) continue;
            std::string day = statsDay(ago);
            Rect r{ x + labels + week * (cell + space), gridTop + d * (cell + space), cell, cell };
            int month = std::atoi(day.c_str() + 5) - 1;
            if (d == 0 && month != lastMonth && r.x - lastLabel > 30) {
                write(dl, f.regular, 11, r.x, y + 2, col(muted), months[std::clamp(month, 0, 11)]);
                lastLabel = r.x;
            }
            if (d == 0) lastMonth = month;
            auto it = n.days.find(day);
            double seconds = it == n.days.end() ? 0 : it->second;
            float level = seconds < 30 ? 0 : 0.25f + 0.75f * static_cast<float>(std::sqrt(std::min(1.0, seconds / most)));
            fill(dl, r, col(mix(surface, level > 0.8f ? bright : crimson, level)), 3);
            if (day == heatDay) dl->AddRect(r.min(), r.max(), col(paint::text), 3, 1.5f);
            if (tap(Rect{ r.x - 1, r.y - 1, cell + 3, cell + 3 })) heatDay = day;
        }
    }
    for (int d : { 0, 2, 4 }) {
        static const char* names[] = { "Mon", "", "Wed", "", "Fri" };
        write(dl, f.regular, 11, x, gridTop + d * (cell + space) + 1, col(muted), names[d]);
    }
    y = gridTop + 7 * (cell + space) + 8;
    auto it = n.days.find(heatDay);
    if (!heatDay.empty()) note(day(heatDay) + ": " + (it == n.days.end() ? "no music" : duration(it->second)));
    else note("Tap a day to see how long you listened.", muted);
    int hit = buttons({ "Earlier", "Later" });
    if (hit == 0) heatWeeksBack += weeks / 2;
    if (hit == 1) heatWeeksBack = std::max(0, heatWeeksBack - weeks / 2);
}

// ------------------------------------------------------------------ Wrapped
void Panels::pageWrapped() {
    double now = ImGui::GetTime();
    if (now - yearRead > 10 || yearNumbers.year != wrappedYear || wrappedYear == 0) {
        std::vector<int> years = env->stats.years();
        if (years.empty()) { note("Nothing to show yet. Play some music first!"); return; }
        if (std::find(years.begin(), years.end(), wrappedYear) == years.end()) wrappedYear = years.front();
        yearNumbers = env->stats.year(wrappedYear);
        yearRead = now;
    }
    std::vector<int> years;
    for (const auto& [day, seconds] : env->session.numbers().days) {
        int year = std::atoi(day.substr(0, 4).c_str());
        if (years.empty() || years.back() != year) years.push_back(year);
    }
    if (years.size() > 1) {
        std::vector<std::string> names;
        int chosen = -1;
        for (std::size_t i = 0; i < years.size(); i++) { names.push_back(std::to_string(years[i])); if (years[i] == wrappedYear) chosen = static_cast<int>(i); }
        int hit = chips(names, chosen);
        if (hit >= 0) { wrappedYear = years[hit]; wrappedCard = 0; wrappedSince = now; }
    }

    std::vector<SDL_Texture*> covers;
    for (const StatsSummary::Entry& e : yearNumbers.topSongs) {
        std::size_t index = env->library.find(e.file);
        SDL_Texture* texture = nullptr;
        if (index < env->library.size()) {
            const std::filesystem::path& file = env->library.song(index).file;
            env->covers.request(file);
            texture = env->covers.get(file);
            if (covers.empty()) { // the first one is drawn big
                env->bigCovers.request(file);
                if (SDL_Texture* big = env->bigCovers.get(file)) texture = big;
            }
        }
        covers.push_back(texture);
    }

    // like stories: lines on top, tap the right or left side
    for (int i = 0; i < cards::wrappedCount; i++) {
        float each = (w - 5 * (cards::wrappedCount - 1)) / cards::wrappedCount;
        fill(dl, Rect{ x + i * (each + 5), y, each, 4 }, col(i <= wrappedCard ? crimson : overlay), 2);
    }
    y += 14;
    float room = std::max(380.0f, clip.h - (y - clip.y + stack.back().scroll) - 84);
    float cw = std::min(w, room * 9 / 16);
    Rect card{ x + (w - cw) / 2, y, cw, cw * 16 / 9 };
    cards::wrapped(dl, f, card, yearNumbers, wrappedCard, static_cast<float>(now - wrappedSince), covers);
    if (tap(card)) {
        int step = touch.startX < card.x + card.w * 0.3f ? -1 : 1;
        wrappedCard = std::clamp(wrappedCard + step, 0, cards::wrappedCount - 1);
        wrappedSince = now;
    }
    y += card.h + 14;
    int hit = buttons({ "Back", "Share this card", "Next" });
    if (hit == 0 || hit == 2) {
        wrappedCard = std::clamp(wrappedCard + hit - 1, 0, cards::wrappedCount - 1);
        wrappedSince = now;
    }
    if (hit == 1) {
        Fonts fonts = f;
        YearSummary numbers = yearNumbers;
        int which = wrappedCard;
        pictures.start(1080, 1920, "crimmusic " + std::to_string(wrappedYear) + ".png", [=](ImDrawList* list, const Rect& r) {
            cards::wrapped(list, fonts, r, numbers, which, 1000.0f, covers);
        });
    }
}

// ------------------------------------------------------------------ looks
void Panels::lookTiles(const std::vector<Look>& looks) {
    Look& chosen = env->session.options.look;
    const int columns = w > 520 ? 3 : 2;
    const float space = 12, tile = (w - space * (columns - 1)) / columns, h = 84, step = h + 34;
    for (std::size_t i = 0; i < looks.size(); i++) {
        const Look& look = looks[i];
        Rect r{ x + static_cast<int>(i % columns) * (tile + space), y + static_cast<int>(i / columns) * step, tile, h };
        if (!onScreen(r.y - 8, step + 8)) continue;
        bool on = look == chosen;
        theme::preview(dl, r, look);
        Rect whole{ r.x, r.y, r.w, step - 6 };
        if (on || held(whole)) dl->AddRect(ImVec2(r.x - 3, r.y - 3), ImVec2(r.x + r.w + 3, r.y + r.h + 3), col(on ? crimson : muted), 12 * look.corners + 3, 2.5f);
        centred(dl, f.semi, 13, r.cx(), r.y + h + 6, col(on ? pink : subtle), fit(f.semi, 13, look.name, tile - 8));
        if (tap(whole)) {
            chosen = look;
            env->session.optionsChanged();
        }
    }
    y += (looks.size() + columns - 1) / columns * step + 4;
}

void Panels::pageLooks() {
    AppOptions& o = env->session.options;
    if (row(icon::sliders, "Adjust this look", "Colours, glow, background, visualizer, covers", ">")) push(Page::Adjust);
    if (row(icon::sparkle, "Surprise me", "Makes up a new look every time")) {
        o.look = theme::surprise();
        env->session.optionsChanged();
    }
    if (!o.myLooks.empty()) {
        heading("Mine");
        lookTiles(o.myLooks);
    }
    for (const LookGroup& group : theme::presets()) {
        heading(group.name);
        lookTiles(group.looks);
    }
}

bool Panels::colourPicker(const char* id, const std::string& label, unsigned int& colour, const std::vector<unsigned int>& choices) {
    unsigned int before = colour;
    const float cell = w / choices.size(), r = std::min(14.0f, cell * 0.40f);
    float hue = theme::hueOf(colour), old = hue;
    slider(id, label, hue, 0, 359, 0, [](float v) { return std::to_string(static_cast<int>(v + 0.5f)); });
    if (hue != old) colour = theme::withHue(colour, hue);
    y -= 6;
    for (std::size_t i = 0; i < choices.size(); i++) {
        Rect hit{ x + i * cell, y, cell, 36 };
        if (colour == choices[i]) dl->AddCircle(ImVec2(hit.cx(), hit.cy()), r + 3.5f, col(paint::text), 0, 2.0f);
        dl->AddCircleFilled(ImVec2(hit.cx(), hit.cy()), held(hit) ? r * 1.12f : r, col(choices[i]));
        if (tap(hit)) colour = choices[i];
    }
    y += 50;
    return colour != before;
}

void Panels::pageAdjust() {
    AppOptions& o = env->session.options;
    Look& l = o.look;
    const Look before = l;
    bool changed = false;
    auto percent = [](float v) { return std::to_string(static_cast<int>(v * 100 + 0.5f)) + "%"; };

    heading("Colours");
    if (l.fromCover) note("The colours come from the album cover now. These are for songs without one.");
    colourPicker("accent", "Main colour", l.accent, { 0xe01040, 0xe05a14, 0xc47f10, 0x2f9a57, 0x0f9d80, 0x2592b8, 0x3b6ef0, 0x8a63e0, 0xd11fd6, 0xf0249a, 0x7d828c });
    colourPicker("second", "Second colour", l.second, { 0xff6b9a, 0xffa585, 0xffd873, 0x9fe0a8, 0x5ff0d8, 0x5ce1ff, 0x8fb4ff, 0xcdb4ff, 0xe08bff, 0xff9be0, 0xffffff });
    colourPicker("tone", "Background colour", l.tone, { 0xe01040, 0xe05a14, 0xc47f10, 0x2f9a57, 0x0f9d80, 0x2592b8, 0x3b6ef0, 0x8a63e0, 0xd11fd6, 0xf0249a, 0x808080 });
    int hit = chips({ "Dark", "Pure black", "Tinted" }, static_cast<int>(l.shade));
    if (hit >= 0) l.shade = static_cast<Shade>(hit);
    toggleRow("Colours of the cover", "Every song gives the app its own colours.", l.fromCover);
    toggleRow("Rainbow", "The colours slowly go round.", l.rainbow);

    heading("Glow");
    slider("glow", "How much", l.glow, 0, 1, 0, percent);
    toggleRow("Move with the bass", "The glow and the background light up on every beat.", l.beat);

    heading("Background");
    hit = chips({ "Plain", "Soft light", "Aurora", "Lights", "Stars", "Embers", "Sunset", "Rain", "Old screen" }, static_cast<int>(l.backdrop));
    if (hit >= 0) l.backdrop = static_cast<Backdrop>(hit);
    if (l.backdrop != Backdrop::Plain) toggleRow("Moving", "Off: the background stands still.", l.moving);

    heading("Shapes");
    slider("corners", "Round corners", l.corners, 0, 2, 1, percent);
    toggleRow("Record", "The big cover is a turning record.", l.record);

    if (!l.sameStyle(before)) {
        // It isn't the ready-made one anymore (your own looks keep their name until you save).
        if (l.name == before.name) l.name = "Changed";
        changed = true;
    }

    heading("Visualizer");
    note("Moves with the music on the now playing screen.");
    hit = chips({ "Off", "Bars", "Wave", "Around the cover" }, static_cast<int>(o.visualizer));
    if (hit >= 0) { o.visualizer = static_cast<Visualizer>(hit); changed = true; }
    heading("Seek bar");
    changed |= toggleRow("Waveform", "Shows the loud and quiet parts of the song. Off: a plain line.", o.waveform);
    heading("Library");
    hit = chips({ "Covers", "List" }, o.grid ? 0 : 1);
    if (hit >= 0) { o.grid = hit == 0; changed = true; }
    if (o.grid) changed |= slider("coversize", "Size of the covers", o.coverSize, 0.6f, 1.8f, 1, percent);

    heading("Keep this look");
    auto mine = std::find_if(o.myLooks.begin(), o.myLooks.end(), [&](const Look& m) { return m == l; });
    if (mine != o.myLooks.end()) {
        note("Saved as \"" + l.name + "\".");
        if (button(sureDelete ? "Tap again to delete it" : "Delete it")) {
            if (sureDelete) {
                o.myLooks.erase(mine);
                changed = true;
            }
            sureDelete = !sureDelete;
        }
    }
    else {
        note("Give it a name and it gets its own place at the top of Looks. The same name as before replaces the old one.");
        bool save = field("##lookname", "Name", lookName, sizeof(lookName));
        save |= button("Save", true, lookName[0] != '\0');
        if (save && lookName[0] != '\0') {
            l.name = lookName;
            auto old = std::find_if(o.myLooks.begin(), o.myLooks.end(), [&](const Look& m) { return m.name == l.name; });
            if (old != o.myLooks.end()) *old = l;
            else o.myLooks.push_back(l);
            lookName[0] = '\0';
            sureDelete = false;
            changed = true;
            toast("Saved " + l.name);
        }
    }
    if (changed) env->session.optionsChanged();
}

// ------------------------------------------------------------------ ListenBrainz
void Panels::pageScrobble() {
    Scrobbler& scrobbler = env->session.scrobbler;
    ScrobbleStatus status = scrobbler.status();
    note("Sends the songs you play to your profile on listenbrainz.org, a free and open place for your listening history. Profiles there are public.");
    if (!scrobbler.hasToken()) {
        note("1. Make an account on listenbrainz.org\n2. Open Settings there and copy your user token\n3. Paste it here:");
        bool enter = field("##token", "User token", tokenText, sizeof(tokenText), true);
#ifdef SDL_PLATFORM_IOS
        int hit = buttons({ "Paste", "Connect" });
        if (hit == 0) {
            if (char* text = SDL_GetClipboardText()) {
                std::snprintf(tokenText, sizeof(tokenText), "%s", text);
                SDL_free(text);
            }
        }
        enter |= hit == 1;
#else
        enter |= button("Connect", true, tokenText[0] != '\0');
#endif
        if (enter && tokenText[0] != '\0') {
            scrobbler.setToken(tokenText);
            tokenText[0] = '\0';
        }
        return;
    }
    heading(status.checking ? "Checking..." : status.connected ? "Connected" : "Not connected");
    if (!status.user.empty()) note("As " + status.user);
    if (!status.message.empty()) note(status.message, bright);
    note(plural(static_cast<std::size_t>(status.sent), "song", "songs") + " sent since the app started" + (status.waiting > 0 ? ", " + std::to_string(status.waiting) + " waiting for internet" : "") + ".");
    note("A song counts after half of it, or 4 minutes. Previews from For you don't count, and songs without an artist are skipped.", muted);
    if (button("Disconnect")) scrobbler.setToken("");
}

// ------------------------------------------------------------------ backup
void Panels::pageBackup() {
    note("One file with your playlists, presets, stats, awards and settings. The songs themselves and your ListenBrainz token are not in it.");
    if (button("Make a backup", true)) {
        std::filesystem::path file = env->session.makeBackup(env->stats);
        toast(file.empty() ? "Could not make the backup" : host::shareFile(env->window, file));
    }
    heading("Put a backup back");
    note("Adds what's in the backup to what you have now. Newer stats are never replaced by older ones.");
    if (button("Choose a backup file")) host::pickFile(env->window, host::Pick::Backup);
}

// ------------------------------------------------------------------ the order of the library
void Panels::pageSort() {
    AppOptions& o = env->session.options;
    static const char* names[] = { "File name", "Title", "Artist", "Album", "Date added", "Most played" };
    bool changed = false;
    for (int i = 0; i < 6; i++) {
        bool on = static_cast<int>(o.sort) == i;
        if (row(on ? icon::check : icon::dotSmall, names[i], "", "", on ? bright : paint::text)) {
            o.sort = static_cast<SortMode>(i);
            o.sortReversed = false;
            changed = true;
        }
    }
    gap(10);
    changed |= toggleRow("The other way around", "", o.sortReversed);
    if (changed) env->session.optionsChanged();
}
