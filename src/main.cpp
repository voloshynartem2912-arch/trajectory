// Show Trajectory, перенесено из Eclipse Menu (Eclipse Public License 2.0)
#include <Geode/Geode.hpp>
#include <Geode/modify/EffectGameObject.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/HardStreak.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/PlayLayer.hpp>

using namespace geode::prelude;

static bool trajEnabled() {
    return Mod::get()->getSettingValue<bool>("show-trajectory");
}
static int trajIterations() {
    return (int)Mod::get()->getSettingValue<int64_t>("iterations");
}
static bool fixEnabled() {
    return Mod::get()->getSettingValue<bool>("click-fix");
}
static int fixMaxShift() {
    return (int)Mod::get()->getSettingValue<int64_t>("max-shift");
}
static int fixLookahead() {
    return (int)Mod::get()->getSettingValue<int64_t>("lookahead");
}
static bool rescueEnabled() {
    return Mod::get()->getSettingValue<bool>("rescue");
}
static bool counterEnabled() {
    return Mod::get()->getSettingValue<bool>("show-counter");
}
static bool lateEnabled() {
    return Mod::get()->getSettingValue<bool>("late-fix");
}
static int lateMax() {
    return (int)Mod::get()->getSettingValue<int64_t>("late-max");
}
static int trajInterval() {
    return (int)Mod::get()->getSettingValue<int64_t>("update-interval");
}

class TrajectorySimulation {
    PlayerObject* m_player1 = nullptr;
    PlayerObject* m_player2 = nullptr;
    bool m_simulating = false;
    bool m_simulationDead = false;
    bool m_player1Pressed = false;
    bool m_player2Pressed = false;
    float m_frameDt = 1.f / 240.f;
    int m_frameCounter = 0;

    void drawRect(CCRect const& r, ccColor4F c) {
        CCPoint v[4] = {
            {r.getMinX(), r.getMinY()}, {r.getMinX(), r.getMaxY()},
            {r.getMaxX(), r.getMaxY()}, {r.getMaxX(), r.getMinY()}
        };
        getDrawNode()->drawPolygon(v, 4, {c.r, c.g, c.b, 0.f}, 0.25f, c);
    }

    void resetCollisionLog(PlayerObject* p) {
        p->m_collisionLogTop->removeAllObjects();
        p->m_collisionLogBottom->removeAllObjects();
        p->m_collisionLogLeft->removeAllObjects();
        p->m_collisionLogRight->removeAllObjects();
    }

    void iterate(PlayerObject* player, bool down, bool isPlayer2) {
        player->setVisible(false);
        m_simulationDead = false;
        bool actionDone = false;
        auto pl = PlayLayer::get();
        int iterations = trajIterations();

        CCPoint from = player->getPosition();
        auto color = down ? ccColor4F{0.f, 1.f, 0.1f, 1.f} : ccColor4F{1.f, 0.f, 0.1f, 1.f};
        for (int i = 0; i < iterations; i++) {
            resetCollisionLog(player);
            pl->checkCollisions(player, m_frameDt, false);
            if (m_simulationDead) break;

            bool pressed = isPlayer2 ? m_player2Pressed : m_player1Pressed;
            if (!actionDone && !pressed) {
                actionDone = true;
                down ? player->pushButton(PlayerButton::Jump)
                     : player->releaseButton(PlayerButton::Jump);
            }

            player->update(m_frameDt);
            // рисуем отрезок раз в 4 кадра: меньше вершин, меньше нагрузка
            if (i % 4 == 3) {
                getDrawNode()->drawSegment(from, player->getPosition(), 0.65f, color);
                from = player->getPosition();
            }
        }
        if (!from.equals(player->getPosition()))
            getDrawNode()->drawSegment(from, player->getPosition(), 0.65f, color);

        drawRect(player->getObjectRect(), {1.f, 0.f, 0.f, 1.f});
        drawRect(player->getObjectRect(0.25f, 0.25f), {0.f, 1.f, 0.f, 1.f});
    }

