#pragma once

#include "../../XrECore/Editor/ObjectPreview.h"

// Orbit camera with smoothing
struct SOrbit
{
    CObjectPreview::SCamera current;
    CObjectPreview::SCamera wanted;

    void Reset();
    void Rotate(float dx, float dy);
    void Pan(float dx, float dy);
    void Zoom(float wheel);
    void Update(float dt);
};

// Large view of one object over the whole editor
class UIBigPreview
{
public:
    UIBigPreview();

    // The window grows from the rectangle and returns to it when closed
    void Open(LPCSTR key, const ImVec2 &min, const ImVec2 &max);
    void Close();
    void CloseImmediately();
    bool IsOpen() const { return m_Open || m_Position > 0.f; }
    void Draw();

private:
    void Animate(float dt);
    void DrawContent(ImDrawList *list, const ImVec2 &min, const ImVec2 &max, float alpha);
    void DrawInfo(const ImVec2 &min, const ImVec2 &max, float alpha);

    CPreviewObject m_Object;
    CObjectPreview m_Preview;
    CObjectPreview::SOptions m_Options;
    SOrbit m_Orbit;
    ImVec2 m_SourceMin;
    ImVec2 m_SourceMax;
    bool m_Open;
    bool m_Focus;
    bool m_AutoRotate;
    bool m_Failed;
    float m_Position; // spring of the animation
    float m_Velocity;
    float m_Switch; // appearance of a new object
};
