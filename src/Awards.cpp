#include "Awards.hpp"
#include "Icons.hpp"
#include "Session.hpp"
#include <cmath>

using namespace paint;

const std::vector<Award>& allAwards() {
    using S = StatsSummary;
    using C = Collection;
    static const std::vector<Award> awards = {
        { "hours10", "Warming up", "Listen for 10 hours", Badge::Clock, 0, [](const S& s, const C&) { return s.seconds / 3600; }, 10 },
        { "hours50", "Regular", "Listen for 50 hours", Badge::Clock, 1, [](const S& s, const C&) { return s.seconds / 3600; }, 50 },
        { "hours100", "Hundred hours", "Listen for 100 hours", Badge::Clock, 2, [](const S& s, const C&) { return s.seconds / 3600; }, 100 },
        { "hours500", "Part of the furniture", "Listen for 500 hours", Badge::Headphones, 2, [](const S& s, const C&) { return s.seconds / 3600; }, 500 },
        { "streak3", "On a roll", "Listen 3 days in a row", Badge::Flame, 0, [](const S& s, const C&) { return double(s.longestStreak); }, 3 },
        { "streak7", "Full week", "Listen 7 days in a row", Badge::Flame, 1, [](const S& s, const C&) { return double(s.longestStreak); }, 7 },
        { "streak30", "Full month", "Listen 30 days in a row", Badge::Flame, 2, [](const S& s, const C&) { return double(s.longestStreak); }, 30 },
        { "streak100", "Unstoppable", "Listen 100 days in a row", Badge::Flame, 2, [](const S& s, const C&) { return double(s.longestStreak); }, 100 },
        { "plays100", "Hundred songs", "Play 100 songs", Badge::Note, 0, [](const S& s, const C&) { return double(s.plays); }, 100 },
        { "plays1000", "Thousand songs", "Play 1000 songs", Badge::Note, 1, [](const S& s, const C&) { return double(s.plays); }, 1000 },
        { "plays5000", "Jukebox", "Play 5000 songs", Badge::Note, 2, [](const S& s, const C&) { return double(s.plays); }, 5000 },
        { "songs100", "Explorer", "Listen to 100 different songs", Badge::Disc, 0, [](const S& s, const C&) { return double(s.songsHeard); }, 100 },
        { "songs500", "Digger", "Listen to 500 different songs", Badge::Disc, 2, [](const S& s, const C&) { return double(s.songsHeard); }, 500 },
        { "artists25", "Open ears", "Listen to 25 artists", Badge::Person, 0, [](const S& s, const C&) { return double(s.artistsHeard); }, 25 },
        { "artists100", "Whole festival", "Listen to 100 artists", Badge::Person, 2, [](const S& s, const C&) { return double(s.artistsHeard); }, 100 },
        { "full250", "No skipping", "Play 250 songs to the end", Badge::Check, 1, [](const S& s, const C&) { return double(s.fullPlays); }, 250 },
        { "repeat50", "On repeat", "Play one song 50 times", Badge::Loop, 1, [](const S& s, const C&) { return s.allSongs.empty() ? 0.0 : double(s.allSongs.front().plays); }, 50 },
        { "night", "Night owl", "Listen 10 hours between midnight and 5", Badge::Moon, 1, [](const S& s, const C&) { double t = 0; for (int h = 0; h < 5; h++) t += s.hours[h]; return t / 3600; }, 10 },
        { "morning", "Early bird", "Listen 10 hours between 5 and 9", Badge::Sun, 1, [](const S& s, const C&) { double t = 0; for (int h = 5; h < 9; h++) t += s.hours[h]; return t / 3600; }, 10 },
        { "marathon", "Marathon", "Listen 4 hours in one session", Badge::Headphones, 1, [](const S& s, const C&) { return s.longestSession / 3600; }, 4 },
        { "bigday", "Big day", "Listen 8 hours in one day", Badge::Bars, 2, [](const S& s, const C&) { return s.topDaySeconds / 3600; }, 8 },
        { "weekend", "Weekender", "Listen 25 hours on weekends", Badge::Calendar, 1, [](const S& s, const C&) { return (s.weekdays[5] + s.weekdays[6]) / 3600; }, 25 },
        { "curator", "Curator", "Make 3 playlists of your own", Badge::List, 0, [](const S&, const C& c) { return double(c.playlists().size()) - 1; }, 3 },
        { "devices", "Everywhere", "Sync two devices", Badge::Devices, 0, [](const S& s, const C&) { return double(s.devices.size()); }, 2 },
    };
    return awards;
}

