#include "playermodel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include "../system/BoneCombMatrix.h"
#include "../system/CMaterial.h"
#include "../system/CMeshRenderer.h"
#include "../system/CShader.h"
#include "../system/CTexture.h"
#include "../system/utility.h"
#include "player.h"

namespace {
constexpr int NoParent = -1;
enum ClipSlot { Walk, Jump, Horizontal, Vertical, ClipCount };
enum SocketSlot { Torso, Head, Hand, SocketCount };
constexpr char Folder[] = "assets/model/player";
constexpr float Radians = PI / 180.0f;

// The names after the optional Mixamo namespace, in .gmotion joint order.
constexpr std::array<std::string_view, Motion::JointCount> MixamoJoints{
    "Hips", "Spine", "Neck", "Head",
    "LeftArm", "LeftForeArm", "LeftHand", "RightArm", "RightForeArm", "RightHand",
    "LeftUpLeg", "LeftLeg", "LeftFoot", "RightUpLeg", "RightLeg", "RightFoot"
};

struct Settings {
    std::array<std::string, ClipCount> clips{"Walk", "Jump", "Slash", "Slash"};
    std::array<std::string, SocketCount> sockets{"Spine", "Head", "RightHand"};
    std::array<Vector3, SocketCount> offsets{};
    Vector3 swordRotation{};
    float yaw = 0;
    float torsoRadius = CharacterAttachments::DefaultTorsoRadius;
    float headRadius = CharacterAttachments::DefaultHeadRadius;
    bool useGameMotion = false;
};

Settings LoadSettings(const std::filesystem::path& path) {
    Settings settings;
    if (!std::filesystem::exists(path)) return settings;
    std::ifstream file(path);
    if (!file) throw std::runtime_error("Cannot read player.cfg");
    std::string line;
    unsigned int lineNumber = 0;
    while (std::getline(file, line)) {
        ++lineNumber;
        std::istringstream row(line);
        std::string key;
        if (!(row >> key) || key.starts_with('#')) continue;
        if (key == "motion_source") {
            std::string source;
            row >> source;
            if (source != "embedded" && source != "gmotion") row.setstate(std::ios::failbit);
            settings.useGameMotion = source == "gmotion";
        } else if (key == "walk") row >> std::quoted(settings.clips[Walk]);
        else if (key == "jump") row >> std::quoted(settings.clips[Jump]);
        else if (key == "horizontal_slash") row >> std::quoted(settings.clips[Horizontal]);
        else if (key == "vertical_slash") row >> std::quoted(settings.clips[Vertical]);
        else if (key == "torso") row >> std::quoted(settings.sockets[Torso]);
        else if (key == "head") row >> std::quoted(settings.sockets[Head]);
        else if (key == "hand") row >> std::quoted(settings.sockets[Hand]);
        else if (key == "yaw") row >> settings.yaw;
        else if (key == "torso_radius") row >> settings.torsoRadius;
        else if (key == "head_radius") row >> settings.headRadius;
        else {
            Vector3* vector = nullptr;
            if (key == "torso_offset") vector = &settings.offsets[Torso];
            else if (key == "head_offset") vector = &settings.offsets[Head];
            else if (key == "sword_offset") vector = &settings.offsets[Hand];
            else if (key == "sword_rotation") vector = &settings.swordRotation;
            if (vector) row >> vector->x >> vector->y >> vector->z;
            else row.setstate(std::ios::failbit);
        }
        if (!row) throw std::runtime_error("Invalid player.cfg line " + std::to_string(lineNumber));
        row >> std::ws;
        if (!row.eof() && row.peek() != '#') {
            throw std::runtime_error("Unexpected value in player.cfg line " + std::to_string(lineNumber));
        }
    }
    if (!(std::isfinite(settings.torsoRadius) && settings.torsoRadius > 0
        && std::isfinite(settings.headRadius) && settings.headRadius > 0)) {
        throw std::runtime_error("Hitbox radii must be positive");
    }
    return settings;
}

Vector3 ToVector(const aiVector3D& value) {
    return {value.x, value.y, value.z};
}

Matrix4x4 RotationOf(Matrix4x4 matrix) {
    Vector3 scale, position;
    Quaternion rotation;
    if (!matrix.Decompose(scale, rotation, position)) {
        throw std::runtime_error("Cannot determine Mixamo bone orientation");
    }
    return Matrix4x4::CreateFromQuaternion(rotation);
}

Matrix4x4 RotationBetween(Vector3 from, Vector3 to) {
    from.Normalize();
    to.Normalize();
    Vector3 axis = from.Cross(to);
    const float sine = axis.Length();
    const float cosine = from.Dot(to);
    if (sine > 0.0001f) return Matrix4x4::CreateFromAxisAngle(axis / sine, std::atan2(sine, cosine));
    if (cosine >= 0) return Matrix4x4::Identity;
    axis = from.Cross(std::abs(from.x) < 0.9f ? Vector3::UnitX : Vector3::UnitY);
    axis.Normalize();
    return Matrix4x4::CreateFromAxisAngle(axis, PI);
}

template <typename Key, typename Value, typename Interpolate>
Value Sample(const Key* keys, unsigned int count, double time, Value fallback, Interpolate interpolate) {
    if (count == 0) return fallback;
    const Key* next = std::upper_bound(keys, keys + count, time,
        [](double t, const Key& key) { return t < key.mTime; });
    if (next == keys) return next->mValue;
    if (next == keys + count) return (next - 1)->mValue;
    const Key& previous = *(next - 1);
    const float fraction = static_cast<float>((time - previous.mTime) / (next->mTime - previous.mTime));
    return interpolate(previous.mValue, next->mValue, fraction);
}

class MeshData : public CMesh {
public:
    MeshData(std::vector<VERTEX_3D> vertices, std::vector<unsigned int> indices) {
        m_vertices = std::move(vertices);
        m_indices = std::move(indices);
    }
};

struct HeightBounds {
    float bottom = (std::numeric_limits<float>::max)();
    float top = -(std::numeric_limits<float>::max)();
    bool skinned = false;
};
}

