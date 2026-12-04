#pragma once

#include <memory>
#include <string>
#include "capsulehumanoid.h"
#include "../utility/charactermotion.h"

class PlayerModel {
public:
    PlayerModel();
    ~PlayerModel();

    void Reload();
    bool Loaded() const { return m_model != nullptr; }
    const std::string& Status() const { return m_status; }
    CharacterAttachments UpdatePose(const Motion::CharacterMotion& motion, const Matrix4x4& playerWorld);
    void Draw(const Motion::CharacterMotion& motion, const Matrix4x4& playerWorld);

private:
    struct Model;
    std::unique_ptr<Model> m_model;
    std::string m_status;
};