double awardValue(const Award& award, const StatsSummary& stats, const Collection& collection) {
    return std::max(0.0, award.value(stats, collection));
}

unsigned int tierColour(int tier) { return tier == 0 ? 0xd98a5f : tier == 1 ? 0xcfd3dc : gold; }

// ------------------------------------------------------------------ badges
static void drawSymbol(ImDrawList* dl, Badge badge, float cx, float cy, float size, ImU32 c, ImU32 second, float t) {
    icon::Grid g{ cx, cy, size / 24.0f };
    float s = size / 24.0f;
    float w = std::max(1.5f, 2.0f * s);
    auto line = [&](std::initializer_list<ImVec2> points) {
        for (ImVec2 p : points) dl->PathLineTo(p);
        dl->PathStroke(c, w);
    };
    switch (badge) {
        case Badge::Clock: {            // the hands go round
            dl->AddCircle(ImVec2(cx, cy), 9 * s, c, 0, w);
            float a = t * 3.0f, b = t * 0.4f;
            dl->AddLine(ImVec2(cx, cy), ImVec2(cx + std::sin(a) * 6.5f * s, cy - std::cos(a) * 6.5f * s), c, w);
            dl->AddLine(ImVec2(cx, cy), ImVec2(cx + std::sin(b + 2) * 4.2f * s, cy - std::cos(b + 2) * 4.2f * s), second, w);
            break;
        }
        case Badge::Flame:              // flickers
            icon::flame(dl, cx, cy, size, c, second, t);
            break;
        case Badge::Note:               // hops
            icon::note(dl, cx, cy - std::fabs(std::sin(t * 4.0f)) * 3 * s, size * 0.95f, c);
            break;
        case Badge::Disc: {             // spins
            dl->AddCircle(ImVec2(cx, cy), 9.5f * s, c, 0, w);
            dl->AddCircleFilled(ImVec2(cx, cy), 2.8f * s, second);
            for (float a : { 0.0f, 3.14159f }) {
                dl->PathArcTo(ImVec2(cx, cy), 6.3f * s, a + t * 2.5f, a + t * 2.5f + 1.1f);
                dl->PathStroke(c, w * 0.8f);
            }
            break;
        }
        case Badge::Person:             // nods to the music
            icon::person(dl, cx - 4.5f * s, cy + std::sin(t * 5) * s, size * 0.7f, second);
            icon::person(dl, cx + 3.5f * s, cy + std::sin(t * 5 + 1.5f) * s, size * 0.85f, c);
            break;
        case Badge::Check: {            // draws itself
            float k = std::clamp(std::fmod(t, 2.4f) / 0.5f, 0.0f, 1.0f);
            dl->AddCircle(ImVec2(cx, cy), 9.5f * s, second, 0, w);
            ImVec2 a = g(7, 12.5f), b = g(10.5f, 16), e = g(17, 8.5f);
            if (k < 0.4f) { float q = k / 0.4f; line({ a, ImVec2(a.x + (b.x - a.x) * q, a.y + (b.y - a.y) * q) }); }
            else { float q = (k - 0.4f) / 0.6f; line({ a, b, ImVec2(b.x + (e.x - b.x) * q, b.y + (e.y - b.y) * q) }); }
            break;
        }
        case Badge::Loop:               // keeps going round
            for (float a : { 0.0f, 3.14159f }) {
                float from = a + t * 2.2f, to = from + 2.3f;
                dl->PathArcTo(ImVec2(cx, cy), 8 * s, from, to);
                dl->PathStroke(c, w);
                ImVec2 tip(cx + std::cos(to) * 8 * s, cy + std::sin(to) * 8 * s);
                ImVec2 along(-std::sin(to), std::cos(to)), across(std::cos(to), std::sin(to));
                dl->AddTriangleFilled(ImVec2(tip.x + along.x * 4.5f * s, tip.y + along.y * 4.5f * s), ImVec2(tip.x + across.x * 3.2f * s, tip.y + across.y * 3.2f * s),
                                      ImVec2(tip.x - across.x * 3.2f * s, tip.y - across.y * 3.2f * s), second);
            }
            break;
        case Badge::Moon:               // stars twinkle around it
            icon::moon(dl, cx - s, cy + s, size * 0.9f, c);
            for (int i = 0; i < 3; i++) {
                const float px[3] = { 17, 20.5f, 15 }, py[3] = { 5, 11, 11 };
                float r = (0.7f + 0.7f * (0.5f + 0.5f * std::sin(t * 4 + i * 2.1f))) * s * 1.4f;
                ImVec2 p = g(px[i], py[i]);
                dl->AddLine(ImVec2(p.x - r, p.y), ImVec2(p.x + r, p.y), second, 1.2f * s);
                dl->AddLine(ImVec2(p.x, p.y - r), ImVec2(p.x, p.y + r), second, 1.2f * s);
            }
            break;
        case Badge::Sun:                // the rays turn
            dl->AddCircleFilled(ImVec2(cx, cy), 4.6f * s, c);
            for (int i = 0; i < 8; i++) {
                float a = i * 0.7854f + t * 0.7f;
                float r = 9.5f + std::sin(t * 4 + i * 3.14159f) * 0.8f;
                dl->AddLine(ImVec2(cx + std::cos(a) * 6.8f * s, cy + std::sin(a) * 6.8f * s), ImVec2(cx + std::cos(a) * r * s, cy + std::sin(a) * r * s), second, w);
            }
            break;
        case Badge::Headphones: {       // thump with the beat
            float beat = std::exp(-std::fmod(t, 0.6f) * 7) * 1.1f;
            dl->PathArcTo(g(12, 13), 8.5f * s, 3.14159f, 6.28318f);
            dl->PathStroke(c, w);
            dl->AddRectFilled(g(2.5f - beat, 12.5f), g(7 , 20.5f), c, 2 * s);
            dl->AddRectFilled(g(17, 12.5f), g(21.5f + beat, 20.5f), c, 2 * s);
            break;
        }
        case Badge::Bars:               // an equalizer
            for (int i = 0; i < 4; i++) {
                float h = 5 + 12 * (0.5f + 0.5f * std::sin(t * (4 + i * 1.3f) + i * 1.9f));
                dl->AddRectFilled(g(3.5f + i * 4.6f, 20 - h), g(6.7f + i * 4.6f, 20), i % 2 ? second : c, 1 * s);
            }
            break;
        case Badge::List:               // lines slide in one after the other
            for (int i = 0; i < 3; i++) {
                float k = easeOut((std::fmod(t, 2.6f) - i * 0.18f) / 0.45f);
                float y = 6.0f + i * 6;
                if (k <= 0) continue;
                dl->AddCircleFilled(g(4.5f, y), 1.6f * s * k, second);
                dl->AddLine(g(8.5f, y), g(8.5f + 12 * k, y), c, w);
            }
            break;
        case Badge::Devices: {          // something travels between them
            dl->AddRect(g(2, 5), g(13.5f, 14.5f), c, 1.5f * s, w);
            dl->AddLine(g(5, 18), g(10.5f, 18), c, w);
            dl->AddRect(g(16, 9), g(22, 20), c, 1.5f * s, w);
            float k = 0.5f + 0.5f * std::sin(t * 2.5f);
            dl->AddCircleFilled(g(7.7f + 11.3f * k, 9.7f + 4.8f * k - std::sin(k * 3.14159f) * 5), 1.7f * s, second);
            break;
        }
        case Badge::Calendar: {         // the last two days jump
            dl->AddRect(g(3, 5), g(21, 20.5f), c, 2 * s, w);
            dl->AddLine(g(3, 9.5f), g(21, 9.5f), c, w);
            for (int i = 0; i < 4; i++) {
                float jump = i >= 2 ? std::max(0.0f, std::sin(t * 5 - i)) * 1.6f : 0;
                dl->AddCircleFilled(g(6.2f + i * 3.9f, 15 - jump), 1.5f * s, i >= 2 ? second : c);
            }
            break;
        }
    }
}