struct PlayerModel::Model {
    struct Node {
        int parent;
        Matrix4x4 bindWorld;
        Matrix4x4 world;
        aiVector3D scale, position;
        aiQuaternion rotation;
        Matrix4x4 restRotation;
        Matrix4x4 motionBasis;
        int motionJoint = NoParent;
        bool upperBody = false;
    };
    struct Bone {
        int node;
        Matrix4x4 inverseBind;
    };
    struct Mesh {
        std::vector<Bone> bones;
        CMeshRenderer renderer;
        CMaterial material;
        CTexture texture;
        bool textured = false;
    };
    struct Clip {
        const aiAnimation* animation = nullptr;
        std::vector<const aiNodeAnim*> channels;
    };

    Assimp::Importer importer;
    std::vector<Node> nodes;
    std::unordered_map<std::string, int> names;
    std::vector<std::pair<unsigned int, int>> meshNodes;
    std::vector<std::unique_ptr<Mesh>> meshes;
    std::array<int, SocketCount> sockets{};
    std::array<Clip, ClipCount> clips;
    std::array<Matrix4x4, SocketCount> socketAlignment;
    Settings settings;
    Matrix4x4 normalize;
    Matrix4x4 facing;
    Matrix4x4 hipsOffsetBasis;
    BoneCombMatrix palette;
    CShader shader;

    void AddNodes(const aiNode& source, int parent);
    void AddMesh(const aiScene& scene, const aiMesh& source, int meshNode, HeightBounds& bounds);
    void Load(const std::filesystem::path& folder);
    void LoadEmbeddedClips(const aiScene& scene);
    void LoadGameMotionRig();
    void ApplyGameMotion(const Motion::Pose& pose);
    void ApplyEmbeddedMotion(const Motion::CharacterMotion& motion);
    CharacterAttachments UpdatePose(const Motion::CharacterMotion& motion, const Matrix4x4& playerWorld);
    void Draw(const Matrix4x4& playerWorld);
};

