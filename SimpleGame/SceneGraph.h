#pragma once

#include "Actor.h"

#include <memory>

class SceneGraph
{
  public:
    SceneGraph();

    Actor& GetRoot();
    const Actor& GetRoot() const;
    Actor& AddActor(std::unique_ptr<Actor> actor, Actor* parent = nullptr);
    std::unique_ptr<Actor> RemoveActor(Actor* actor);

    void Update(float deltaSeconds);
    void Render() const;

  private:
    std::unique_ptr<Actor> m_Root;
};
