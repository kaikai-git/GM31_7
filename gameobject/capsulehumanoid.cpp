#include "capsulehumanoid.h"

#include <array>
#include <cmath>
#include "../system/BoxDrawer.h"
#include "../system/CapsuleDrawer.h"
#include "../system/SphereDrawer.h"

namespace {
Microsoft::WRL::ComPtr<ID3D11DepthStencilState> hitboxDepthState;

using Motion::Joint;
struct Bone {
    int parent;
    Vector3 offset;
};
const std::array<Bone, Motion::JointCount> Bones = {{
    {-1, {0, 35, 0}}, {0, {0, 8, 0}}, {1, {0, 19, 0}}, {2, {0, 9, 0}},
    {1, {-13, 12, 0}}, {4, {-3, -12, 0}}, {5, {-1, -11, -1}},
    {1, {13, 12, 0}}, {7, {3, -12, 0}}, {8, {1, -11, -1}},
    {0, {-6, 0, 0}}, {10, {0, -14, 0}}, {11, {0, -14, 0}},
    {0, {6, 0, 0}}, {13, {0, -14, 0}}, {14, {0, -14, 0}}
}};

void DrawCapsuleBetween(const Vector3& start, const Vector3& end, float radius,
    const Color& color, const Matrix4x4& parent)
{
    Vector3 up = end - start;
    const float length = up.Length();
    if (length < 0.0001f) return;
    up /= length;
    const Vector3 reference = std::fabs(up.z) < 0.99f ? Vector3(0, 0, 1) : Vector3(1, 0, 0);
    Vector3 right = up.Cross(reference);
    right.Normalize();
    const Vector3 forward = right.Cross(up);
    const Vector3 center = (start + end) * 0.5f;
    Matrix4x4 local = Matrix4x4::Identity;
    local._11 = right.x; local._12 = right.y; local._13 = right.z;
    local._21 = up.x; local._22 = up.y; local._23 = up.z;
    local._31 = forward.x; local._32 = forward.y; local._33 = forward.z;
    local._41 = center.x; local._42 = center.y; local._43 = center.z;
    CapsuleDrawerDraw(radius, length, color, local * parent);
}
std::array<Matrix4x4, Motion::JointCount> JointTransforms(const Motion::Pose& pose, const Matrix4x4& modelWorld) {
    std::array<Matrix4x4, Motion::JointCount> world;
    constexpr float ToRadians = PI / 180.0f;
    for (std::size_t i = 0; i < world.size(); ++i) {
        const auto& angle = pose.rotationDegrees[i];
        Vector3 offset = Bones[i].offset;
        if (Bones[i].parent < 0) {
            offset += Vector3(pose.rootPosition.x, pose.rootPosition.y, pose.rootPosition.z);
        }
        world[i] = Matrix4x4::CreateFromYawPitchRoll(angle.y * ToRadians, angle.x * ToRadians, angle.z * ToRadians)
            * Matrix4x4::CreateTranslation(offset);
        if (Bones[i].parent >= 0) world[i] *= world[Bones[i].parent];
        else world[i] *= modelWorld;
    }
    return world;
}

CharacterAttachments AttachToJoints(const std::array<Matrix4x4, Motion::JointCount>& world) {
    return {Matrix4x4::CreateTranslation(0, 6, 0) * world[static_cast<std::size_t>(Joint::Spine)],
        Matrix4x4::CreateTranslation(0, 2, 0) * world[static_cast<std::size_t>(Joint::Head)],
        world[static_cast<std::size_t>(Joint::RightHand)]};
}
}

CharacterHitboxes CharacterAttachments::Hitboxes() const {
    return {{torso.Translation(), torsoRadius}, {head.Translation(), headRadius},
        {Vector3::Transform(Vector3(0, -1, -8), sword),
            Vector3::Transform(Vector3(0, -1, -40), sword), 2.8f}};
}

void CharacterAttachments::DrawSword() const {
    DrawCapsuleBetween({0, -1, 0}, {0, -1, -6}, 1.8f, Color(0.22f, 0.14f, 0.08f, 1), sword);
    BoxDrawerDraw(Matrix4x4::CreateScale(12, 2, 2)
        * Matrix4x4::CreateTranslation(0, -1, -7) * sword, Color(0.85f, 0.61f, 0.16f, 1));
    BoxDrawerDraw(Matrix4x4::CreateScale(2.5f, 1, 32)
        * Matrix4x4::CreateTranslation(0, -1, -24) * sword, Color(0.82f, 0.90f, 1, 1));
}

void InitCharacterHitboxDrawer() {
    D3D11_DEPTH_STENCIL_DESC depth{};
    depth.DepthEnable = TRUE;
    depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    Renderer::GetDevice()->CreateDepthStencilState(&depth, hitboxDepthState.ReleaseAndGetAddressOf());
}