void PlayerModel::Model::AddNodes(const aiNode& source, int parent) {
    const int index = static_cast<int>(nodes.size());
    names.try_emplace(source.mName.C_Str(), index);
    Node node{};
    node.parent = parent;
    node.bindWorld = utility::aiMtxToDxMtx(source.mTransformation);
    if (parent != NoParent) node.bindWorld *= nodes[parent].bindWorld;
    node.world = node.bindWorld;
    source.mTransformation.Decompose(node.scale, node.rotation, node.position);
    nodes.push_back(node);
    for (unsigned int i = 0; i < source.mNumMeshes; ++i) meshNodes.emplace_back(source.mMeshes[i], index);
    for (unsigned int i = 0; i < source.mNumChildren; ++i) AddNodes(*source.mChildren[i], index);
}

void PlayerModel::Model::AddMesh(const aiScene& scene, const aiMesh& source, int meshNode, HeightBounds& bounds) {
    std::vector<unsigned int> indices;
    for (unsigned int i = 0; i < source.mNumFaces; ++i) {
        const aiFace& face = source.mFaces[i];
        if (face.mNumIndices == 3) indices.insert(indices.end(), face.mIndices, face.mIndices + 3);
    }
    if (indices.empty()) return;
    if (source.mNumBones >= MAX_BONE) throw std::runtime_error("A mesh exceeds 399 skin bones");

    auto mesh = std::make_unique<Mesh>();
    mesh->bones.push_back({meshNode, Matrix4x4::Identity}); // A rigid mesh or an unweighted vertex.
    std::vector<VERTEX_3D> vertices(source.mNumVertices);
    for (unsigned int i = 0; i < source.mNumVertices; ++i) {
        auto& vertex = vertices[i];
        vertex.Position = ToVector(source.mVertices[i]);
        vertex.Normal = source.HasNormals() ? ToVector(source.mNormals[i]) : Vector3(0, 1, 0);
        if (source.HasVertexColors(0)) {
            const aiColor4D& color = source.mColors[0][i];
            vertex.Diffuse = Color(color.r, color.g, color.b, color.a);
        } else {
            vertex.Diffuse = Color(1, 1, 1, 1);
        }
        if (source.HasTextureCoords(0)) vertex.TexCoord = {source.mTextureCoords[0][i].x, source.mTextureCoords[0][i].y};
    }
    for (unsigned int i = 0; i < source.mNumBones; ++i) {
        const aiBone& bone = *source.mBones[i];
        const auto node = names.find(bone.mName.C_Str());
        if (node == names.end()) throw std::runtime_error("A skin bone has no matching node");
        mesh->bones.push_back({node->second, utility::aiMtxToDxMtx(bone.mOffsetMatrix)});
        for (unsigned int j = 0; j < bone.mNumWeights; ++j) {
            const aiVertexWeight& weight = bone.mWeights[j];
            auto& vertex = vertices[weight.mVertexId];
            if (vertex.bonecnt == 4) throw std::runtime_error("A vertex exceeds four skin weights");
            vertex.BoneIndex[vertex.bonecnt] = static_cast<int>(i + 1);
            vertex.BoneWeight[vertex.bonecnt++] = weight.mWeight;
        }
    }
    // A skinned GLB can bake the mesh transform into inverse-bind matrices.
    // Measure the bind pose with the same palette used for drawing.
    std::vector<Matrix4x4> bindPalette;
    bindPalette.reserve(mesh->bones.size());
    for (const Bone& bone : mesh->bones) {
        bindPalette.push_back(bone.inverseBind * nodes[bone.node].bindWorld);
    }
    bounds.skinned |= source.HasBones();
    for (auto& vertex : vertices) {
        float weightSum = 0;
        for (float weight : vertex.BoneWeight) weightSum += weight;
        if (weightSum > 0) {
            for (float& weight : vertex.BoneWeight) weight /= weightSum;
        } else {
            vertex.BoneIndex[0] = 0;
            vertex.BoneWeight[0] = 1;
        }
        float bindHeight = 0;
        for (int i = 0; i < 4; ++i) {
            if (vertex.BoneWeight[i] > 0) {
                bindHeight += Vector3::Transform(vertex.Position, bindPalette[vertex.BoneIndex[i]]).y
                    * vertex.BoneWeight[i];
            }
        }
        bounds.bottom = (std::min)(bounds.bottom, bindHeight);
        bounds.top = (std::max)(bounds.top, bindHeight);
    }

    const aiMaterial& sourceMaterial = *scene.mMaterials[source.mMaterialIndex];
    aiColor4D base(1, 1, 1, 1);
    if (sourceMaterial.Get(AI_MATKEY_BASE_COLOR, base) != AI_SUCCESS) {
        sourceMaterial.Get(AI_MATKEY_COLOR_DIFFUSE, base);
    }
    aiString textureName;
    if (sourceMaterial.GetTexture(aiTextureType_BASE_COLOR, 0, &textureName) != AI_SUCCESS) {
        sourceMaterial.GetTexture(aiTextureType_DIFFUSE, 0, &textureName);
    }
    if (const aiTexture* image = textureName.length > 0 ? scene.GetEmbeddedTexture(textureName.C_Str()) : nullptr;
        image && image->mHeight == 0 && image->mWidth <= static_cast<unsigned int>((std::numeric_limits<int>::max)())) {
        mesh->textured = mesh->texture.LoadFromFemory(reinterpret_cast<const unsigned char*>(image->pcData),
            static_cast<int>(image->mWidth));
    }
    MATERIAL material{};
    material.Ambient = Color(0.9f, 0.9f, 0.9f, 1);
    material.Diffuse = Color(base.r, base.g, base.b, base.a);
    material.TextureEnable = mesh->textured;
    if (!mesh->material.Create(material)) throw std::runtime_error("Cannot create player material");
    MeshData data(std::move(vertices), std::move(indices));
    mesh->renderer.Init(data);
    meshes.push_back(std::move(mesh));
}

