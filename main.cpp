#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <random>
#include <set>
#include <algorithm>
#include <cmath>
using namespace geode::prelude;

static bool g_popupOpen = false;
static std::vector<GameObject*> g_lastBatch; // для Undo
static int g_lastStyle = -1;                 // для Reroll

// ---------- Стили ----------
// Rule: из каких ID брать объекты, шанс на каждую клетку края, сдвиг от края,
// диапазон размера, максимальный наклон в градусах, цветовой канал (0 = не трогать).
// Для top/bottom yOff со знаком (низ отрицательный), для left/right берётся модуль.
// ID: 123-128 и 461-466 кусты, 1734-1736 чёрные шипы-thorns, 41 длинная цепь.
// Если какой-то объект выглядит не так, поменяй ID в этом списке.
// Цвета: 1005 = P1, 1006 = P2, 1010 = чёрный, 1011 = белый (спец-каналы GD).
struct Rule { std::vector<int> ids; float chance; float yOff; float sMin, sMax; float tilt; int col = 0; };
struct StyleDef { char const* name; std::vector<Rule> top, bottom, left, right; };

static std::vector<int> const BUSH  = {123, 124, 125, 126, 127, 128};
static std::vector<int> const BUSH2 = {461, 462, 463, 464, 465, 466};
static std::vector<int> const THORN = {1734, 1735, 1736};
static std::vector<int> const CHAIN = {41};