    void runFor(PlayerObject* ghost, PlayerObject* base, bool down) {
        if (!ghost || !base) return;
        bool isPlayer2 = base == PlayLayer::get()->m_player2;

        ghost->copyAttributes(base);
        ghost->m_gravityMod = base->m_gravityMod;

        if (isPlayer2 ? m_player2Pressed : m_player1Pressed) {
            down ? ghost->pushButton(PlayerButton::Jump)
                 : ghost->releaseButton(PlayerButton::Jump);
        }
        ghost->m_isOnGround = base->m_isOnGround;
        iterate(ghost, down, isPlayer2);
    }

    PlayerObject* createGhost() {
        auto pl = PlayLayer::get();
        auto p = PlayerObject::create(1, 1, pl, pl, true);
        p->setPosition({0, 105});
        p->setVisible(false);
        p->setID("trajectory-ghost"_spr);
        pl->m_objectLayer->addChild(p);
        return p;
    }

    // --- коррекция кликов ---
    bool m_pendingActive = false;
    bool m_pendingDown = false;
    int m_pendingSteps = 0;
    bool m_bypass = false;
    int m_rescueTick = 0;
    int m_releaseAfter = -1; // авто-отпускание после спасительного нажатия

    // счётчик на экране
    CCLabelBMFont* m_label = nullptr;
    int m_checks = 0, m_fixes = 0, m_lates = 0, m_saves = 0;

    void updateLabel() {
        if (!m_label) return;
        m_label->setVisible(counterEnabled());
        m_label->setString(fmt::format("checks {}  early {}  late {}  saves {}", m_checks, m_fixes, m_lates, m_saves).c_str());
    }

    void sendButton(bool down) {
        auto pl = PlayLayer::get();
        if (!pl) return;
        m_bypass = true;
        pl->handleButton(down, 1, true);
        m_bypass = false;
    }

    // подготовить призрака: скопировать состояние src и текущее состояние кнопки
    void prepGhost(PlayerObject* g, PlayerObject* src, bool pressed) {
        g->copyAttributes(src);
        g->m_gravityMod = src->m_gravityMod;
        pressed ? g->pushButton(PlayerButton::Jump) : g->releaseButton(PlayerButton::Jump);
        g->m_isOnGround = src->m_isOnGround;
        g->setVisible(false);
    }

    // прогнать призрака steps шагов; на шаге actionAt нажать/отпустить (-1 = не трогать)
    bool run(PlayerObject* g, int steps, int actionAt, bool down) {
        auto pl = PlayLayer::get();
        m_simulating = true;
        m_simulationDead = false;
        bool dead = false;
        for (int i = 0; i < steps; i++) {
            resetCollisionLog(g);
            pl->checkCollisions(g, m_frameDt, false);
            if (m_simulationDead) { dead = true; break; }
            if (i == actionAt) {
                down ? g->pushButton(PlayerButton::Jump) : g->releaseButton(PlayerButton::Jump);
            }
            g->update(m_frameDt);
        }
        m_simulating = false;
        return !dead;
    }

    // выживет ли игрок, если нажать/отпустить через shift шагов физики
    bool survives(PlayerObject* base, bool down, int shift, int steps) {
        if (!m_player1 || !base || !PlayLayer::get()) return true;
        prepGhost(m_player1, base, m_player1Pressed);
        return run(m_player1, steps, shift, down);
    }

    // --- откат для поздних кликов ---
    static constexpr int HISTORY = 12;
    std::vector<PlayerObject*> m_history;
    int m_histPos = 0;
    int m_histCount = 0;
    int m_stepsSinceInput = 1000;