void PlayerModel::Model::Load(const std::filesystem::path& folder) {
    settings = LoadSettings(folder / "player.cfg");
    const std::string file = (folder / "player.glb").string();
    const aiScene* scene = importer.ReadFile(file, aiProcess_ConvertToLeftHanded | aiProcess_Triangulate
        | aiProcess_GenSmoothNormals | aiProcess_LimitBoneWeights | aiProcess_ValidateDataStructure);
    if (!scene || !scene->mRootNode) throw std::runtime_error(importer.GetErrorString());

    AddNodes(*scene->mRootNode, NoParent);
    for (std::size_t i = 0; i < sockets.size(); ++i) {
        const auto found = names.find(settings.sockets[i]);
        if (found == names.end()) throw std::runtime_error("Node missing: " + settings.sockets[i]);
        sockets[i] = found->second;
    }
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        Node& node = nodes[i];
        node.upperBody = i == static_cast<std::size_t>(sockets[Torso])
            || (node.parent != NoParent && nodes[node.parent].upperBody);
    }
    if (!nodes[sockets[Head]].upperBody || !nodes[sockets[Hand]].upperBody) {
        throw std::runtime_error("Head and hand must descend from the torso node");
    }
    HeightBounds bounds;
    for (const auto& [index, node] : meshNodes) {
        AddMesh(*scene, *scene->mMeshes[index], node, bounds);
    }
    const float height = bounds.top - bounds.bottom;
    if (!bounds.skinned || !std::isfinite(height) || height <= 0) {
        throw std::runtime_error("The GLB needs a skinned humanoid with nonzero height");
    }
    const float scale = player::MODEL_HEIGHT / height;
    facing = Matrix4x4::CreateRotationY(settings.yaw * Radians);
    normalize = Matrix4x4::CreateTranslation(0, -bounds.bottom, 0) * Matrix4x4::CreateScale(scale) * facing;
    if (settings.useGameMotion) LoadGameMotionRig();
    else LoadEmbeddedClips(*scene);
    for (std::size_t i = 0; i < sockets.size(); ++i) {
        Vector3 bindScale, translation;
        Quaternion rotation;
        if (!nodes[sockets[i]].world.Decompose(bindScale, rotation, translation)) {
            throw std::runtime_error("Cannot determine socket orientation: " + settings.sockets[i]);
        }
        socketAlignment[i] = facing.Transpose() * Matrix4x4::CreateFromQuaternion(rotation).Transpose();
    }
    if (meshes.empty() || !palette.Create()) throw std::runtime_error("Cannot create player mesh");
    shader.Create("shader/vertexLightingOneSkinVS.hlsl", "shader/vertexLightingPS.hlsl");
}