static std::vector<StyleDef> const& styles() {
    static std::vector<StyleDef> s = {
        // ----- страница 1: классика -----
        { "1.3",
            { {BUSH, 0.55f, 22.f, 0.9f, 1.2f, 0.f} },
            { {CHAIN, 0.25f, -60.f, 1.f, 1.f, 0.f} } },
        { "Acheron",
            { {THORN, 0.60f, 24.f, 0.9f, 1.3f, 0.f} },
            { {THORN, 0.60f, -24.f, 0.9f, 1.3f, 0.f} } },
        { "Hell",
            { {THORN, 0.95f, 24.f, 1.1f, 1.7f, 12.f} },
            { {THORN, 0.95f, -24.f, 1.1f, 1.7f, 12.f} },
            { {THORN, 0.50f, 22.f, 0.8f, 1.3f, 15.f} },
            { {THORN, 0.50f, 22.f, 0.8f, 1.3f, 15.f} } },
        { "Overgrown",
            { {BUSH, 0.45f, 22.f, 0.8f, 1.4f, 0.f}, {BUSH2, 0.45f, 22.f, 0.8f, 1.4f, 0.f} },
            { {BUSH, 0.40f, -22.f, 0.8f, 1.2f, 0.f} },
            { {BUSH2, 0.35f, 22.f, 0.7f, 1.1f, 10.f} },
            { {BUSH2, 0.35f, 22.f, 0.7f, 1.1f, 10.f} } },
        { "Cage",
            { {THORN, 0.50f, 24.f, 1.f, 1.4f, 0.f} },
            { {CHAIN, 0.45f, -60.f, 1.f, 1.f, 0.f} } },
        { "Chaos",
            { {BUSH, 0.30f, 22.f, 0.7f, 1.6f, 20.f}, {THORN, 0.35f, 24.f, 0.7f, 1.6f, 20.f}, {CHAIN, 0.10f, 0.f, 1.f, 1.f, 0.f} },
            { {BUSH, 0.30f, -22.f, 0.7f, 1.6f, 20.f}, {THORN, 0.35f, -24.f, 0.7f, 1.6f, 20.f}, {CHAIN, 0.20f, -60.f, 1.f, 1.f, 0.f} },
            { {BUSH, 0.20f, 22.f, 0.7f, 1.4f, 25.f}, {THORN, 0.20f, 22.f, 0.7f, 1.4f, 25.f} },
            { {BUSH, 0.20f, 22.f, 0.7f, 1.4f, 25.f}, {THORN, 0.20f, 22.f, 0.7f, 1.4f, 25.f} } },
        // Meadow: низкая густая трава сверху, почти без низа
        { "Meadow",
            { {BUSH2, 0.90f, 18.f, 0.55f, 0.85f, 8.f}, {BUSH, 0.35f, 22.f, 0.8f, 1.1f, 0.f} },
            { } },
        // Jungle: крупные кусты сверху, свисающие снизу, лианы по бокам
        { "Jungle",
            { {BUSH, 0.70f, 22.f, 1.2f, 1.9f, 6.f}, {BUSH2, 0.50f, 20.f, 0.9f, 1.4f, 6.f} },
            { {BUSH2, 0.45f, -22.f, 1.0f, 1.6f, 8.f} },
            { {BUSH, 0.40f, 22.f, 0.9f, 1.4f, 12.f} },
            { {BUSH, 0.40f, 22.f, 0.9f, 1.4f, 12.f} } },

        // ----- страница 2: новые -----
        // Crypt: редкие высокие шипы сверху, цепи и сосульки-шипы снизу
        { "Crypt",
            { {THORN, 0.18f, 24.f, 1.2f, 2.0f, 5.f} },
            { {CHAIN, 0.35f, -60.f, 1.f, 1.f, 0.f}, {THORN, 0.15f, -24.f, 0.9f, 1.4f, 5.f} } },
        // Crown: сплошная корона больших шипов сверху
        { "Crown",
            { {THORN, 1.00f, 24.f, 1.5f, 2.2f, 0.f} },
            { } },
        // Stalac: только сталактиты снизу
        { "Stalac",
            { },
            { {THORN, 0.80f, -24.f, 1.2f, 2.3f, 4.f} } },
        // Frost: мелкие белые шипы со всех сторон
        { "Frost",
            { {THORN, 0.60f, 24.f, 0.5f, 1.0f, 14.f, 1011} },
            { {THORN, 0.60f, -24.f, 0.5f, 1.0f, 14.f, 1011} },
            { {THORN, 0.35f, 22.f, 0.5f, 0.9f, 20.f, 1011} },
            { {THORN, 0.35f, 22.f, 0.5f, 0.9f, 20.f, 1011} } },
        // Neon: кусты цветом P1, шипы цветом P2
        { "Neon",
            { {BUSH, 0.50f, 22.f, 0.8f, 1.3f, 0.f, 1005}, {THORN, 0.30f, 24.f, 0.6f, 1.0f, 0.f, 1006} },
            { {BUSH2, 0.40f, -22.f, 0.8f, 1.2f, 0.f, 1006} },
            { {BUSH, 0.25f, 22.f, 0.7f, 1.0f, 10.f, 1005} },
            { {BUSH, 0.25f, 22.f, 0.7f, 1.0f, 10.f, 1005} } },
        // Thicket: максимальная плотность, всё вперемешку
        { "Thicket",
            { {BUSH, 0.60f, 22.f, 0.8f, 1.5f, 10.f}, {BUSH2, 0.60f, 20.f, 0.7f, 1.3f, 10.f}, {THORN, 0.40f, 24.f, 0.5f, 0.9f, 15.f} },
            { {BUSH, 0.50f, -22.f, 0.8f, 1.4f, 10.f}, {THORN, 0.40f, -24.f, 0.5f, 0.9f, 15.f} },
            { {BUSH2, 0.50f, 22.f, 0.7f, 1.2f, 15.f}, {THORN, 0.25f, 22.f, 0.5f, 0.8f, 20.f} },
            { {BUSH2, 0.50f, 22.f, 0.7f, 1.2f, 15.f}, {THORN, 0.25f, 22.f, 0.5f, 0.8f, 20.f} } },
        // Vines: свисающие цепи и лианы, сверху почти пусто
        { "Vines",
            { {BUSH, 0.25f, 22.f, 0.8f, 1.1f, 0.f} },
            { {CHAIN, 0.50f, -60.f, 1.f, 1.f, 0.f}, {BUSH2, 0.40f, -22.f, 0.9f, 1.4f, 6.f} },
            { {BUSH2, 0.55f, 22.f, 0.8f, 1.3f, 10.f} },
            { {BUSH2, 0.55f, 22.f, 0.8f, 1.3f, 10.f} } },
        // Waste: выжженная земля, редкие мелкие обломки под сильным наклоном
        { "Waste",
            { {THORN, 0.20f, 24.f, 0.5f, 0.9f, 25.f}, {BUSH, 0.10f, 22.f, 0.5f, 0.8f, 25.f} },
            { {THORN, 0.20f, -24.f, 0.5f, 0.9f, 25.f} },
            { {THORN, 0.15f, 22.f, 0.5f, 0.9f, 25.f} },
            { {THORN, 0.15f, 22.f, 0.5f, 0.9f, 25.f} } },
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

// Переключатели краёв (сохраняются между запусками)
static bool optTop()    { return Mod::get()->getSavedValue<bool>("opt-top", true); }
static bool optBottom() { return Mod::get()->getSavedValue<bool>("opt-bottom", true); }
static bool optSides()  { return Mod::get()->getSavedValue<bool>("opt-sides", true); }
static void setOpt(char const* key, bool v) { Mod::get()->setSavedValue<bool>(key, v); }

static void trackBatch(CCArray* arr) {
    g_lastBatch.clear();
    if (!arr) return;
    for (auto obj : CCArrayExt<GameObject*>(arr)) g_lastBatch.push_back(obj);
}

// Края зоны: клетка попадает в край, если с этой стороны нет другого выделенного объекта
struct Edges { std::vector<CCPoint> top, bottom, left, right; };

static Edges collectEdges(CCArray* sel) {
    Edges e;
    std::set<std::pair<long, long>> occ;
    for (auto obj : CCArrayExt<GameObject*>(sel)) {
        auto p = obj->getPosition();
        occ.insert({std::lround(p.x), std::lround(p.y)});
    }
    for (auto obj : CCArrayExt<GameObject*>(sel)) {
        auto p = obj->getPosition();
        long x = std::lround(p.x), y = std::lround(p.y);
        if (!occ.count({x, y + 30})) e.top.push_back(p);
        if (!occ.count({x, y - 30})) e.bottom.push_back(p);
        if (!occ.count({x - 30, y})) e.left.push_back(p);
        if (!occ.count({x + 30, y})) e.right.push_back(p);
    }
    auto byX = [](CCPoint a, CCPoint b) { return a.x < b.x; };
    auto byY = [](CCPoint a, CCPoint b) { return a.y < b.y; };
    std::sort(e.top.begin(), e.top.end(), byX);
    std::sort(e.bottom.begin(), e.bottom.end(), byX);
    std::sort(e.left.begin(), e.left.end(), byY);
    std::sort(e.right.begin(), e.right.end(), byY);
    return e;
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

// ---------- Apply: готовый стиль ----------
enum class Side { Top, Bottom, Left, Right };

// Возвращает true, если что-то было поставлено
static bool applyStyle(EditorUI* ui, int idx) {
    auto& all = styles();
    if (idx < 0 || idx >= static_cast<int>(all.size())) return false;
    auto const& st = all[idx];

    auto sel = ui->getSelectedObjects();
    if (!sel || sel->count() == 0) { alertMsg("Select the zone (objects) first."); return false; }
    auto lel = ui->m_editorLayer;

    auto edges = collectEdges(sel);

    static std::mt19937 rng{std::random_device{}()};
    std::uniform_real_distribution<float> rnd(0.f, 1.f);
    auto between = [&](float a, float b) { return a + (b - a) * rnd(rng); };
    float dens = density();

    std::string out;
    int count = 0;
    auto place = [&](std::vector<CCPoint> const& edge, std::vector<Rule> const& rules, Side side) {
        for (auto& p : edge) {
            for (auto& r : rules) {
                if (rnd(rng) > r.chance * dens) continue;
                int id = r.ids[rng() % r.ids.size()];
                float s = between(r.sMin, r.sMax);
                float rot = r.tilt > 0.f ? between(-r.tilt, r.tilt) : 0.f;
                float x = p.x, y = p.y;
                int flipY = 0;
                float off = std::abs(r.yOff);
                switch (side) {
                    case Side::Top:    x += between(-6.f, 6.f); y += r.yOff; break;
                    case Side::Bottom: x += between(-6.f, 6.f); y += r.yOff; flipY = 1; break;
                    case Side::Left:   x -= off; y += between(-6.f, 6.f); rot += 270.f; break;
                    case Side::Right:  x += off; y += between(-6.f, 6.f); rot += 90.f; break;
                }
                out += fmt::format("1,{},2,{:.2f},3,{:.2f},4,{},5,{},6,{:.1f},128,{:.2f},129,{:.2f}",
                    id, x, y, rnd(rng) > 0.5f ? 1 : 0, flipY, rot, s, s);
                if (r.col > 0) out += fmt::format(",21,{}", r.col);
                out += ';';
                count++;
            }
        }
    };
    if (optTop())    place(edges.top, st.top, Side::Top);
    if (optBottom()) place(edges.bottom, st.bottom, Side::Bottom);
    if (optSides()) {
        place(edges.left, st.left, Side::Left);
        place(edges.right, st.right, Side::Right);
    }

    if (out.empty()) {
        alertMsg("Nothing was placed. Raise density (+) or turn on more edges (Top / Bottom / Sides).");
        return false;
    }
    trackBatch(lel->createObjectsFromString(out, true, true));
    g_lastStyle = idx;
    log::info("AutoDeco: style '{}' placed {} objects (density {:.2f})", st.name, count, dens);
    return true;
}

// Reroll: убирает прошлую партию и ставит тот же стиль заново с новым рандомом
static bool rerollLast(EditorUI* ui) {
    if (g_lastStyle < 0) { alertMsg("Nothing to reroll yet. Pick a style first."); return false; }
    undoLast(ui);
    return applyStyle(ui, g_lastStyle);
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

static bool applyPattern(EditorUI* ui) {
    auto sel = ui->getSelectedObjects();
    if (!sel || sel->count() == 0) { alertMsg("Select the zone (objects) first."); return false; }
    auto stamp = Mod::get()->getSavedValue<std::string>("pattern", "");
    if (stamp.empty()) { alertMsg("No pattern yet. Select a sample and press Save pattern."); return false; }
    float width = Mod::get()->getSavedValue<float>("pattern-w", 30.f);

    auto edges = collectEdges(sel);

    static std::mt19937 rng{std::random_device{}()};
    std::uniform_real_distribution<float> rnd(0.f, 1.f);
    float lastX = -1e9f;
    std::string out;
    for (auto& p : edges.top) {
        if (p.x < lastX + width) continue;
        if (rnd(rng) > 0.8f * density()) continue;
        lastX = p.x;
        out += shiftObjects(stamp, p.x, p.y + 15.f);
    }
    if (out.empty()) { alertMsg("Nothing was placed."); return false; }
    trackBatch(ui->m_editorLayer->createObjectsFromString(out, true, true));
    g_lastStyle = -1; // Reroll работает только для готовых стилей
    log::info("AutoDeco: pattern applied");
    return true;
}

// ---------- Меню (F2 или кнопка Deco) ----------
// Шрифты GD не умеют кириллицу, поэтому интерфейс на латинице.
class DecoPopup : public geode::Popup {
protected:
    static constexpr size_t kPerPage = 8;

    EditorUI* m_ui = nullptr;
    size_t m_page = 0;
    std::vector<CCMenuItemSpriteExtra*> m_gridItems;
    CCLabelBMFont* m_densLabel = nullptr;
    CCLabelBMFont* m_pageLabel = nullptr;

    static size_t pageCount() { return (styles().size() + kPerPage - 1) / kPerPage; }

    CCMenuItemSpriteExtra* btn(char const* text, char const* tex, float w, float textScale, std::function<void()> cb) {
        auto spr = ButtonSprite::create(text, static_cast<int>(w), true, "bigFont.fnt", tex, 30.f, textScale);
        return CCMenuItemExt::createSpriteExtra(spr, [cb](auto) { cb(); });
    }

    void addBtn(CCMenuItemSpriteExtra* item, float x, float y) {
        m_buttonMenu->addChildAtPosition(item, Anchor::Center, {x, y});
    }

    void changeDensity(float delta) {
        float d = std::clamp(density() + delta, 0.25f, 2.f);
        Mod::get()->setSavedValue<float>("density", d);
        if (m_densLabel) m_densLabel->setString(fmt::format("Density x{:.2f}", d).c_str());
    }

    void changePage(int d) {
        int n = static_cast<int>(pageCount());
        int p = (static_cast<int>(m_page) + d) % n;
        if (p < 0) p += n;
        m_page = static_cast<size_t>(p);
        buildPage();
    }

    // Сетка стилей 2x4 на текущей странице
    void buildPage() {
        for (auto i : m_gridItems) i->removeFromParent();
        m_gridItems.clear();

        auto& st = styles();
        for (size_t k = 0; k < kPerPage; k++) {
            size_t idx = m_page * kPerPage + k;
            if (idx >= st.size()) break;
            float x = (k % 2 == 0) ? -64.f : 64.f;
            float y = 120.f - 36.f * static_cast<float>(k / 2);
            auto item = btn(st[idx].name, "GJ_button_01.png", 120.f, 0.6f, [this, idx]() {
                if (applyStyle(m_ui, static_cast<int>(idx))) this->onClose(nullptr);
            });
            addBtn(item, x, y);
            m_gridItems.push_back(item);
        }
        if (m_pageLabel) m_pageLabel->setString(fmt::format("Page {}/{}", m_page + 1, pageCount()).c_str());
    }

    void addToggle(char const* label, float x, float y, cocos2d::SEL_MenuHandler cb, bool on) {
        auto t = CCMenuItemToggler::createWithStandardSprites(this, cb, 0.55f);
        t->toggle(on);
        m_buttonMenu->addChildAtPosition(t, Anchor::Center, {x, y});
        auto l = CCLabelBMFont::create(label, "bigFont.fnt");
        l->setScale(0.4f);
        l->setAnchorPoint({0.f, 0.5f});
        m_mainLayer->addChildAtPosition(l, Anchor::Center, {x + 16.f, y});
    }

    void onTop(CCObject*)    { setOpt("opt-top", !optTop()); }
    void onBottom(CCObject*) { setOpt("opt-bottom", !optBottom()); }
    void onSides(CCObject*)  { setOpt("opt-sides", !optSides()); }

    bool init(EditorUI* ui) {
        if (!Popup::init(340.f, 390.f)) return false;
        m_ui = ui;
        this->setTitle("AutoDeco");

        // страницы стилей
        m_pageLabel = CCLabelBMFont::create("", "bigFont.fnt");
        m_pageLabel->setScale(0.35f);
        m_mainLayer->addChildAtPosition(m_pageLabel, Anchor::Center, {0.f, -14.f});
        buildPage();

        auto leftSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        leftSpr->setScale(0.7f);
        addBtn(CCMenuItemExt::createSpriteExtra(leftSpr, [this](auto) { changePage(-1); }), -150.f, 66.f);

        auto rightSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        rightSpr->setScale(0.7f);
        rightSpr->setFlipX(true);
        addBtn(CCMenuItemExt::createSpriteExtra(rightSpr, [this](auto) { changePage(1); }), 150.f, 66.f);

        // какие края декорировать
        addToggle("Top",    -105.f, -40.f, menu_selector(DecoPopup::onTop),    optTop());
        addToggle("Bottom",  -25.f, -40.f, menu_selector(DecoPopup::onBottom), optBottom());
        addToggle("Sides",    70.f, -40.f, menu_selector(DecoPopup::onSides),  optSides());

        // свой узор
        addBtn(btn("Pattern", "GJ_button_02.png", 120.f, 0.5f, [this]() {
            if (applyPattern(m_ui)) this->onClose(nullptr);
        }), -64.f, -74.f);
        addBtn(btn("Save pattern", "GJ_button_02.png", 120.f, 0.5f, [this]() { savePattern(m_ui); }), 64.f, -74.f);

        // повтор и откат
        addBtn(btn("Reroll", "GJ_button_02.png", 120.f, 0.5f, [this]() {
            if (rerollLast(m_ui)) this->onClose(nullptr);
        }), -64.f, -110.f);
        addBtn(btn("Undo", "GJ_button_02.png", 120.f, 0.5f, [this]() {
            undoLast(m_ui);
            this->onClose(nullptr);
        }), 64.f, -110.f);

        // плотность
        addBtn(btn("-", "GJ_button_02.png", 40.f, 0.6f, [this]() { changeDensity(-0.25f); }), -85.f, -144.f);
        addBtn(btn("+", "GJ_button_02.png", 40.f, 0.6f, [this]() { changeDensity(0.25f); }), 85.f, -144.f);

        m_densLabel = CCLabelBMFont::create(fmt::format("Density x{:.2f}", density()).c_str(), "bigFont.fnt");
        m_densLabel->setScale(0.4f);
        m_mainLayer->addChildAtPosition(m_densLabel, Anchor::Center, {0.f, -144.f});

        auto hint = CCLabelBMFont::create("F2 menu    F3 reroll    F4 undo", "chatFont.fnt");
        hint->setScale(0.5f);
        m_mainLayer->addChildAtPosition(hint, Anchor::Center, {0.f, -174.f});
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
        g_lastStyle = -1;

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
        if (key == KEY_F3) { rerollLast(this); return; }
        if (key == KEY_F4) { undoLast(this); return; }
        EditorUI::keyDown(key, timestamp);
    }
};
