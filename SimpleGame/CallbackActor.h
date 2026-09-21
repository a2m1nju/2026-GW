#pragma once

#include "Actor.h"

#include <functional>

// Small reusable actor for scene composition. Game-specific behavior can be
// moved into a named actor immediately, without coupling Actor to the game.
class CallbackActor : public Actor
{
  public:
    using UpdateCallback = std::function<void(float)>;
    using RenderCallback = std::function<void(const Transform2D&)>;

    CallbackActor(const std::string& name, UpdateCallback update = UpdateCallback(),
                  RenderCallback render = RenderCallback());

  protected:
    void OnUpdate(float deltaSeconds) override;
    void OnRender(const Transform2D& worldTransform) override;

  private:
    UpdateCallback m_Update;
    RenderCallback m_Render;
};
