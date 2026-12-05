#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <random>
#include <set>
#include <algorithm>
#include <cmath>
using namespace geode::prelude;

static bool g_popupOpen = false;

// ---------- Стили ----------
// Встроенные наборы нужны только как запасной вариант.
// ID проверены по списку объектов GD: 123-128 кусты, 1734-1736 чёрные шипы-thorns.
// Нормальный вид задаёт УЗОР: собери образец в редакторе, выдели, нажми Save.
struct StyleDef { char const* key; char const* name; std::vector<int> ids; float chance; };
static std::vector<StyleDef> const& styles() {
    static std::vector<StyleDef> s = {
        { "13",      "1.3",     {123, 124, 125, 126, 127, 128}, 0.6f },
        { "acheron", "Acheron", {1735, 1736},                   0.7f },
        { "hell",    "Hell",    {1734, 1735, 1736},             0.9f },
    };
    return s;
}

// ---------- Работа со строкой объектов ----------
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

// Сдвигает все объекты в строке "k,v,k,v;k,v,...;" (ключи 2 и 3 это X и Y)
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

// ---------- Save: запомнить выделенное как узор ----------
static void saveStamp(EditorUI* ui, StyleDef const& st) {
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
    float anchorX = sumX / n;
    auto norm = shiftObjects(joined, -anchorX, -minY);

    Mod::get()->setSavedValue<std::string>(std::string("stamp-") + st.key, norm);
    Mod::get()->setSavedValue<float>(std::string("stampw-") + st.key, std::max(30.f, maxX - minX + 30.f));
    log::info("AutoDeco: saved pattern '{}' ({} objects)", st.key, n);
    alertMsg("Pattern saved for this style.");
}

// ---------- Apply: декорировать выделенную зону ----------
static void applyStyle(EditorUI* ui, StyleDef const& st) {
    auto sel = ui->getSelectedObjects();
    if (!sel || sel->count() == 0) { alertMsg("Select the zone (objects) first."); return; }
    auto lel = ui->m_editorLayer;

    // верхние объекты колонок: над ними нет другого выделенного объекта
    std::set<std::pair<long, long>> occ;
    for (auto obj : CCArrayExt<GameObject*>(sel)) {
        auto p = obj->getPosition();
        occ.insert({std::lround(p.x), std::lround(p.y)});
    }
    std::vector<CCPoint> tops;
    for (auto obj : CCArrayExt<GameObject*>(sel)) {
        auto p = obj->getPosition();
        if (!occ.count({std::lround(p.x), std::lround(p.y) + 30})) tops.push_back(p);
    }
    std::sort(tops.begin(), tops.end(), [](CCPoint a, CCPoint b) { return a.x < b.x; });

    auto stamp = Mod::get()->getSavedValue<std::string>(std::string("stamp-") + st.key, "");
    float width = Mod::get()->getSavedValue<float>(std::string("stampw-") + st.key, 30.f);

    static std::mt19937 rng{std::random_device{}()};
    std::uniform_real_distribution<float> chance(0.f, 1.f);
    float lastX = -1e9f;
    int count = 0;

    for (auto& p : tops) {
        if (chance(rng) > st.chance) continue;
        if (!stamp.empty()) {
            if (p.x < lastX + width) continue;
            lastX = p.x;
            lel->createObjectsFromString(shiftObjects(stamp, p.x, p.y + 15.f), true, true);
        } else {
            int id = st.ids[rng() % st.ids.size()];
            lel->createObject(id, CCPoint{p.x, p.y + 25.f}, false);
        }
        count++;
    }
    log::info("AutoDeco: style '{}' placed {} decorations ({})", st.key, count, stamp.empty() ? "built-in" : "pattern");
}

// ---------- Меню (F2 или кнопка Deco) ----------
// Шрифты GD не умеют кириллицу, поэтому весь интерфейс латиницей.
class DecoPopup : public geode::Popup {
protected:
    bool init(EditorUI* ui) {
        if (!Popup::init(260.f, 250.f)) return false;
        this->setTitle("AutoDeco");

        auto col = CCMenu::create();
        col->setContentSize({240.f, 170.f});
        col->setLayout(ColumnLayout::create()->setGap(8.f)->setAxisReverse(true));

        int i = 0;
        for (auto& st : styles()) {
            auto row = CCMenu::create();
            row->setContentSize({240.f, 40.f});
            row->setLayout(RowLayout::create()->setGap(10.f));

            auto sa = ButtonSprite::create(st.name);
            sa->setScale(0.8f);
            auto apply = CCMenuItemExt::createSpriteExtra(sa, [this, ui, i](auto) {
                applyStyle(ui, styles()[i]);
                this->onClose(nullptr);
            });
            auto sb = ButtonSprite::create("Save");
            sb->setScale(0.7f);
            auto save = CCMenuItemExt::createSpriteExtra(sb, [ui, i](auto) {
                saveStamp(ui, styles()[i]);
            });
            row->addChild(apply);
            row->addChild(save);
            row->updateLayout();
            col->addChild(row);
            i++;
        }
        col->updateLayout();
        m_mainLayer->addChildAtPosition(col, Anchor::Center, {0.f, 5.f});

        auto hint = CCLabelBMFont::create("Style = apply to selection | Save = remember selection as pattern", "chatFont.fnt");
        hint->setScale(0.45f);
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

        auto win = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        auto spr = ButtonSprite::create("Deco");
        spr->setScale(0.6f);
        auto btn = CCMenuItemExt::createSpriteExtra(spr, [this](auto) {
            log::info("AutoDeco: button pressed");
            openDecoMenu(this);
        });
        menu->addChild(btn);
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