    // найти момент в прошлом (1..N шагов назад), где этот клик спас бы.
    // результат остаётся в призраке m_player1
    bool findLateFix(bool down, int lookahead) {
        if ((int)m_history.size() != HISTORY || !m_player2) return false;
        int maxBack = std::min({lateMax(), m_histCount, m_stepsSinceInput, HISTORY});
        for (int j = 1; j <= maxBack; j++) {
            auto snap = m_history[(m_histPos - j + HISTORY) % HISTORY];
            prepGhost(m_player1, snap, m_player1Pressed);
            if (!run(m_player1, j, 0, down)) continue;           // умер бы во время перемотки
            prepGhost(m_player2, m_player1, down);
            if (!run(m_player2, lookahead, -1, down)) continue;   // всё равно умрёт дальше
            return true;
        }
        return false;
    }

public:
    // 0 = клик и так нормальный (или спасти нельзя), >0 = на сколько шагов задержать
    // >0 = задержать на столько шагов, 0 = пропустить как есть, -1 = поздний клик, откат найден
    int findShift(PlayerObject* base, bool down) {
        int steps = fixLookahead();
        m_checks++;
        int result = 0;
        if (!survives(base, down, 0, steps)) {
            int maxShift = fixMaxShift();
            for (int k = 1; k <= maxShift; k++) {
                if (survives(base, down, k, steps)) { result = k; m_fixes++; break; }
            }
            if (result == 0 && lateEnabled() && findLateFix(down, steps)) {
                result = -1;
                m_lates++;
            }
        }
        updateLabel();
        return result;
    }

    // перенести найденное «исправленное прошлое» на настоящего игрока
    void applyLateFix(PlayerObject* real) {
        bool visible = real->isVisible();
        real->copyAttributes(m_player1);
        real->setVisible(visible);
        real->m_gravityMod = m_player1->m_gravityMod;
        real->m_isOnGround = m_player1->m_isOnGround;
    }

    // запоминаем состояние перед каждым шагом
    void recordHistory(PlayerObject* real) {
        if ((int)m_history.size() != HISTORY) return;
        m_history[m_histPos]->copyAttributes(real);
        m_history[m_histPos]->m_gravityMod = real->m_gravityMod;
        m_history[m_histPos]->m_isOnGround = real->m_isOnGround;
        m_history[m_histPos]->setVisible(false);
        m_histPos = (m_histPos + 1) % HISTORY;
        if (m_histCount < HISTORY) m_histCount++;
        if (m_stepsSinceInput < 1000) m_stepsSinceInput++;
    }

    bool isBypassing() const { return m_bypass; }
    bool hasPending() const { return m_pendingActive; }

    void queue(bool down, int steps) {
        m_pendingActive = true;
        m_pendingDown = down;
        m_pendingSteps = steps;
    }

    void clearPending() { m_pendingActive = false; }

    // отправить отложенный клик в игру как обычный
    void applyPending() {
        auto pl = PlayLayer::get();
        if (!m_pendingActive || !pl) return;
        m_pendingActive = false;
        sendButton(m_pendingDown);
    }

    // жёсткий режим: если ты сейчас умрёшь, а смена нажатия спасает, мод жмёт сам
    void tryRescue() {
        auto pl = PlayLayer::get();
        if (!pl || !m_player1 || m_pendingActive) return;

        if (m_releaseAfter >= 0) {
            if (m_releaseAfter-- == 0 && m_player1Pressed) sendButton(false);
            return;
        }
        if (++m_rescueTick % 4 != 0) return;

        int steps = 40;
        bool cur = m_player1Pressed;
        if (survives(pl->m_player1, cur, -1, steps)) return;      // и так живёшь
        if (!survives(pl->m_player1, !cur, 0, steps)) return;     // не спасти
        sendButton(!cur);
        if (!cur) m_releaseAfter = 8;  // спасительный тап, а не вечное удержание
        m_saves++;
        updateLabel();
    }

    void onUserInput() { m_releaseAfter = -1; m_stepsSinceInput = 0; }

    // вызывается перед каждым шагом физики настоящего игрока
    void tickPending() {
        if (!m_pendingActive) return;
        if (m_pendingSteps <= 0) applyPending();
        else m_pendingSteps--;
    }

    void tickRescue() {
        if (rescueEnabled()) tryRescue();
    }