void PlayerModel::Model::LoadEmbeddedClips(const aiScene& scene) {
    for (std::size_t i = 0; i < clips.size(); ++i) {
        Clip& clip = clips[i];
        std::string namesFound;
        for (unsigned int j = 0; j < scene.mNumAnimations; ++j) {
            const aiAnimation* animation = scene.mAnimations[j];
            if (settings.clips[i] == animation->mName.C_Str()) clip.animation = animation;
            if (!namesFound.empty()) namesFound += ", ";
            namesFound += animation->mName.C_Str();
        }
        if (!clip.animation || clip.animation->mDuration <= 0) {
            throw std::runtime_error("Clip missing or empty: " + settings.clips[i] + " (" + namesFound + ")");
        }
        clip.channels.resize(nodes.size());
        bool hasApplicableChannel = false;
        for (unsigned int j = 0; j < clip.animation->mNumChannels; ++j) {
            const aiNodeAnim* channel = clip.animation->mChannels[j];
            const auto found = names.find(channel->mNodeName.C_Str());
            if (found == names.end()) continue;
            clip.channels[found->second] = channel;
            hasApplicableChannel |= i == Walk || i == Jump || nodes[found->second].upperBody;
        }
        if (!hasApplicableChannel) throw std::runtime_error("Clip has no applicable joint animation: " + settings.clips[i]);
    }
}

void PlayerModel::Model::LoadGameMotionRig() {
    using Motion::Joint;
    std::array<int, Motion::JointCount> rig;
    rig.fill(NoParent);
    for (const auto& [name, index] : names) {
        const std::string_view bone(name);
        const auto separator = bone.find_last_of(':');
        const auto role = separator == std::string_view::npos ? bone : bone.substr(separator + 1);
        const auto found = std::find(MixamoJoints.begin(), MixamoJoints.end(), role);
        if (found == MixamoJoints.end()) continue;
        const auto joint = static_cast<std::size_t>(found - MixamoJoints.begin());
        if (rig[joint] != NoParent) throw std::runtime_error("Duplicate Mixamo bone: " + std::string(role));
        rig[joint] = index;
        nodes[index].motionJoint = static_cast<int>(joint);
    }
    for (std::size_t joint = 0; joint < rig.size(); ++joint) {
        if (rig[joint] == NoParent) throw std::runtime_error("Mixamo bone missing: " + std::string(MixamoJoints[joint]));
    }
    const auto nodeFor = [&](Joint joint) -> Node& { return nodes[rig[static_cast<std::size_t>(joint)]]; };
    const Vector3 across = Vector3::TransformNormal(nodeFor(Joint::RightUpperArm).bindWorld.Translation()
        - nodeFor(Joint::LeftUpperArm).bindWorld.Translation(), facing);
    // The capsule rig places its right arm at positive X, unlike some imported rigs.
    const Matrix4x4 sourceAxes = Matrix4x4::CreateScale(across.x < 0 ? -1.0f : 1.0f, 1, 1);
    for (Node& node : nodes) {
        const Matrix4x4 parent = node.parent == NoParent ? Matrix4x4::Identity : nodes[node.parent].world;
        node.restRotation = Matrix4x4::CreateFromQuaternion(
            Quaternion(node.rotation.x, node.rotation.y, node.rotation.z, node.rotation.w));
        const auto joint = static_cast<Joint>(node.motionJoint);
        if (joint == Joint::LeftUpperArm || joint == Joint::RightUpperArm) {
            const auto forearm = joint == Joint::LeftUpperArm ? Joint::LeftForearm : Joint::RightForearm;
            const Vector3 direction = Vector3::TransformNormal(nodeFor(forearm).bindWorld.Translation()
                - node.bindWorld.Translation(), facing);
            const Vector3 relaxed = Vector3::TransformNormal(CapsuleHumanoid::RestOffset(forearm), sourceAxes);
            const Matrix4x4 parentAxes = RotationOf(parent) * facing;
            node.restRotation *= parentAxes * RotationBetween(direction, relaxed) * parentAxes.Transpose();
        }
        node.world = Matrix4x4::CreateScale(ToVector(node.scale)) * node.restRotation
            * Matrix4x4::CreateTranslation(ToVector(node.position)) * parent;
        if (node.motionJoint != NoParent) node.motionBasis = RotationOf(node.world) * facing * sourceAxes;
        if (joint == Joint::Hips) hipsOffsetBasis = sourceAxes * (parent * normalize).Invert();
    }
}

