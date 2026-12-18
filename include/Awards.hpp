#pragma once
// Streaks, the daily goal and achievements, with their little animations.
// This file is the same in desktop crimmusic and crimmusic-ios.
#include <deque>
#include <string>
#include <vector>
#include "Paint.hpp"
#include "Stats.hpp"

class Collection;
class Session;

enum class Badge { Clock, Flame, Note, Disc, Person, Check, Loop, Moon, Sun, Headphones, Bars, List, Devices, Calendar };

struct Award {
    const char* id;
    const char* name;
    const char* about;
    Badge badge;
    int tier;               // 0 bronze, 1 silver, 2 gold
    double (*value)(const StatsSummary& stats, const Collection& collection);
    double goal;
};

const std::vector<Award>& allAwards();
double awardValue(const Award& award, const StatsSummary& stats, const Collection& collection);
unsigned int tierColour(int tier);

// Draws a badge. time makes it move (each badge has its own little animation);
// a constant time keeps it still. locked: grey.
void drawBadge(ImDrawList* dl, const paint::Fonts& fonts, float cx, float cy, float size, const Award& award, float time, bool locked, float alpha = 1.0f);

// The animations that pop up over everything.
class Celebrations {
    public:
        // Looks whether something new was reached and starts its animation.
        void check(Session& session);

        void showAward(const Award& award);
        void showGoal(int minutes);
        void showStreak(int days);
        // An award covers the whole screen; then nothing under it should react.
        bool covering() const { return !waiting.empty() && waiting.front().kind == Show::Kind::Award; }
        void draw(const paint::Rect& screen, float topInset, const paint::Fonts& fonts);
        std::string takeMessage();

    private:
        struct Show {
            enum class Kind { Award, Goal, Streak } kind;
            const Award* award = nullptr;
            int number = 0;
        };
        void drawAward(ImDrawList* dl, const paint::Rect& screen, const paint::Fonts& fonts, const Award& award, float fade);
        void drawBanner(ImDrawList* dl, const paint::Rect& screen, float topInset, const paint::Fonts& fonts, const Show& show, float fade);

        std::deque<Show> waiting;
        float time = 0;
        std::string message;
        std::string streakDay;
        double lastChecked = -10;
};
