#pragma once

#include <cstdint>
#include "gameobject.h"
#include "../system/IScene.h"
#include "../utility/charactermotion.h"
#include "playermodel.h"

class FieldObstacle;
class field;

class player : public gameobject {
public:
    // The humanoid stands on local Y=0.
    static constexpr float MODEL_HEIGHT = 83.0f;
    static constexpr float COLLISION_RADIUS = 20.0f;

    explicit player(SceneBase* scene) : gameobject(scene) {}

    void update(uint64_t delta) override;
    void draw(uint64_t delta) override;
    void init() override;
    void dispose() override;
    void Spawn(const Vector3& feet);
    const FieldObstacle* Support() const { return m_support; }
    const FieldObstacle* Contact() const { return m_contact; }
    void ReloadModel();
    const PlayerModel& Model() const { return m_model; }
    const CharacterHitboxes& Hitboxes() const { return m_hitboxes; }
    float getSpeed() const { return m_speed; }
    const Motion::CharacterMotion& animation() const { return m_motion; }
    const std::string& motionStatus() const { return m_motionStatus; }
    bool motionsLoaded() const { return m_motionsLoaded; }

private:
    void advanceMovement(float seconds, const field& terrain, Vector3 direction,
        const Motion::CharacterCommands& commands);
    void reloadMotions();
    void updateAttachments();
    Motion::CharacterMotion m_motion;
    PlayerModel m_model;
    CharacterAttachments m_attachments;
    CharacterHitboxes m_hitboxes{};
    std::string m_motionStatus;
    Vector3 m_velocity{};
    float m_targetYaw = PI;
    float m_speed = 0;
    bool m_motionsLoaded = false;
    const FieldObstacle* m_support = nullptr;
    const FieldObstacle* m_contact = nullptr;
};