void drawBadge(ImDrawList* dl, const Fonts&, float cx, float cy, float size, const Award& award, float time, bool locked, float alpha) {
    unsigned int tier = tierColour(award.tier);
    float r = size / 2;
    if (locked) {
        dl->AddCircleFilled(ImVec2(cx, cy), r, col(surface, alpha));
        dl->AddCircle(ImVec2(cx, cy), r - 1, col(overlay, alpha), 0, 2);
        drawSymbol(dl, award.badge, cx, cy, size * 0.52f, col(muted, alpha), col(muted, alpha * 0.7f), time);
        return;
    }
    dl->AddCircleFilled(ImVec2(cx, cy), r, col(mix(base, tier, 0.35f), alpha));
    dl->AddCircleFilled(ImVec2(cx, cy), r * 0.84f, col(mix(base, crimson, 0.42f), alpha));
    dl->AddCircle(ImVec2(cx, cy), r - 1, col(tier, alpha), 0, std::max(2.0f, size * 0.035f));
    drawSymbol(dl, award.badge, cx, cy, size * 0.54f, col(tier, alpha), col(text, alpha), time);
    // now and then a shine runs around the edge
    float shine = std::fmod(time, 3.5f) / 0.9f;
    if (time > 0 && shine < 1) {
        float a = -2.6f + shine * 6.28f;
        dl->PathArcTo(ImVec2(cx, cy), r - 1, a, a + 0.7f);
        dl->PathStroke(col(0xffffff, alpha * std::sin(shine * 3.14159f) * 0.9f), std::max(2.0f, size * 0.04f));
    }
}

