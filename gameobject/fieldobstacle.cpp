#include "fieldobstacle.h"

#include <algorithm>
#include <cmath>
#include "../system/BoxDrawer.h"
#include "../system/CylinderDrawer.h"

void FieldObstacle::Configure(Shape shape, const Vector3& size, const Vector3& base, float yaw) {
    m_shape = shape;
    m_size = size;
    m_srt.pos = base;
    m_srt.rot.y = yaw;
}

Vector3 FieldObstacle::ToLocal(const Vector3& point) const {
    return Vector3::TransformNormal(point - m_srt.pos, Matrix4x4::CreateRotationY(-m_srt.rot.y));
}

bool FieldObstacle::Supports(const Vector3& feet) const {
    const Vector3 local = ToLocal(feet);
    const float halfX = m_size.x * 0.5f;
    if (m_shape == Shape::Cylinder) return local.x * local.x + local.z * local.z <= halfX * halfX;
    return std::abs(local.x) <= halfX && std::abs(local.z) <= m_size.z * 0.5f;
}

Vector3 FieldObstacle::SideCorrection(const Vector3& feet, float radius, float height) const {
    constexpr float skin = 0.01f;
    if (feet.y >= Top() - skin || feet.y + height <= m_srt.pos.y) return {};
    const Vector3 local = ToLocal(feet);
    const float halfX = m_size.x * 0.5f;
    const float halfZ = m_size.z * 0.5f;
    Vector3 correction;
    if (m_shape == Shape::Cylinder) {
        const Vector3 delta(local.x, 0, local.z);
        const float distance = delta.Length();
        const float reach = halfX + radius;
        if (distance >= reach) return {};
        correction = distance > skin ? delta * ((reach + skin - distance) / distance)
                                     : Vector3(reach + skin, 0, 0);
    } else {
        const Vector3 delta(local.x - std::clamp(local.x, -halfX, halfX), 0,
            local.z - std::clamp(local.z, -halfZ, halfZ));
        const float distance = delta.Length();
        if (distance >= radius) return {};
        if (distance > 0) {
            correction = delta * ((radius + skin - distance) / distance);
        } else if (halfX - std::abs(local.x) < halfZ - std::abs(local.z)) {
            correction = Vector3(std::copysign(halfX + radius + skin, local.x) - local.x, 0, 0);
        } else {
            correction = Vector3(0, 0, std::copysign(halfZ + radius + skin, local.z) - local.z);
        }
    }
    return Vector3::TransformNormal(correction, Matrix4x4::CreateRotationY(m_srt.rot.y));
}

void FieldObstacle::draw(uint64_t) {
    const Color wall(0.59f, 0.58f, 0.54f, 1);
    const Color box(0.24f, 0.58f, 0.79f, 1);
    const Color cylinder(0.91f, 0.59f, 0.22f, 1);
    const Color color = m_hit ? Color(1, 0.29f, 0.20f, 1)
        : m_shape == Shape::Wall ? wall : m_shape == Shape::Box ? box : cylinder;
    if (m_shape == Shape::Cylinder) {
        CylinderDrawerDraw(m_size.x * 0.5f, m_size.y, color, m_srt.pos.x, m_srt.pos.y, m_srt.pos.z);
        return;
    }
    const Matrix4x4 rotation = Matrix4x4::CreateRotationY(m_srt.rot.y);
    const float cap = m_shape == Shape::Box ? 2.0f : 0.0f;
    const float body = m_size.y - cap;
    BoxDrawerDraw(Matrix4x4::CreateScale(m_size.x, body, m_size.z) * rotation
        * Matrix4x4::CreateTranslation(m_srt.pos + Vector3(0, body * 0.5f, 0)), color);
    if (m_shape == Shape::Box) {
        BoxDrawerDraw(Matrix4x4::CreateScale(m_size.x, cap, m_size.z) * rotation
            * Matrix4x4::CreateTranslation(m_srt.pos + Vector3(0, body + cap * 0.5f, 0)),
            m_hit ? color : Color(0.44f, 0.78f, 0.92f, 1));
    }
}
