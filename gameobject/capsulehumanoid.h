#pragma once

#include "../system/commontypes.h"
#include "../system/collision.h"
#include "../utility/keyframemotion.h"

struct CharacterHitboxes {
    GM31::GE::Collision::BoundingSphere torso;
    GM31::GE::Collision::BoundingSphere head;
    GM31::GE::Collision::BoundingCapsule sword;
};

// The sword and collider offsets use gameplay units.
struct CharacterAttachments {
    static constexpr float DefaultTorsoRadius = 16;
    static constexpr float DefaultHeadRadius = 9;

    Matrix4x4 torso;
    Matrix4x4 head;
    Matrix4x4 sword;
    float torsoRadius = DefaultTorsoRadius;
    float headRadius = DefaultHeadRadius;

    CharacterHitboxes Hitboxes() const;
    void DrawSword() const;
};

void InitCharacterHitboxDrawer();
void DrawCharacterHitboxes(const CharacterHitboxes& bounds, bool attacking);

// Shared skeletal renderer; movement and physics are controlled by the caller.
class CapsuleHumanoid {
public:
    static Vector3 RestOffset(Motion::Joint joint);
    static void Draw(const Motion::Pose& pose, int selectedJoint, bool showSkeleton, bool showSword,
        const Matrix4x4& modelWorld = Matrix4x4::Identity);
    static CharacterAttachments Attachments(const Motion::Pose& pose, const Matrix4x4& modelWorld);
};