// ------------------------------------------------------------------ animations
void Celebrations::showAward(const Award& award) {
    if (waiting.empty()) time = 0;
    waiting.push_back(Show{ Show::Kind::Award, &award, 0 });
}

void Celebrations::showGoal(int minutes) {
    if (waiting.empty()) time = 0;
    waiting.push_back(Show{ Show::Kind::Goal, nullptr, minutes });
}

void Celebrations::showStreak(int days) {
    if (waiting.empty()) time = 0;
    waiting.push_back(Show{ Show::Kind::Streak, nullptr, days });
}

std::string Celebrations::takeMessage() {
    std::string m;
    m.swap(message);
    return m;
}

void Celebrations::check(Session& session) {
    if (ImGui::GetTime() - lastChecked < 2.0) return;
    lastChecked = ImGui::GetTime();
    const StatsSummary& s = session.numbers();
    if (s.seconds < 1) return;
    std::string today = statsDay(0);

    int already = 0;
    for (const Award& award : allAwards()) {
        if (session.seenAwards.count(award.id) != 0 || awardValue(award, s, session.collection) < award.goal) continue;
        session.seenAwards.insert(award.id);
        session.optionsChanged();
        // The first time, don't play ten animations for things you did long ago.
        if (session.awardsStarted) showAward(award);
        else already++;
    }
    if (!session.awardsStarted) {
        session.awardsStarted = true;
        session.optionsChanged();
        streakDay = today;
        if (s.todaySeconds >= session.options.goalMinutes * 60) session.goalSeenDay = today;
        if (already > 0) message = "You already earned " + std::to_string(already) + (already == 1 ? " award" : " awards") + ", see Awards in the menu";
        return;
    }
    if (session.options.goalMinutes > 0 && session.goalSeenDay != today && s.todaySeconds >= session.options.goalMinutes * 60) {
        session.goalSeenDay = today;
        session.optionsChanged();
        showGoal(session.options.goalMinutes);
    }
    // The streak got a day longer while the app was open.
    if (streakDay.empty()) streakDay = s.todaySeconds >= 60 ? today : "-";
    if (streakDay != today && s.todaySeconds >= 60) {
        streakDay = today;
        if (s.streak >= 2) showStreak(s.streak);
    }
}

