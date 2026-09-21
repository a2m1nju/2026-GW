#include "stdafx.h"
#include "CallbackActor.h"

CallbackActor::CallbackActor(const std::string& name, UpdateCallback update, RenderCallback render)
    : Actor(name), m_Update(update), m_Render(render)
{
}

void CallbackActor::OnUpdate(float deltaSeconds)
{
    if (m_Update)
        m_Update(deltaSeconds);
}

void CallbackActor::OnRender(const Transform2D& worldTransform)
{
    if (m_Render)
        m_Render(worldTransform);
}
