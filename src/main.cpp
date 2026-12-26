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
struct Theme { ccColor3B top, bottom; };
static constexpr Theme THEMES[] = {
    {{255, 70, 160}, {120, 40, 190}}, {{255, 120, 200}, {200, 60, 220}},
    {{160, 60, 255}, {50, 20, 120}}, {{235, 55, 105}, {110, 20, 70}},
};
static Theme theme() { return THEMES[Mod::get()->getSavedValue<int>("theme") % 4]; }
static CCLayerGradient* gradient(CCSize size, GLubyte alpha) {
    auto t = theme();
    auto g = CCLayerGradient::create({t.top.r, t.top.g, t.top.b, alpha},
                                     {t.bottom.r, t.bottom.g, t.bottom.b, alpha});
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
struct Row { std::string text; bool active; std::function<void()> action; };
static constexpr char const* TITLES[] = {"Player", "Bypass", "Visual", "Macro", "Menu"};

static int saved(char const* key) { return Mod::get()->getSavedValue<int>(key); }
static void cycle(char const* key, int count) {
    Mod::get()->setSavedValue(key, (saved(key) + 1) % count);
}
static void flip(char const* key) { Mod::get()->setSavedValue(key, !on(key)); }

class FateMenu : public Popup {
    std::vector<CCNode*> m_items;
    std::vector<CCNode*> m_columns[5];
    CCRect m_headers[5];
    int m_drag = -1;
    bool m_moved = false;
    CCPoint m_last, m_start;

    void refresh() {
        queueInMainThread([self = Ref(this)] { self->build(); });
    }
    Row toggle(char const* name, char const* key) {
        return {name, on(key), [key] { flip(key); }};
    }
    std::vector<Row> rows(int col) {
        switch (col) {
            case 0: return {toggle("Noclip", "noclip"), toggle("No Death Effect", "no-death-effect")};
            case 1: return {toggle("Unlock Icons", "icons"), toggle("Unlock Main Levels", "levels")};
            case 2: return {toggle("Show Hitboxes", "hitboxes"), toggle("No Camera Shake", "no-shake"),
                            toggle("Cheat Indicator", "status")};
            case 3: return {
                {fmt::format("Inputs: {}", macro.size()), false, [] {}},
                {"Record", recording, [] { macro.clear(); recording = true; playing = false; }},
                {"Play", playing, [] { playing = true; recording = false; nextInput = 0; }},
                {"Stop", false, [] { playing = recording = false; }},
                {"Save", false, [] { macroSave(); }},
                {"Load", false, [] { macroLoad(); }}};
            default: return {
                toggle("Cats", "cats"),
                {"Snow", !on("no-snow"), [] { flip("no-snow"); }},
                {fmt::format("Theme {}", saved("theme") + 1), false, [] { cycle("theme", 4); }},
                {fmt::format("Font {}", saved("font") + 1), false, [] { cycle("font", 4); }},
                {fmt::format("Size {}%", 100 - saved("size") * 10), false, [] { cycle("size", 3); }},
                {fmt::format("Dim {}", saved("dim") + 1), false, [] { cycle("dim", 3); }},
                {"Reset Layout", false, [] {
                    for (int i = 0; i < 5; i++) {
                        Mod::get()->setSavedValue(fmt::format("x{}", i), 0.f);
                        Mod::get()->setSavedValue(fmt::format("y{}", i), 0.f);
                        Mod::get()->setSavedValue(fmt::format("closed{}", i), false);
                    }
                }}};
        }
    }
    CCNode* bar(std::string const& text, float w, float h, ccColor4B color) {
        auto node = CCNode::create();
        node->setContentSize({w, h});
        auto back = CCLayerColor::create(color, w, h - .5f);
        node->addChild(back);
        auto l = CCLabelBMFont::create(text.c_str(), font().c_str());
        l->limitLabelWidth(w - 8, h / 45.f, .05f);
        l->setPosition({w / 2, h / 2});
        node->addChild(l);
        return node;
    }
    void build() {
        for (auto node : m_items) node->removeFromParent();
        m_items.clear();
        auto win = m_size;
        float s = std::min(1.f, win.width / 565.f) * (1.f - saved("size") * .1f);
        float w = 106 * s, h = 18 * s;

        auto decor = CCNode::create();
        m_mainLayer->addChild(decor, -1);
        m_items.push_back(decor);
        decor->addChild(gradient(win, 90 + saved("dim") * 70));
        if (!on("no-snow")) decor->addChild(snow(win));
        if (on("cats")) {
            for (int i = 0; i < 16; i++) {
                auto c = cat();
                c->setPosition({(i % 8 + .5f) * win.width / 8, i < 8 ? 25.f : 75.f});
                c->runAction(CCRepeatForever::create(CCSequence::create(
                    CCRotateTo::create(.5f + i % 3 * .2f, 12),
                    CCRotateTo::create(.5f + i % 3 * .2f, -12), nullptr)));
                decor->addChild(c);
            }
        }

        auto t = theme().top;
        ccColor4B accent{t.r, t.g, t.b, 255}, dark{30, 20, 40, 230};
        for (int col = 0; col < 5; col++) {
            auto& nodes = m_columns[col];
            nodes.clear();
            float x = 4 + col * (w + 4 * s) + Mod::get()->getSavedValue<float>(fmt::format("x{}", col));
            float top = win.height - 6 + Mod::get()->getSavedValue<float>(fmt::format("y{}", col));
            bool closed = Mod::get()->getSavedValue<bool>(fmt::format("closed{}", col));

            auto header = bar(TITLES[col], w, h, accent);
            header->setPosition({x, top - h});
            m_headers[col] = CCRect(x, top - h, w, h);
            m_mainLayer->addChild(header, 1);
            nodes.push_back(header);

            float y = top - h * 1.5f;
            if (!closed) {
                for (auto const& row : rows(col)) {
                    y -= (nodes.size() == 1 ? 0 : h);
                    auto action = row.action;
                    auto item = CCMenuItemExt::createSpriteExtra(
                        bar(row.text, w, h, row.active ? accent : dark),
                        [this, action](auto) { action(); refresh(); });
                    item->setPosition({x + w / 2, y});
                    m_buttonMenu->addChild(item);
                    nodes.push_back(item);
                }
                if (col == 0) {
                    y -= h * 1.2f;
                    auto input = TextInput::create(150.f, "Speed");
                    input->setCommonFilter(CommonFilter::Float);
                    input->setString(fmt::format("{}", speed()));
                    input->setCallback([](std::string const& text) {
                        float v = numFromString<float>(text).unwrapOr(1.f);
                        Mod::get()->setSavedValue("speed", std::isfinite(v) && v > 0 ? v : 1.f);
                    });
                    input->setScale(w / 160.f);
                    input->setPosition({x + w / 2, y});
                    m_mainLayer->addChild(input, 1);
                    nodes.push_back(input);
                }
            }
            for (auto node : nodes) m_items.push_back(node);
        }
    }
    // Drag a header to move its column, tap it to collapse.
    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        m_last = m_start = m_mainLayer->convertTouchToNodeSpace(touch);
        m_drag = -1;
        m_moved = false;
        for (int i = 0; i < 5; i++)
            if (m_headers[i].containsPoint(m_start)) m_drag = i;
        return true;
    }
    void ccTouchMoved(CCTouch* touch, CCEvent*) override {
        if (m_drag < 0) return;
        auto pos = m_mainLayer->convertTouchToNodeSpace(touch);
        auto delta = pos - m_last;
        m_last = pos;
        if (pos.getDistance(m_start) > 4) m_moved = true;
        for (auto node : m_columns[m_drag]) node->setPosition(node->getPosition() + delta);
    }
    void ccTouchEnded(CCTouch*, CCEvent*) override {
        if (m_drag < 0) return;
        if (m_moved) {
            auto kx = fmt::format("x{}", m_drag), ky = fmt::format("y{}", m_drag);
            auto d = m_last - m_start;
            Mod::get()->setSavedValue(kx, Mod::get()->getSavedValue<float>(kx) + d.x);
            Mod::get()->setSavedValue(ky, Mod::get()->getSavedValue<float>(ky) + d.y);
        } else {
            auto key = fmt::format("closed{}", m_drag);
            Mod::get()->setSavedValue(key, !Mod::get()->getSavedValue<bool>(key));
        }
        m_drag = -1;
        refresh();
    }
    bool init() override {
        auto win = CCDirector::get()->getWinSize();
        if (!Popup::init(win.width, win.height)) return false;
        m_bgSprite->setVisible(false);
        m_closeBtn->setPosition({18.f, 18.f});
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