    CCDrawNode* getDrawNode() {
        static CCDrawNode* node = nullptr;
        if (!node) {
            node = CCDrawNode::create();
            node->retain();
            node->m_bUseArea = false;
            node->setID("trajectory-draw-node"_spr);
        }
        return node;
    }

    void init() {
        auto pl = PlayLayer::get();
        m_player1 = createGhost();
        m_player2 = createGhost();
        auto node = getDrawNode();
        node->removeFromParent();
        pl->m_debugDrawNode->getParent()->addChild(node);
        node->setZOrder(pl->m_debugDrawNode->getZOrder());
        node->clear();

        m_checks = m_fixes = m_lates = m_saves = 0;
        m_histPos = m_histCount = 0;
        m_stepsSinceInput = 1000;
        m_history.clear();
        for (int i = 0; i < HISTORY; i++) m_history.push_back(createGhost());
        m_releaseAfter = -1;
        auto win = CCDirector::get()->getWinSize();
        m_label = CCLabelBMFont::create("", "bigFont.fnt");
        m_label->setScale(0.3f);
        m_label->setAnchorPoint({0.f, 1.f});
        m_label->setPosition({6.f, win.height - 6.f});
        m_label->setOpacity(160);
        m_label->setID("trajectory-counter"_spr);
        pl->addChild(m_label, 1000);
        updateLabel();
    }

    void quit() {
        m_pendingActive = false;
        m_label = nullptr;
        m_history.clear();
        m_player1 = nullptr;
        m_player2 = nullptr;
    }

    bool isSimulating() const { return m_simulating; }

    bool isSimulationDead(PlayerObject* p) {
        if (m_simulating && (p == m_player1 || p == m_player2)) {
            m_simulationDead = true;
            return true;
        }
        return false;
    }

    void handleButton(bool down, bool player1) {
        (player1 ? m_player1Pressed : m_player2Pressed) = down;
    }

    void simulate() {
        auto pl = PlayLayer::get();
        if (!pl || !m_player1) return;

        auto node = getDrawNode();
        if (!trajEnabled()) { node->clear(); node->setVisible(false); return; }
        node->setVisible(true);

        // пересчитываем не каждый кадр, старая линия остаётся на экране
        int interval = trajInterval();
        if (interval > 1 && (m_frameCounter++ % interval) != 0) return;
        node->clear();

        m_simulating = true;
        runFor(m_player1, pl->m_player1, true);
        runFor(m_player2, pl->m_player1, false);
        if (pl->m_gameState.m_isDualMode) {
            runFor(m_player2, pl->m_player2, true);
            runFor(m_player1, pl->m_player2, false);
        }
        m_simulating = false;
    }

    void setFrameDelta(float dt) {
        auto pl = PlayLayer::get();
        if (pl && pl->m_gameState.m_timeWarp > 0.f)
            m_frameDt = dt / pl->m_gameState.m_timeWarp;
    }
};

static TrajectorySimulation s_sim;

class $modify(TrajPL, PlayLayer) {
    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        s_sim.init();
    }
    void destroyPlayer(PlayerObject* player, GameObject* obj) {
        if (obj != m_anticheatSpike && s_sim.isSimulationDead(player)) return;
        PlayLayer::destroyPlayer(player, obj);
    }
    void playEndAnimationToPos(CCPoint p) {
        if (s_sim.isSimulating()) return;
        PlayLayer::playEndAnimationToPos(p);
    }
    void onQuit() {
        PlayLayer::onQuit();
        s_sim.quit();
    }
    void resetLevel() {
        s_sim.clearPending();
        PlayLayer::resetLevel();
    }
};

class $modify(TrajLEL, LevelEditorLayer) {
    bool init(GJGameLevel* level, bool unk) {
        bool r = LevelEditorLayer::init(level, unk);
        s_sim.quit();
        return r;
    }
};

class $modify(TrajHS, HardStreak) {
    void addPoint(CCPoint p) {
        if (s_sim.isSimulating()) return;
        HardStreak::addPoint(p);
    }
};

