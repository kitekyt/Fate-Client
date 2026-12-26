#include <Geode/Geode.hpp>
#include <Geode/loader/SettingV3.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/GameManager.hpp>
#include <Geode/modify/LevelPage.hpp>
#include <sstream>

using namespace geode::prelude;

static bool on(char const* key) { return Mod::get()->getSavedValue<bool>(key); }
static float speed() { return Mod::get()->getSavedValue<float>("speed", 1.f); }

static std::string font() {
    switch (Mod::get()->getSavedValue<int>("font")) {
        case 1: return "goldFont.fnt";
        case 2: return "rubik.fnt"_spr;
        case 3: return "pixel.fnt"_spr;
        default: return "bigFont.fnt";
    }
}

// ---------- Macro ----------
struct Input { int tick; bool down; int button; bool p1; };
static std::vector<Input> macro;
static size_t nextInput = 0;
static bool recording = false, playing = false;

static void macroReset(int tick) {
    nextInput = 0;
    if (recording) std::erase_if(macro, [tick](Input const& i) { return i.tick >= tick; });
}
static void macroSave() {
    std::ostringstream out;
    for (auto& i : macro) out << i.tick << ' ' << i.down << ' ' << i.button << ' ' << i.p1 << '\n';
    Mod::get()->setSavedValue("macro", out.str());
}
static void macroLoad() {
    std::istringstream in(Mod::get()->getSavedValue<std::string>("macro"));
    macro.clear();
    for (Input i; in >> i.tick >> i.down >> i.button >> i.p1;) macro.push_back(i);
}
static bool cheating() {
    return on("noclip") || on("hitboxes") || playing || speed() != 1.f;
}

// ---------- Theme ----------
static CCLayerGradient* gradient(CCSize size, GLubyte alpha) {
    auto g = CCLayerGradient::create({255, 105, 180, alpha}, {110, 40, 190, alpha});
    g->setContentSize(size);
    return g;
}
static CCNode* snow(CCSize size) {
    auto root = CCNode::create();
    for (int i = 0; i < 45; i++) {
        auto flake = CCDrawNode::create();
        flake->drawDot({0, 0}, 1.f + i % 3 * .6f, {1, 1, 1, .8f});
        float x = (i * 67 % 101) / 101.f * size.width;
        float y = (i * 37 % 97) / 97.f * size.height;
        float fall = 4.f + i % 5;
        flake->setPosition({x, y});
        flake->runAction(CCRepeatForever::create(CCSequence::create(
            CCMoveTo::create(fall * y / size.height, {x, 0}),
            CCPlace::create({x, size.height}),
            CCMoveTo::create(fall * (1 - y / size.height), {x, y}),
            nullptr)));
        root->addChild(flake);
    }
    return root;
}
static CCNode* cat() {
    auto d = CCDrawNode::create();
    ccColor4F orange{1.f, .55f, .1f, 1.f}, black{0, 0, 0, 1};
    for (float side : {-1.f, 1.f}) {
        CCPoint ear[3] = {{side * 11, 3}, {side * 10, 17}, {side * 2, 10}};
        d->drawPolygon(ear, 3, orange, 0.f, orange);
    }
    d->drawDot({0, 0}, 12, orange);
    d->drawDot({-4, 2}, 1.8f, black);
    d->drawDot({4, 2}, 1.8f, black);
    d->drawDot({0, -3}, 1.5f, {1, .4f, .6f, 1});
    for (float side : {-1.f, 1.f})
        for (float dy : {-2.f, -6.f})
            d->drawSegment({side * 5, -4}, {side * 17, dy}, .4f, black);
    return d;
}

// ---------- Menu ----------
struct Hack { int tab; char const* key; char const* name; };
static constexpr Hack HACKS[] = {
    {0, "noclip", "Noclip"}, {0, "no-death-effect", "No Death Effect"},
    {1, "icons", "Unlock Icons + Colors"}, {1, "levels", "Unlock Main Levels"},
    {2, "hitboxes", "Show Hitboxes"}, {2, "no-shake", "No Camera Shake"},
    {2, "status", "Cheat Indicator"},
    {4, "cats", "Cats"}, {4, "no-snow", "Disable Snow"},
};
static constexpr char const* TABS[] = {"Player", "Bypass", "Visual", "Macro", "Menu"};

class FateMenu : public Popup {
    int m_tab = 0;
    std::vector<CCNode*> m_items;

