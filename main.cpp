#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <random>
#include <set>
#include <algorithm>
#include <cmath>
using namespace geode::prelude;

static bool g_popupOpen = false;
static std::vector<GameObject*> g_lastBatch; // для Undo

// ---------- Стили ----------
// Правило: из каких ID брать объекты, шанс на каждую клетку, сдвиг по Y от края,
// диапазон размера, максимальный наклон в градусах.
// ID: 123-128 и 461-466 кусты, 1734-1736 чёрные шипы-thorns, 41 длинная цепь (из списка объектов GD).
// Если какой-то объект выглядит не так, поменяй ID в этом списке.
struct Rule { std::vector<int> ids; float chance; float yOff; float sMin, sMax; float tilt; };
struct StyleDef { char const* name; std::vector<Rule> top, bottom; };

static std::vector<int> const BUSH  = {123, 124, 125, 126, 127, 128};
static std::vector<int> const BUSH2 = {461, 462, 463, 464, 465, 466};
static std::vector<int> const THORN = {1734, 1735, 1736};
static std::vector<int> const CHAIN = {41};

static std::vector<StyleDef> const& styles() {
    static std::vector<StyleDef> s = {
        { "1.3",       { {BUSH, 0.55f, 22.f, 0.9f, 1.2f, 0.f} },
                       { {CHAIN, 0.25f, -60.f, 1.f, 1.f, 0.f} } },
        { "Acheron",   { {THORN, 0.60f, 24.f, 0.9f, 1.3f, 0.f} },
                       { {THORN, 0.60f, -24.f, 0.9f, 1.3f, 0.f} } },
        { "Hell",      { {THORN, 0.95f, 24.f, 1.1f, 1.7f, 12.f} },
                       { {THORN, 0.95f, -24.f, 1.1f, 1.7f, 12.f} } },
        { "Overgrown", { {BUSH, 0.45f, 22.f, 0.8f, 1.4f, 0.f}, {BUSH2, 0.45f, 22.f, 0.8f, 1.4f, 0.f} },
                       { {BUSH, 0.40f, -22.f, 0.8f, 1.2f, 0.f} } },
        { "Cage",      { {THORN, 0.50f, 24.f, 1.f, 1.4f, 0.f} },
                       { {CHAIN, 0.45f, -60.f, 1.f, 1.f, 0.f} } },
        { "Chaos",     { {BUSH, 0.30f, 22.f, 0.7f, 1.6f, 20.f}, {THORN, 0.35f, 24.f, 0.7f, 1.6f, 20.f}, {CHAIN, 0.10f, 0.f, 1.f, 1.f, 0.f} },
                       { {BUSH, 0.30f, -22.f, 0.7f, 1.6f, 20.f}, {THORN, 0.35f, -24.f, 0.7f, 1.6f, 20.f}, {CHAIN, 0.20f, -60.f, 1.f, 1.f, 0.f} } },
    };
    return s;
}

// ---------- Утилиты ----------
static std::vector<std::string> splitStr(std::string const& s, char d) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == d) { out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    out.push_back(cur);
    return out;
}

// Сдвигает объекты в строке "k,v,k,v;..." (ключи 2 и 3 это X и Y)
static std::string shiftObjects(std::string const& str, float dx, float dy) {
    std::string result;
    for (auto& obj : splitStr(str, ';')) {
        if (obj.empty()) continue;
        auto parts = splitStr(obj, ',');
        for (size_t i = 0; i + 1 < parts.size(); i += 2) {
            if (parts[i] == "2") parts[i + 1] = std::to_string(std::strtof(parts[i + 1].c_str(), nullptr) + dx);
            else if (parts[i] == "3") parts[i + 1] = std::to_string(std::strtof(parts[i + 1].c_str(), nullptr) + dy);
        }
        for (size_t i = 0; i < parts.size(); i++) {
            if (i) result += ',';
            result += parts[i];
        }
        result += ';';
    }
    return result;
}

static void alertMsg(char const* msg) {
    FLAlertLayer::create("AutoDeco", msg, "OK")->show();
}

static float density() { return Mod::get()->getSavedValue<float>("density", 1.f); }

static void trackBatch(CCArray* arr) {
    g_lastBatch.clear();
    if (!arr) return;
    for (auto obj : CCArrayExt<GameObject*>(arr)) g_lastBatch.push_back(obj);
}