void DrawCharacterHitboxes(const CharacterHitboxes& bounds, bool attacking) {
    auto* context = Renderer::GetDeviceContext();
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> previousDepth;
    UINT stencilReference = 0;
    context->OMGetDepthStencilState(previousDepth.GetAddressOf(), &stencilReference);
    if (hitboxDepthState) context->OMSetDepthStencilState(hitboxDepthState.Get(), 0);

    const auto& torso = bounds.torso;
    const auto& head = bounds.head;
    SphereDrawerDraw(Matrix4x4::CreateScale(torso.radius) * Matrix4x4::CreateTranslation(torso.center),
        Color(0.24f, 0.85f, 1, 0.46f));
    SphereDrawerDraw(Matrix4x4::CreateScale(head.radius) * Matrix4x4::CreateTranslation(head.center),
        Color(0.32f, 1, 0.57f, 0.46f));
    DrawCapsuleBetween(bounds.sword.startpoint, bounds.sword.endpoint, bounds.sword.radius,
        attacking ? Color(1, 0.32f, 0.14f, 0.84f) : Color(1, 0.86f, 0.24f, 0.68f), Matrix4x4::Identity);

    context->OMSetDepthStencilState(previousDepth.Get(), stencilReference);
}

CharacterAttachments CapsuleHumanoid::Attachments(const Motion::Pose& pose, const Matrix4x4& modelWorld) {
    return AttachToJoints(JointTransforms(pose, modelWorld));
}

Vector3 CapsuleHumanoid::RestOffset(Motion::Joint joint) {
    return Bones[static_cast<std::size_t>(joint)].offset;
}

void CapsuleHumanoid::Draw(const Motion::Pose& pose, int selectedJoint, bool showSkeleton, bool showSword,
    const Matrix4x4& modelWorld) {
    const auto world = JointTransforms(pose, modelWorld);
    const Color shirt(0.12f, 0.48f, 0.85f, 1);
    const Color trousers(0.13f, 0.19f, 0.30f, 1);
    const Color skin(1.0f, 0.76f, 0.55f, 1);
    const Color shoes(0.08f, 0.09f, 0.12f, 1);
    const auto part = [&](Joint joint, Vector3 start, Vector3 end, float radius, Color color) {
        const auto index = static_cast<std::size_t>(joint);
        if (selectedJoint == static_cast<int>(index)) color = Color(1.0f, 0.65f, 0.12f, 1);
        DrawCapsuleBetween(start, end, radius, color, world[index]);
    };
    part(Joint::Hips, {-6, 0, 0}, {6, 0, 0}, 7, trousers);
    part(Joint::Spine, {0, 0, 0}, {0, 12, 0}, 10, shirt);
    part(Joint::Neck, {0, 0, 0}, {0, 4, 0}, 3.5f, skin);
    part(Joint::Head, {0, 0, 0}, {0, 4, 0}, 8, skin);
    part(Joint::LeftUpperArm, {0, 0, 0}, Bones[5].offset, 3.5f, shirt);
    part(Joint::LeftForearm, {0, 0, 0}, Bones[6].offset, 3, skin);
    part(Joint::LeftHand, {0, 0, 0}, {0, -3, 0}, 3.5f, skin);
    part(Joint::RightUpperArm, {0, 0, 0}, Bones[8].offset, 3.5f, shirt);
    part(Joint::RightForearm, {0, 0, 0}, Bones[9].offset, 3, skin);
    part(Joint::RightHand, {0, 0, 0}, {0, -3, 0}, 3.5f, skin);
    part(Joint::LeftThigh, {0, 0, 0}, Bones[11].offset, 4.5f, trousers);
    part(Joint::LeftShin, {0, 0, 0}, Bones[12].offset, 4, trousers);
    part(Joint::LeftFoot, {0, -3, 1}, {0, -3, -6}, 4, shoes);
    part(Joint::RightThigh, {0, 0, 0}, Bones[14].offset, 4.5f, trousers);
    part(Joint::RightShin, {0, 0, 0}, Bones[15].offset, 4, trousers);
    part(Joint::RightFoot, {0, -3, 1}, {0, -3, -6}, 4, shoes);

    const auto& head = world[static_cast<std::size_t>(Joint::Head)];
    for (float side : {-1.0f, 1.0f}) {
        SphereDrawerDraw(Matrix4x4::CreateScale(1.2f)
            * Matrix4x4::CreateTranslation(side * 2.8f, 3, -7.4f) * head, Color(0.04f, 0.05f, 0.07f, 1));
    }
    DrawCapsuleBetween({0, -1, -7}, {0, -1, -9}, 1.5f, skin, head);

    if (showSword) AttachToJoints(world).DrawSword();
    if (showSkeleton) {
        Renderer::SetDepthEnable(false);
        for (std::size_t i = 0; i < world.size(); ++i) {
            const Color color = selectedJoint == static_cast<int>(i) ? Color(1, 0.3f, 0, 1) : Color(1, 1, 0.3f, 1);
            SphereDrawerDraw(Matrix4x4::CreateScale(1.8f)
                * Matrix4x4::CreateTranslation(world[i].Translation()), color);
            if (Bones[i].parent >= 0) {
                DrawCapsuleBetween(world[i].Translation(), world[Bones[i].parent].Translation(), 0.4f, color, Matrix4x4::Identity);
            }
        }
        Renderer::SetDepthEnable(true);
    }
}