    void label(std::string const& text, CCPoint pos, float width) {
        auto l = CCLabelBMFont::create(text.c_str(), font().c_str());
        l->setAnchorPoint({0.f, .5f});
        l->limitLabelWidth(width, .5f, .1f);
        l->setPosition(pos);
        m_mainLayer->addChild(l, 1);
        m_items.push_back(l);
    }
    void button(char const* text, CCPoint pos, std::function<void()> action) {
        auto spr = ButtonSprite::create(text);
        spr->setScale(.6f);
        auto b = CCMenuItemExt::createSpriteExtra(spr, [action](auto) { action(); });
        b->setPosition(pos);
        m_buttonMenu->addChild(b);
        m_items.push_back(b);
    }
    // Rebuild next frame so a button is never deleted inside its own click.
    void refresh() {
        queueInMainThread([self = Ref(this)] { self->build(); });
    }
    void build() {
        for (auto node : m_items) node->removeFromParent();
        m_items.clear();

        auto decor = CCNode::create();
        m_mainLayer->addChild(decor, -1);
        m_items.push_back(decor);
        if (!on("no-snow")) decor->addChild(snow(m_size));
        if (on("cats")) {
            for (int i = 0; i < 12; i++) {
                auto c = cat();
                c->setPosition({i < 6 ? 35.f + i * 70 : 35.f + (i - 6) * 70,
                                i < 6 ? 22.f : 205.f});
                c->runAction(CCRepeatForever::create(CCSequence::create(
                    CCRotateTo::create(.5f + i % 3 * .2f, 12),
                    CCRotateTo::create(.5f + i % 3 * .2f, -12), nullptr)));
                decor->addChild(c);
            }
        }

        for (int t = 0; t < 5; t++)
            button(TABS[t], {50.f + t * 80, 232.f}, [this, t] { m_tab = t; refresh(); });

        float y = 180.f;
        for (auto const& hack : HACKS) {
            if (hack.tab != m_tab) continue;
            char const* key = hack.key;
            auto toggle = CCMenuItemExt::createTogglerWithStandardSprites(
                .7f, [this, key](CCMenuItemToggler* t) {
                    Mod::get()->setSavedValue(key, !t->isToggled());
                    if (std::string_view(key) == "cats" || std::string_view(key) == "no-snow") refresh();
                });
            toggle->toggle(on(key));
            toggle->setPosition({80.f, y});
            m_buttonMenu->addChild(toggle);
            m_items.push_back(toggle);
            label(hack.name, {105.f, y}, 240.f);
            y -= 32.f;
        }

        if (m_tab == 0) {
            label("Speed", {65.f, y}, 80.f);
            auto input = TextInput::create(100.f, "1.0");
            input->setCommonFilter(CommonFilter::Float);
            input->setString(fmt::format("{}", speed()));
            input->setCallback([](std::string const& text) {
                float v = numFromString<float>(text).unwrapOr(1.f);
                Mod::get()->setSavedValue("speed", std::isfinite(v) && v > 0 ? v : 1.f);
            });
            input->setPosition({200.f, y});
            m_mainLayer->addChild(input, 1);
            m_items.push_back(input);
        }
        if (m_tab == 3) {
            label(fmt::format("{} inputs, {}", macro.size(),
                recording ? "recording" : playing ? "playing" : "idle"), {105.f, 180.f}, 220.f);
            button("Record", {110.f, 135.f}, [this] { macro.clear(); recording = true; playing = false; refresh(); });
            button("Play", {210.f, 135.f}, [this] { playing = true; recording = false; nextInput = 0; refresh(); });
            button("Stop", {310.f, 135.f}, [this] { playing = recording = false; refresh(); });
            button("Save", {160.f, 90.f}, [] { macroSave(); });
            button("Load", {260.f, 90.f}, [this] { macroLoad(); refresh(); });
            label("Restart the level after Record or Play", {90.f, 55.f}, 240.f);
        }
        if (m_tab == 4) {
            button("Change Font", {210.f, 100.f}, [this] {
                Mod::get()->setSavedValue("font", (Mod::get()->getSavedValue<int>("font") + 1) % 4);
                refresh();
            });
            label("Fate", {180.f, 60.f}, 120.f);
        }
    }
    bool init() override {
        if (!Popup::init(420.f, 270.f)) return false;
        this->setTitle("Fate");
        m_bgSprite->setVisible(false);
        m_mainLayer->addChild(gradient(m_size, 245), -2);
        build();
        return true;
    }

public:
    static void open() {
        if (CCScene::get()->getChildByID("fate-menu"_spr)) return;
        auto popup = new FateMenu();
        if (popup->init()) {
            popup->autorelease();
            popup->setID("fate-menu"_spr);
            popup->show();
            return;
        }
        delete popup;
    }
};