void Celebrations::draw(const Rect& screen, float topInset, const Fonts& fonts) {
    if (waiting.empty()) return;
    time += std::min(ImGui::GetIO().DeltaTime, 0.05f);
    const Show show = waiting.front();
    const float length = show.kind == Show::Kind::Award ? 4.2f : 3.2f;
    float fade = std::min(1.0f, (length - time) / 0.35f);
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    if (show.kind == Show::Kind::Award) drawAward(dl, screen, fonts, *show.award, fade);
    else drawBanner(dl, screen, topInset, fonts, show, fade);
    // a tap anywhere lets an award go away early
    bool tapped = time > 0.6f && ImGui::IsMouseClicked(0) && show.kind == Show::Kind::Award;
    if (tapped) time = std::max(time, length - 0.35f);
    if (time >= length) {
        waiting.pop_front();
        time = 0;
    }
}

void Celebrations::drawAward(ImDrawList* dl, const Rect& screen, const Fonts& fonts, const Award& award, float fade) {
    float t = time;
    float in = easeOut(t / 0.3f) * fade;
    float cx = screen.cx(), cy = screen.cy() - 40;
    unsigned int tier = tierColour(award.tier);
    fill(dl, screen, col(0x050203, 0.86f * in));

    // rays turn slowly behind the badge
    for (int i = 0; i < 12; i++) {
        float a = i * 0.5236f + t * 0.35f;
        float r = 190 * easeOut((t - 0.15f) / 0.6f);
        dl->AddTriangleFilled(ImVec2(cx, cy), ImVec2(cx + std::cos(a - 0.1f) * r, cy + std::sin(a - 0.1f) * r),
                              ImVec2(cx + std::cos(a + 0.1f) * r, cy + std::sin(a + 0.1f) * r), col(tier, 0.10f * in));
    }
    // a ring flies out
    float ring = (t - 0.25f) / 0.7f;
    if (ring > 0 && ring < 1) dl->AddCircle(ImVec2(cx, cy), 60 + 120 * easeOut(ring), col(tier, (1 - ring) * 0.8f * fade), 0, 4 * (1 - ring) + 1);
    // confetti
    for (int i = 0; i < 46; i++) {
        float seed = i * 12.9898f;
        auto random = [&](float k) { float v = std::sin(seed * k) * 43758.5453f; return v - std::floor(v); };
        float age = t - 0.25f - random(1.3f) * 0.12f;
        if (age < 0) continue;
        float angle = random(2.1f) * 6.28318f, speed = 120 + random(3.7f) * 260;
        float drag = (1 - std::exp(-age * 2.2f)) / 2.2f;
        float x = cx + std::cos(angle) * speed * drag;
        float y = cy + std::sin(angle) * speed * drag - 60 * drag + 70 * age * age * 0.6f;
        float spin = age * (4 + random(4.9f) * 8), size = 3 + random(5.3f) * 4;
        const unsigned int colours[4] = { tier, crimson, pink, text };
        ImVec2 u(std::cos(spin) * size, std::sin(spin) * size), v(-std::sin(spin) * size * 0.5f, std::cos(spin) * size * 0.5f);
        dl->AddQuadFilled(ImVec2(x - u.x - v.x, y - u.y - v.y), ImVec2(x + u.x - v.x, y + u.y - v.y), ImVec2(x + u.x + v.x, y + u.y + v.y), ImVec2(x - u.x + v.x, y - u.y + v.y),
                          col(colours[i % 4], std::clamp(2.6f - age, 0.0f, 1.0f) * fade));
    }
    float pop = easeBack(t / 0.55f);
    if (pop > 0.02f) drawBadge(dl, fonts, cx, cy, 120 * pop, award, t, false, fade);

    float words = easeOut((t - 0.45f) / 0.4f) * fade;
    float y = cy + 92 + (1 - words) * 16;
    centred(dl, fonts.semi, 13, cx, y, col(tier, words), "AWARD UNLOCKED");
    centred(dl, fonts.bold, 28, cx, y + 20, col(text, words), award.name);
    centred(dl, fonts.regular, 16, cx, y + 58, col(subtle, words), award.about);
}