// Верхние и нижние объекты зоны (над / под ними нет другого выделенного)
static void collectEdges(CCArray* sel, std::vector<CCPoint>& tops, std::vector<CCPoint>& bottoms) {
    std::set<std::pair<long, long>> occ;
    for (auto obj : CCArrayExt<GameObject*>(sel)) {
        auto p = obj->getPosition();
        occ.insert({std::lround(p.x), std::lround(p.y)});
    }
    for (auto obj : CCArrayExt<GameObject*>(sel)) {
        auto p = obj->getPosition();
        long x = std::lround(p.x), y = std::lround(p.y);
        if (!occ.count({x, y + 30})) tops.push_back(p);
        if (!occ.count({x, y - 30})) bottoms.push_back(p);
    }
    auto byX = [](CCPoint a, CCPoint b) { return a.x < b.x; };
    std::sort(tops.begin(), tops.end(), byX);
    std::sort(bottoms.begin(), bottoms.end(), byX);
}

// ---------- Apply: готовый стиль ----------
static void applyStyle(EditorUI* ui, StyleDef const& st) {
    auto sel = ui->getSelectedObjects();
    if (!sel || sel->count() == 0) { alertMsg("Select the zone (objects) first."); return; }
    auto lel = ui->m_editorLayer;

    std::vector<CCPoint> tops, bottoms;
    collectEdges(sel, tops, bottoms);

    static std::mt19937 rng{std::random_device{}()};
    std::uniform_real_distribution<float> rnd(0.f, 1.f);
    auto between = [&](float a, float b) { return a + (b - a) * rnd(rng); };
    float dens = density();

    std::string out;
    int count = 0;
    auto place = [&](std::vector<CCPoint> const& edge, std::vector<Rule> const& rules, bool flipY) {
        for (auto& p : edge) {
            for (auto& r : rules) {
                if (rnd(rng) > r.chance * dens) continue;
                int id = r.ids[rng() % r.ids.size()];
                float s = between(r.sMin, r.sMax);
                float rot = r.tilt > 0.f ? between(-r.tilt, r.tilt) : 0.f;
                float x = p.x + between(-6.f, 6.f);
                out += fmt::format("1,{},2,{:.2f},3,{:.2f},4,{},5,{},6,{:.1f},128,{:.2f},129,{:.2f};",
                    id, x, p.y + r.yOff, rnd(rng) > 0.5f ? 1 : 0, flipY ? 1 : 0, rot, s, s);
                count++;
            }
        }
    };
    place(tops, st.top, false);
    place(bottoms, st.bottom, true);

    if (out.empty()) { alertMsg("Nothing was placed. Raise density (Dens +)."); return; }
    trackBatch(lel->createObjectsFromString(out, true, true));
    log::info("AutoDeco: style '{}' placed {} objects (density {:.2f})", st.name, count, dens);
}

// ---------- Pattern: свой узор из выделенного ----------
static void savePattern(EditorUI* ui) {
    auto sel = ui->getSelectedObjects();
    if (!sel || sel->count() == 0) { alertMsg("Select the sample objects first."); return; }

    std::string joined;
    float sumX = 0.f, minY = 1e9f, minX = 1e9f, maxX = -1e9f;
    int n = 0;
    for (auto obj : CCArrayExt<GameObject*>(sel)) {
        auto p = obj->getPosition();
        sumX += p.x; minY = std::min(minY, p.y);
        minX = std::min(minX, p.x); maxX = std::max(maxX, p.x);
        std::string s = obj->getSaveString(ui->m_editorLayer);
        while (!s.empty() && s.back() == ';') s.pop_back();
        joined += s + ";";
        n++;
    }
    Mod::get()->setSavedValue<std::string>("pattern", shiftObjects(joined, -(sumX / n), -minY));
    Mod::get()->setSavedValue<float>("pattern-w", std::max(30.f, maxX - minX + 30.f));
    log::info("AutoDeco: saved pattern ({} objects)", n);
    alertMsg("Pattern saved.");
}

static void applyPattern(EditorUI* ui) {
    auto sel = ui->getSelectedObjects();
    if (!sel || sel->count() == 0) { alertMsg("Select the zone (objects) first."); return; }
    auto stamp = Mod::get()->getSavedValue<std::string>("pattern", "");
    if (stamp.empty()) { alertMsg("No pattern yet. Select a sample and press Save pattern."); return; }
    float width = Mod::get()->getSavedValue<float>("pattern-w", 30.f);

    std::vector<CCPoint> tops, bottoms;
    collectEdges(sel, tops, bottoms);

    static std::mt19937 rng{std::random_device{}()};
    std::uniform_real_distribution<float> rnd(0.f, 1.f);
    float lastX = -1e9f;
    std::string out;
    for (auto& p : tops) {
        if (p.x < lastX + width) continue;
        if (rnd(rng) > 0.8f * density()) continue;
        lastX = p.x;
        out += shiftObjects(stamp, p.x, p.y + 15.f);
    }
    if (out.empty()) { alertMsg("Nothing was placed."); return; }
    trackBatch(ui->m_editorLayer->createObjectsFromString(out, true, true));
    log::info("AutoDeco: pattern applied");
}