void PlayerModel::Model::ApplyGameMotion(const Motion::Pose& pose) {
    for (Node& node : nodes) {
        Matrix4x4 rotation = node.restRotation;
        Vector3 position = ToVector(node.position);
        if (node.motionJoint != NoParent) {
            const auto& degrees = pose.rotationDegrees[static_cast<std::size_t>(node.motionJoint)];
            const Matrix4x4 jointRotation = Matrix4x4::CreateFromYawPitchRoll(
                degrees.y * Radians, degrees.x * Radians, degrees.z * Radians);
            // Express the source joint's rotation in the target bone's relaxed local axes.
            rotation = node.motionBasis * jointRotation * node.motionBasis.Transpose() * rotation;
            if (node.motionJoint == static_cast<int>(Motion::Joint::Hips)) {
                const auto& offset = pose.rootPosition;
                position += Vector3::TransformNormal(Vector3(offset.x, offset.y, offset.z), hipsOffsetBasis);
            }
        }
        node.world = Matrix4x4::CreateScale(ToVector(node.scale)) * rotation * Matrix4x4::CreateTranslation(position);
        if (node.parent != NoParent) node.world *= nodes[node.parent].world;
    }
}

void PlayerModel::Model::ApplyEmbeddedMotion(const Motion::CharacterMotion& motion) {
    const Clip& locomotion = clips[motion.Jumping() || !motion.Grounded() ? Jump : Walk];
    const float phase = motion.Jumping() ? motion.JumpPhase() : !motion.Grounded() ? 0.55f
        : std::string_view(motion.LocomotionName()) == "Walk" ? motion.WalkPhase() : 0.0f;
    const auto attack = motion.CurrentAttack();
    const Clip* slash = attack == Motion::Attack::None ? nullptr
        : &clips[attack == Motion::Attack::Horizontal ? Horizontal : Vertical];
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        Node& node = nodes[i];
        const bool useSlash = slash && node.upperBody && slash->channels[i];
        const Clip& clip = useSlash ? *slash : locomotion;
        const aiNodeAnim* keys = clip.channels[i];
        aiVector3D position = node.position;
        aiVector3D scaleValue = node.scale;
        aiQuaternion rotation = node.rotation;
        if (keys) {
            const double time = clip.animation->mDuration * (useSlash ? motion.AttackPhase() : phase);
            const auto lerp = [](const aiVector3D& a, const aiVector3D& b, float t) { return a + (b - a) * t; };
            position = Sample(keys->mPositionKeys, keys->mNumPositionKeys, time, position, lerp);
            scaleValue = Sample(keys->mScalingKeys, keys->mNumScalingKeys, time, scaleValue, lerp);
            rotation = Sample(keys->mRotationKeys, keys->mNumRotationKeys, time, rotation,
                [](const aiQuaternion& a, const aiQuaternion& b, float t) {
                    aiQuaternion result;
                    aiQuaternion::Interpolate(result, a, b, t);
                    return result.Normalize();
                });
        }
        node.world = Matrix4x4::CreateScale(ToVector(scaleValue))
            * Matrix4x4::CreateFromQuaternion(Quaternion(rotation.x, rotation.y, rotation.z, rotation.w))
            * Matrix4x4::CreateTranslation(ToVector(position));
        if (node.parent != NoParent) node.world *= nodes[node.parent].world;
    }
}