$on_mod(Loaded) {
    listenForKeybindSettingPresses("open-menu",
        [](Keybind const&, bool down, bool repeat, double) {
            if (down && !repeat) FateMenu::open();
        });
}

// ---------- Open buttons ----------
static void addButton(CCNode* menu) {
    if (!menu) return;
    auto spr = CCSprite::create("fate-icon.png"_spr);
    menu->addChild(CCMenuItemExt::createSpriteExtra(
        spr, [](auto) { FateMenu::open(); }));
    menu->updateLayout();
}

class $modify(MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        addButton(this->getChildByID("bottom-menu"));
        auto size = CCDirector::get()->getWinSize();
        auto bg = this->getChildByID("main-menu-bg");
        int z = bg ? bg->getZOrder() : -1;
        this->addChild(gradient(size, 150), z);
        if (!on("no-snow")) this->addChild(snow(size), z);
        return true;
    }
};

class $modify(PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        addButton(this->getChildByID("right-button-menu"));
    }
};

// ---------- Hacks ----------
class $modify(CCScheduler) {
    void update(float dt) {
        CCScheduler::update(PlayLayer::get() ? dt * speed() : dt);
    }
};

class $modify(MenuPlayLayer, PlayLayer) {
    struct Fields {
        bool cheated = false;
        CCLabelBMFont* status = nullptr;
    };

    void resetLevel() {
        PlayLayer::resetLevel();
        m_fields->cheated = cheating();
        macroReset(m_gameState.m_currentProgress);
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (cheating()) m_fields->cheated = true;

        if (on("hitboxes") && m_debugDrawNode) {
            m_debugDrawNode->setVisible(true);
            this->updateDebugDraw();
        } else if (m_debugDrawNode && !m_isPracticeMode) {
            m_debugDrawNode->setVisible(false);
        }

        auto& label = m_fields->status;
        if (!label) {
            label = CCLabelBMFont::create("", font().c_str());
            label->setAnchorPoint({0.f, 1.f});
            label->setScale(0.35f);
            label->setPosition({5.f, CCDirector::get()->getWinSize().height - 5.f});
            this->addChild(label, 1000);
        }
        label->setVisible(on("status"));
        label->setString(m_fields->cheated ? "CHEATING (safe mode)" : "Legit");
        label->setColor(m_fields->cheated ? ccColor3B{255, 80, 80}
                                          : ccColor3B{80, 255, 80});
    }

    // Safe mode: cheated attempts are treated as test mode, so they don't save.
    void destroyPlayer(PlayerObject* player, GameObject* object) {
        // The anticheat spike must always go through.
        if (on("noclip") && object != m_anticheatSpike) {
            m_fields->cheated = true;
            return;
        }
        bool old = m_isTestMode;
        if (m_fields->cheated) m_isTestMode = true;
        PlayLayer::destroyPlayer(player, object);
        m_isTestMode = old;
    }

    void levelComplete() {
        bool old = m_isTestMode;
        if (m_fields->cheated || cheating()) m_isTestMode = true;
        PlayLayer::levelComplete();
        m_isTestMode = old;
    }
};

class $modify(PlayerObject) {
    void playDeathEffect() {
        if (!on("no-death-effect")) PlayerObject::playDeathEffect();
    }
};

class $modify(GJBaseGameLayer) {
    void shakeCamera(float duration, float strength, float interval) {
        if (!on("no-shake"))
            GJBaseGameLayer::shakeCamera(duration, strength, interval);
    }
};

class $modify(GJBaseGameLayer) {
    void handleButton(bool down, int button, bool p1) {
        GJBaseGameLayer::handleButton(down, button, p1);
        if (recording && PlayLayer::get())
            macro.push_back({static_cast<int>(m_gameState.m_currentProgress), down, button, p1});
    }
    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (playing && PlayLayer::get()) {
            while (nextInput < macro.size() && macro[nextInput].tick <= m_gameState.m_currentProgress) {
                auto i = macro[nextInput++];
                this->handleButton(i.down, i.button, i.p1);
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
};

class $modify(GameManager) {
    bool isIconUnlocked(int id, IconType type) {
        return on("icons") || GameManager::isIconUnlocked(id, type);
    }
    bool isColorUnlocked(int id, UnlockType type) {
        return on("icons") || GameManager::isColorUnlocked(id, type);
    }
};

class $modify(LevelPage) {
    void updateDynamicPage(GJGameLevel* level) {
        if (level && on("levels")) level->m_requiredCoins = 0;
        LevelPage::updateDynamicPage(level);
    }
};