// ---------- Undo ----------
static void undoLast(EditorUI* ui) {
    auto lel = ui->m_editorLayer;
    int n = 0;
    for (auto obj : g_lastBatch) {
        if (lel->m_objects && lel->m_objects->containsObject(obj)) {
            lel->removeObject(obj, true);
            n++;
        }
    }
    g_lastBatch.clear();
    log::info("AutoDeco: undo removed {} objects", n);
}

// ---------- Меню (F2 или кнопка Deco) ----------
// Шрифты GD не умеют кириллицу, поэтому интерфейс на латинице.
class DecoPopup : public geode::Popup {
protected:
    CCLabelBMFont* m_densLabel = nullptr;

    CCMenuItemSpriteExtra* btn(char const* text, float scale, std::function<void()> cb) {
        auto spr = ButtonSprite::create(text);
        spr->setScale(scale);
        return CCMenuItemExt::createSpriteExtra(spr, [cb](auto) { cb(); });
    }
    CCMenu* row(std::vector<CCMenuItemSpriteExtra*> items) {
        auto r = CCMenu::create();
        r->setContentSize({260.f, 38.f});
        r->setLayout(RowLayout::create()->setGap(8.f));
        for (auto i : items) r->addChild(i);
        r->updateLayout();
        return r;
    }
    void changeDensity(float delta) {
        float d = std::clamp(density() + delta, 0.25f, 2.f);
        Mod::get()->setSavedValue<float>("density", d);
        if (m_densLabel) m_densLabel->setString(fmt::format("Density x{:.2f}", d).c_str());
    }

    bool init(EditorUI* ui) {
        if (!Popup::init(290.f, 330.f)) return false;
        this->setTitle("AutoDeco");

        auto col = CCMenu::create();
        col->setContentSize({270.f, 250.f});
        col->setLayout(ColumnLayout::create()->setGap(4.f)->setAxisReverse(true));

        auto& st = styles();
        for (size_t i = 0; i < st.size(); i += 2) {
            std::vector<CCMenuItemSpriteExtra*> items;
            for (size_t j = i; j < std::min(i + 2, st.size()); j++) {
                items.push_back(btn(st[j].name, 0.8f, [this, ui, j]() {
                    applyStyle(ui, styles()[j]);
                    this->onClose(nullptr);
                }));
            }
            col->addChild(row(items));
        }
        col->addChild(row({
            btn("Pattern", 0.8f, [this, ui]() { applyPattern(ui); this->onClose(nullptr); }),
            btn("Save pattern", 0.6f, [ui]() { savePattern(ui); }),
        }));
        col->addChild(row({
            btn("-", 0.7f, [this]() { changeDensity(-0.25f); }),
            btn("+", 0.7f, [this]() { changeDensity(0.25f); }),
            btn("Undo", 0.7f, [this, ui]() { undoLast(ui); this->onClose(nullptr); }),
        }));
        col->updateLayout();
        m_mainLayer->addChildAtPosition(col, Anchor::Center, {0.f, 8.f});

        m_densLabel = CCLabelBMFont::create(fmt::format("Density x{:.2f}", density()).c_str(), "bigFont.fnt");
        m_densLabel->setScale(0.4f);
        m_mainLayer->addChildAtPosition(m_densLabel, Anchor::Bottom, {0.f, 30.f});

        auto hint = CCLabelBMFont::create("Select a zone, then pick a style", "chatFont.fnt");
        hint->setScale(0.5f);
        m_mainLayer->addChildAtPosition(hint, Anchor::Bottom, {0.f, 14.f});
        return true;
    }
public:
    ~DecoPopup() { g_popupOpen = false; }
    static DecoPopup* create(EditorUI* ui) {
        auto r = new DecoPopup();
        if (r->init(ui)) { r->autorelease(); return r; }
        delete r;
        return nullptr;
    }
};

static void openDecoMenu(EditorUI* ui) {
    if (g_popupOpen) return;
    g_popupOpen = true;
    DecoPopup::create(ui)->show();
}

class $modify(DecoEditorUI, EditorUI) {
    bool init(LevelEditorLayer* lel) {
        if (!EditorUI::init(lel)) return false;
        g_popupOpen = false;
        g_lastBatch.clear();

        auto win = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        auto spr = ButtonSprite::create("Deco");
        spr->setScale(0.6f);
        auto b = CCMenuItemExt::createSpriteExtra(spr, [this](auto) {
            log::info("AutoDeco: button pressed");
            openDecoMenu(this);
        });
        menu->addChild(b);
        menu->setPosition({win.width / 2.f, win.height - 22.f});
        this->addChild(menu, 100);
        return true;
    }

    void keyDown(enumKeyCodes key, double timestamp) {
        if (key == KEY_F2) {
            log::info("AutoDeco: F2 pressed");
            openDecoMenu(this);
            return;
        }
        EditorUI::keyDown(key, timestamp);
    }
};
