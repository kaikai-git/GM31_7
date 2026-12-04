#pragma once

#include "gameobject.h"

class FieldObstacle : public gameobject {
public:
    enum class Shape { Wall, Box, Cylinder };

    explicit FieldObstacle(SceneBase* scene) : gameobject(scene) {}
    void init() override {}
    void update(uint64_t) override {}
    void draw(uint64_t) override;
    void dispose() override {}

    // The position is the center of the bottom face. For a cylinder, size.x is its diameter.
    void Configure(Shape shape, const Vector3& size, const Vector3& base, float yaw = 0);
    float Top() const { return m_srt.pos.y + m_size.y; }
    Shape Kind() const { return m_shape; }
    bool Supports(const Vector3& feet) const;
    Vector3 SideCorrection(const Vector3& feet, float radius, float height) const;
    void Highlight(bool hit) { m_hit = hit; }

private:
    Vector3 ToLocal(const Vector3& point) const;
    Shape m_shape = Shape::Box;
    Vector3 m_size{1, 1, 1};
    bool m_hit = false;
};