void Celebrations::drawBanner(ImDrawList* dl, const Rect& screen, float topInset, const Fonts& fonts, const Show& show, float fade) {
    float t = time;
    float in = easeBack(t / 0.5f);
    bool goal = show.kind == Show::Kind::Goal;
    float w = std::min(330.0f, screen.w - 24), h = 76;
    Rect r{ screen.cx() - w / 2, screen.y + topInset + 12 - (1 - in) * 110 - (1 - fade) * 40, w, h };
    for (int i = 1; i <= 6; i++) fill(dl, Rect{ r.x - i * 2.0f, r.y - i * 2.0f + 4, r.w + i * 4, r.h + i * 4 }, col(0x000000, 0.07f * fade), 20 + i * 2.0f);
    fill(dl, r, col(overlay, fade), 20);
    dl->AddRect(r.min(), r.max(), col(goal ? crimson : 0xff8a3d, 0.6f * fade), 20, 1.5f);
    float ix = r.x + 42, iy = r.cy();

    if (goal) {
        // the ring fills up, then the check mark draws itself
        float k = easeOut((t - 0.25f) / 0.9f);
        dl->AddCircle(ImVec2(ix, iy), 22, col(surface, fade), 0, 6);
        if (k > 0) {
            dl->PathArcTo(ImVec2(ix, iy), 22, -1.5708f, -1.5708f + 6.28318f * k, 48);
            dl->PathStroke(col(mix(crimson, pink, k), fade), 6);
        }
        float c = std::clamp((t - 1.05f) / 0.3f, 0.0f, 1.0f);
        if (c > 0) {
            ImVec2 a(ix - 9, iy + 1), b(ix - 2.5f, iy + 7.5f), e(ix + 9.5f, iy - 7);
            dl->PathLineTo(a);
            if (c < 0.4f) dl->PathLineTo(ImVec2(a.x + (b.x - a.x) * c / 0.4f, a.y + (b.y - a.y) * c / 0.4f));
            else { float q = (c - 0.4f) / 0.6f; dl->PathLineTo(b); dl->PathLineTo(ImVec2(b.x + (e.x - b.x) * q, b.y + (e.y - b.y) * q)); }
            dl->PathStroke(col(text, fade), 3.5f);
        }
        for (int i = 0; i < 8; i++) { // sparks when it's full
            float q = (t - 1.1f) / 0.5f, a = i * 0.7854f + 0.3f;
            if (q > 0 && q < 1) dl->AddCircleFilled(ImVec2(ix + std::cos(a) * (26 + 16 * easeOut(q)), iy + std::sin(a) * (26 + 16 * easeOut(q))), 2.5f * (1 - q), col(pink, fade));
        }
        write(dl, fonts.bold, 18, r.x + 80, r.y + 16, col(text, fade), "Daily goal reached");
        write(dl, fonts.regular, 14, r.x + 80, r.y + 42, col(subtle, fade), std::to_string(show.number) + " minutes of music today");
        return;
    }
    float grow = easeBack((t - 0.15f) / 0.5f);
    icon::flame(dl, ix, iy - 2, 46 * std::max(0.0f, grow), col(0xff7a2f, fade), col(gold, fade), t);
    for (int i = 0; i < 5; i++) { // sparks rise from the flame
        float q = std::fmod(t * 0.9f + i * 0.2f, 1.0f);
        dl->AddCircleFilled(ImVec2(ix + std::sin(i * 2.4f + t * 3) * 9, iy + 4 - q * 34), 2.0f * (1 - q), col(gold, (1 - q) * fade * std::min(1.0f, t)));
    }
    // counts up from yesterday
    int shown = t < 0.75f ? std::max(1, show.number - 1) : show.number;
    float bump = t > 0.75f ? std::exp(-(t - 0.75f) * 8) * 4 : 0;
    write(dl, fonts.bold, 18 + bump, r.x + 80, r.y + 15 - bump / 2, col(text, fade), std::to_string(shown) + " days in a row");
    write(dl, fonts.regular, 14, r.x + 80, r.y + 42, col(subtle, fade), "Your streak keeps burning");
}
