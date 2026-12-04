#include "player.h"
#include "field.h"
#include "fieldobstacle.h"
#include <algorithm>
#include <cmath>
#include "../Application.h"
#include "../system/Inputmanager.h"
#include "../system/imgui/imgui.h"

void player::init() {
    Spawn({});
    reloadMotions();
    ReloadModel();
}

void player::Spawn(const Vector3& feet) {
    m_srt = {};
    m_srt.pos = feet;
    m_srt.rot.y = PI;
    m_targetYaw = PI;
    m_velocity = {};
    m_speed = 0;
    m_support = m_contact = nullptr;
    m_motion.Reset(feet.y);
    updateAttachments();
}

void player::ReloadModel() {
    m_model.Reload();
    updateAttachments();
}

void player::updateAttachments() {
    m_attachments = m_model.UpdatePose(m_motion, m_srt.GetMatrix());
    m_hitboxes = m_attachments.Hitboxes();
}

void player::reloadMotions() {
    std::string error;
    m_motionsLoaded = m_motion.LoadClips("assets/motion/keyframes", error);
    m_motionStatus = m_motionsLoaded ? "Loaded 4 .gmotion files" : "Using previous/default clips: " + error;
}

void player::update(uint64_t delta) {
    const float seconds = std::min(static_cast<float>(delta) / 1000000.0f, 0.05f);
    if (seconds <= 0) return;
    field* terrain = m_ownerscene->GetGameObject<field>();
    Camera* camera = m_ownerscene->getcamera();
    if (!terrain || !camera) return;
    auto& input = CInputManager::GetInstance();
    const bool hasFocus = GetForegroundWindow() == Application::GetWindow();
    const bool captured = ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureKeyboard;
    const bool acceptInput = hasFocus && !captured;

    const Matrix4x4 view = camera->GetViewMatrix();
    Vector3 forward(view._13, 0, view._33);
    Vector3 right(view._11, 0, view._31);
    if (forward.LengthSquared() < 0.0001f) forward = Vector3(0, 0, 1);
    if (right.LengthSquared() < 0.0001f) right = Vector3(1, 0, 0);
    forward.Normalize();
    right.Normalize();
    Vector3 direction{};
    Motion::CharacterCommands commands;
    if (acceptInput) {
        if (input.IsKeyPressed(DIK_W)) direction += forward;
        if (input.IsKeyPressed(DIK_S)) direction -= forward;
        if (input.IsKeyPressed(DIK_D)) direction += right;
        if (input.IsKeyPressed(DIK_A)) direction -= right;
        commands.jump = input.IsKeyTriggered(DIK_SPACE);
        commands.horizontalSlash = input.IsKeyTriggered(DIK_J);
        commands.verticalSlash = input.IsKeyTriggered(DIK_K);
        if (input.IsKeyTriggered(DIK_R)) {
            if (m_motion.CanReload()) reloadMotions();
            else m_motionStatus = "Finish the current jump/attack before reloading.";
        }
    }
    advanceMovement(seconds, *terrain, direction, commands);
}

void player::advanceMovement(float seconds, const field& terrain, Vector3 direction,
    const Motion::CharacterCommands& commands) {
    if (direction.LengthSquared() > 0.0001f) {
        direction.Normalize();
        m_targetYaw = std::atan2(-direction.x, -direction.z);
    }
    const float blend = 1 - std::exp(-12 * seconds);
    m_velocity = Vector3::Lerp(m_velocity, direction * Motion::CharacterMotion::WalkSpeed, blend);
    if (m_velocity.LengthSquared() < 0.01f) m_velocity = {};
    m_srt.rot.y += std::remainder(m_targetYaw - m_srt.rot.y, 2 * PI) * blend;
    m_srt.rot.y = std::remainder(m_srt.rot.y, 2 * PI);

    const Vector3 previous = m_srt.pos;
    Vector3 next = previous + m_velocity * seconds;
    const float limitX = std::max(terrain.GetSizeX() * 0.5f - COLLISION_RADIUS, 0.0f);
    const float limitZ = std::max(terrain.GetSizeZ() * 0.5f - COLLISION_RADIUS, 0.0f);
    next.x = std::clamp(next.x, -limitX, limitX);
    next.z = std::clamp(next.z, -limitZ, limitZ);
    const auto obstacles = m_ownerscene->GetGameObjects<FieldObstacle>();
    m_contact = nullptr;
    for (auto* obstacle : obstacles) obstacle->Highlight(false);
    bool corrected = false;
    for (int iteration = 0; iteration < 6; ++iteration) {
        corrected = false;
        for (auto* obstacle : obstacles) {
            const Vector3 correction = obstacle->SideCorrection(next, COLLISION_RADIUS, MODEL_HEIGHT);
            if (correction.LengthSquared() == 0) continue;
            next += correction;
            obstacle->Highlight(true);
            m_contact = obstacle;
            corrected = true;
        }
        if (!corrected) break;
    }
    if (corrected || std::fabs(next.x) > limitX || std::fabs(next.z) > limitZ) next = previous;

    float floor = terrain.GetHeight2(next);
    const FieldObstacle* support = nullptr;
    for (const auto* obstacle : obstacles) {
        const float top = obstacle->Top();
        if (top > floor && top <= previous.y + 0.01f && obstacle->Supports(next)) {
            floor = top;
            support = obstacle;
        }
    }
    const Vector3 traveled = next - previous;
    m_speed = traveled.Length() / seconds;
    m_velocity = Vector3(traveled.x / seconds, 0, traveled.z / seconds);
    m_srt.pos.x = next.x;
    m_srt.pos.z = next.z;
    const bool followTerrain = !m_support && !support;
    m_motion.Update(seconds, floor, m_speed, commands, followTerrain);
    m_srt.pos.y = m_motion.Height();
    m_support = m_motion.Grounded() ? support : nullptr;
    updateAttachments();
}

void player::draw(uint64_t /*delta*/) {
    m_model.Draw(m_motion, m_srt.GetMatrix());
    m_attachments.DrawSword();
}

void player::dispose() {}