class $modify(TrajEGO, EffectGameObject) {
    void triggerObject(GJBaseGameLayer* l, int id, std::vector<int> const* v) {
        if (s_sim.isSimulating()) return;
        EffectGameObject::triggerObject(l, id, v);
    }
};

class $modify(TrajGO, GameObject) {
    void playShineEffect() {
        if (s_sim.isSimulating()) return;
        GameObject::playShineEffect();
    }
};

class $modify(TrajPO, PlayerObject) {
    void playSpiderDashEffect(CCPoint from, CCPoint to) {
        if (s_sim.isSimulating()) return;
        PlayerObject::playSpiderDashEffect(from, to);
    }
    void incrementJumps() {
        if (s_sim.isSimulating()) return;
        PlayerObject::incrementJumps();
    }
    void update(float dt) {
        auto pl = PlayLayer::get();
        if (pl && this == pl->m_player1 && !s_sim.isSimulating()) {
            s_sim.tickPending();
            s_sim.tickRescue();
            s_sim.recordHistory(this);
        }
        PlayerObject::update(dt);
        if (PlayLayer::get() && !s_sim.isSimulating()) s_sim.setFrameDelta(dt);
    }
    void ringJump(RingObject* ring, bool p) {
        if (s_sim.isSimulating()) return;
        PlayerObject::ringJump(ring, p);
    }
};

class $modify(TrajBGL, GJBaseGameLayer) {
    bool canBeActivatedByPlayer(PlayerObject* p, EffectGameObject* o) {
        if (s_sim.isSimulating()) return false;
        return GJBaseGameLayer::canBeActivatedByPlayer(p, o);
    }
    void handleButton(bool down, int button, bool isPlayer1) {
        auto pl = PlayLayer::get();
        bool ours = pl && static_cast<GJBaseGameLayer*>(pl) == this;

        if (ours && button == 1 && isPlayer1 && !s_sim.isBypassing() && !s_sim.isSimulating()) {
            // новый клик пришёл, пока старый ещё ждёт: старый отдаём сразу
            if (s_sim.hasPending()) s_sim.applyPending();

            int shift = fixEnabled() ? s_sim.findShift(pl->m_player1, down) : 0;
            s_sim.onUserInput();

            if (shift > 0) {
                log::info("early {}: delayed by {} steps", down ? "press" : "release", shift);
                s_sim.queue(down, shift);
                return;
            }
            if (shift < 0) {
                log::info("late {}: rolled back", down ? "press" : "release");
                s_sim.handleButton(down, isPlayer1);
                GJBaseGameLayer::handleButton(down, button, isPlayer1);
                s_sim.applyLateFix(pl->m_player1);   // поверх: как будто нажал вовремя
                return;
            }
        }

        if (button == 1) s_sim.handleButton(down, isPlayer1);
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    void flipGravity(PlayerObject* p, bool a, bool b) {
        if (s_sim.isSimulating()) return;
        GJBaseGameLayer::flipGravity(p, a, b);
    }
    // во время симуляции не трогаем триггеры/порталы, только стены, шипы и склоны
    void collisionCheckObjects(PlayerObject* player, std::vector<GameObject*>* vec, int count, float dt) {
        if (s_sim.isSimulating()) {
            std::vector<GameObject*> solid;
            for (int i = 0; i < count; i++) {
                auto obj = vec->at(i);
                auto t = obj->m_objectType;
                if (t == GameObjectType::Solid || t == GameObjectType::Hazard ||
                    t == GameObjectType::AnimatedHazard || t == GameObjectType::Slope)
                    solid.push_back(obj);
            }
            GJBaseGameLayer::collisionCheckObjects(player, &solid, (int)solid.size(), dt);
            return;
        }
        GJBaseGameLayer::collisionCheckObjects(player, vec, count, dt);
    }
    void playerTouchedRing(PlayerObject* p, RingObject* r) {
        if (s_sim.isSimulating()) return;
        GJBaseGameLayer::playerTouchedRing(p, r);
    }
    void updateCamera(float dt) {
        s_sim.simulate();
        GJBaseGameLayer::updateCamera(dt);
    }
};