CharacterAttachments PlayerModel::Model::UpdatePose(const Motion::CharacterMotion& motion, const Matrix4x4& playerWorld) {
    if (settings.useGameMotion) ApplyGameMotion(motion.GetPose());
    else ApplyEmbeddedMotion(motion);
    std::array<Matrix4x4, SocketCount> attachments;
    for (std::size_t i = 0; i < attachments.size(); ++i) {
        Matrix4x4 bone = nodes[sockets[i]].world;
        Vector3 boneScale, position;
        Quaternion rotation;
        Matrix4x4 orientation = Matrix4x4::Identity;
        if (bone.Decompose(boneScale, rotation, position)) {
            orientation = socketAlignment[i] * Matrix4x4::CreateFromQuaternion(rotation);
        }
        attachments[i] = Matrix4x4::CreateTranslation(settings.offsets[i]) * orientation * facing
            * Matrix4x4::CreateTranslation(Vector3::Transform(bone.Translation(), normalize)) * playerWorld;
    }
    const Vector3 angles = settings.swordRotation * Radians;
    return {attachments[Torso], attachments[Head],
        Matrix4x4::CreateFromYawPitchRoll(angles.y, angles.x, angles.z) * attachments[Hand],
        settings.torsoRadius, settings.headRadius};
}

void PlayerModel::Model::Draw(const Matrix4x4& playerWorld) {
    Matrix4x4 world = normalize * playerWorld;
    Renderer::SetWorldMatrix(&world);
    shader.SetGPU();
    for (const auto& mesh : meshes) {
        for (std::size_t i = 0; i < mesh->bones.size(); ++i) {
            const Bone& bone = mesh->bones[i];
            palette.ConstantBufferMemory.BoneCombMtx[i] = (bone.inverseBind * nodes[bone.node].world).Transpose();
        }
        palette.Update();
        palette.SetGPU();
        mesh->material.SetGPU();
        if (mesh->textured) mesh->texture.SetGPU();
        mesh->renderer.Draw();
    }
}

PlayerModel::PlayerModel() = default;
PlayerModel::~PlayerModel() = default;

void PlayerModel::Reload() {
    try {
        const std::filesystem::path folder(Folder);
        if (!std::filesystem::exists(folder / "player.glb")) {
            m_model.reset();
            m_status = "Placeholder: add assets/model/player/player.glb";
            return;
        }
        auto model = std::make_unique<Model>();
        model->Load(folder);
        m_status = model->settings.useGameMotion ? "Loaded player.glb with No.7 motions" : "Loaded player.glb";
        m_model = std::move(model);
    } catch (const std::exception& error) {
        m_status = std::string(m_model ? "Keeping loaded model: " : "Placeholder: ") + error.what();
    }
}

CharacterAttachments PlayerModel::UpdatePose(const Motion::CharacterMotion& motion, const Matrix4x4& playerWorld) {
    if (m_model) return m_model->UpdatePose(motion, playerWorld);
    return CapsuleHumanoid::Attachments(motion.GetPose(), playerWorld);
}

void PlayerModel::Draw(const Motion::CharacterMotion& motion, const Matrix4x4& playerWorld) {
    if (m_model) m_model->Draw(playerWorld);
    else CapsuleHumanoid::Draw(motion.GetPose(), -1, false, false, playerWorld);
}
