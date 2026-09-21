#include "stdafx.h"
#include "Actor.h"

#include <algorithm>
#include <cmath>

Actor::Actor(const std::string& name) : m_Name(name) {}

Actor::~Actor() {}

const std::string& Actor::GetName() const { return m_Name; }
Actor* Actor::GetParent() const { return m_Parent; }
Transform2D& Actor::GetTransform() { return m_Transform; }
const Transform2D& Actor::GetTransform() const { return m_Transform; }

Transform2D Actor::GetWorldTransform() const
{
    Transform2D world = m_Transform;
    for (const Actor* parent = m_Parent; parent; parent = parent->m_Parent)
    {
        const float scaledX = world.position.x * parent->m_Transform.scale.x;
        const float scaledY = world.position.y * parent->m_Transform.scale.y;
        const float cosine = std::cos(parent->m_Transform.rotation);
        const float sine = std::sin(parent->m_Transform.rotation);
        world.position.x = parent->m_Transform.position.x + scaledX * cosine - scaledY * sine;
        world.position.y = parent->m_Transform.position.y + scaledX * sine + scaledY * cosine;
        world.scale.x *= parent->m_Transform.scale.x;
        world.scale.y *= parent->m_Transform.scale.y;
        world.rotation += parent->m_Transform.rotation;
    }
    return world;
}

bool Actor::IsActive() const { return m_Active; }
void Actor::SetActive(bool active) { m_Active = active; }
bool Actor::IsVisible() const { return m_Visible; }
void Actor::SetVisible(bool visible) { m_Visible = visible; }

Actor& Actor::AddChild(std::unique_ptr<Actor> child)
{
    child->m_Parent = this;
    m_Children.push_back(std::move(child));
    return *m_Children.back();
}

std::unique_ptr<Actor> Actor::RemoveChild(Actor* child)
{
    const auto found = std::find_if(m_Children.begin(), m_Children.end(),
                                    [child](const std::unique_ptr<Actor>& item) { return item.get() == child; });
    if (found == m_Children.end())
        return nullptr;
    std::unique_ptr<Actor> removed = std::move(*found);
    removed->m_Parent = nullptr;
    m_Children.erase(found);
    return removed;
}

void Actor::OnUpdate(float) {}
void Actor::OnRender(const Transform2D&) {}

void Actor::UpdateTree(float deltaSeconds)
{
    if (!m_Active)
        return;
    OnUpdate(deltaSeconds);
    for (const auto& child : m_Children)
        child->UpdateTree(deltaSeconds);
}

void Actor::RenderTree() const
{
    if (!m_Active || !m_Visible)
        return;
    const_cast<Actor*>(this)->OnRender(GetWorldTransform());
    for (const auto& child : m_Children)
        child->RenderTree();
}
