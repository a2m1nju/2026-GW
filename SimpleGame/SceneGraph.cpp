#include "stdafx.h"
#include "SceneGraph.h"

SceneGraph::SceneGraph() : m_Root(new Actor("SceneRoot")) {}

Actor& SceneGraph::GetRoot() { return *m_Root; }
const Actor& SceneGraph::GetRoot() const { return *m_Root; }

Actor& SceneGraph::AddActor(std::unique_ptr<Actor> actor, Actor* parent)
{
    return (parent ? parent : m_Root.get())->AddChild(std::move(actor));
}

std::unique_ptr<Actor> SceneGraph::RemoveActor(Actor* actor)
{
    if (!actor || actor == m_Root.get() || !actor->GetParent())
        return nullptr;
    return actor->GetParent()->RemoveChild(actor);
}

void SceneGraph::Update(float deltaSeconds) { m_Root->UpdateTree(deltaSeconds); }
void SceneGraph::Render() const { m_Root->RenderTree(); }
