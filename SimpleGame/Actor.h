#pragma once

#include <memory>
#include <string>
#include <vector>

struct Vector2
{
    float x = 0.0f;
    float y = 0.0f;
};

struct Transform2D
{
    Vector2 position;
    Vector2 scale = {1.0f, 1.0f};
    float rotation = 0.0f;
};

// Base type for everything placed in a scene. Actor owns its children, while
// SceneGraph owns root actors. This makes lifetime and traversal deterministic.
class Actor
{
  public:
    explicit Actor(const std::string& name = "Actor");
    virtual ~Actor();

    Actor(const Actor&) = delete;
    Actor& operator=(const Actor&) = delete;

    const std::string& GetName() const;
    Actor* GetParent() const;
    Transform2D& GetTransform();
    const Transform2D& GetTransform() const;
    Transform2D GetWorldTransform() const;

    bool IsActive() const;
    void SetActive(bool active);
    bool IsVisible() const;
    void SetVisible(bool visible);

    Actor& AddChild(std::unique_ptr<Actor> child);
    std::unique_ptr<Actor> RemoveChild(Actor* child);

  protected:
    virtual void OnUpdate(float deltaSeconds);
    virtual void OnRender(const Transform2D& worldTransform);

  private:
    friend class SceneGraph;
    void UpdateTree(float deltaSeconds);
    void RenderTree() const;

    std::string m_Name;
    Transform2D m_Transform;
    Actor* m_Parent = nullptr;
    std::vector<std::unique_ptr<Actor>> m_Children;
    bool m_Active = true;
    bool m_Visible = true;
};
