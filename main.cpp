#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <random>
using namespace geode::prelude;

// ---------- Стили ----------
// ID объектов подставь/подтюнь под нужный вид. Это стартовый набор.
struct DecoRule { int id; float chance; float dx, dy; float scale; };
struct DecoStyle { const char* name; std::vector<DecoRule> top, bottom; };

static std::vector<DecoStyle> const& styles() {
    static std::vector<DecoStyle> s = {
        { "1.3",     // классика: простые шипы/цепи/кусты
          { {1734, 0.5f, 0, 15, 1.f} },   // сверху
          { {1735, 0.5f, 0,-15, 1.f} } }, // снизу
        { "Acheron", // тёмный, острые шипы, красные акценты
          { {1736, 0.7f, 0, 15, 1.2f}, {1737, 0.3f, 0, 30, 0.8f} },
          { {1736, 0.7f, 0,-15, 1.2f} } },
        { "Ад",      // плотный декор, много «огня»
          { {1738, 0.9f, 0, 15, 1.4f}, {1739, 0.5f, 0, 35, 1.f} },
          { {1738, 0.9f, 0,-15, 1.4f} } },
    };
    return s;
}

static void decorate(EditorUI* ui, DecoStyle const& st) {
    auto sel = ui->getSelectedObjects();
    if (!sel || sel->count() == 0) {
        FLAlertLayer::create("AutoDeco", "Сначала выдели зону (объекты).", "OK")->show();
        return;
    }
    static std::mt19937 rng{std::random_device{}()};
    std::uniform_real_distribution<float> dist(0.f, 1.f);
    auto lel = ui->m_editorLayer;

    for (auto obj : CCArrayExt<GameObject*>(sel)) {
        auto p = obj->getPosition();
        auto place = [&](DecoRule const& r, float side) {
            if (dist(rng) > r.chance) return;
            auto o = lel->createObject(r.id, p + CCPoint{r.dx, r.dy * side / std::abs(side)}, false);
            if (o) { o->setScale(r.scale); o->m_zOrder = -1; }
        };
        for (auto& r : st.top) place(r, 1.f);
        for (auto& r : st.bottom) place(r, -1.f);
    }
}

static bool g_popupOpen = false;

// ---------- Меню на F2 (Geode v5/v6: Popup не шаблонный) ----------
class DecoPopup : public geode::Popup {
protected:
    bool init(EditorUI* ui) {
        if (!Popup::init(200.f, 190.f)) return false;
        this->setTitle("Автодекор");

        auto menu = CCMenu::create();
        menu->setLayout(ColumnLayout::create()->setGap(8.f));
        int i = 0;
        for (auto& st : styles()) {
            auto btn = CCMenuItemExt::createSpriteExtra(
                ButtonSprite::create(st.name),
                [this, ui, i](auto) {
                    decorate(ui, styles()[i]);
                    this->onClose(nullptr);
                }
            );
            menu->addChild(btn);
            ++i;
        }
        menu->updateLayout();
        m_mainLayer->addChildAtPosition(menu, Anchor::Center);
        return true;
    }
public:
    ~DecoPopup() { g_popupOpen = false; }
    static DecoPopup* create(EditorUI* ui) {
        auto r = new DecoPopup();
        if (r->init(ui)) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};

// Открытие меню: кнопка "Deco" в редакторе (работает всегда) + F2 (если хук клавиш сработает).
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
