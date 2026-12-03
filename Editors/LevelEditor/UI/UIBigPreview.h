#pragma once

#include "../../XrECore/Editor/ObjectPreview.h"
#include "ObjectIcons.h"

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

    // The window grows from the rectangle and returns to it when closed.
    // The key is a name of a library object, or a key with a kind (see CObjectIcons), or "tex:name" for a texture.
    void Open(LPCSTR key, const ImVec2 &min, const ImVec2 &max);
    void Close();
    void CloseImmediately();
    bool IsOpen() const { return m_Open || m_Position > 0.f; }
    void Draw();

private:
    void Animate(float dt);
    void DrawContent(ImDrawList *list, const ImVec2 &min, const ImVec2 &max, float alpha);
    void DrawInfo(const ImVec2 &min, const ImVec2 &max, float alpha);

    void Release();
    void DrawMotions(const ImVec2 &min, const ImVec2 &max, float alpha);
    CPreviewDrawable *Drawable();
    LPCSTR Name() const { return m_Name.c_str(); }

    CPreviewObject m_Object;
    CPreviewVisual m_Visual;
    CPreviewGroup m_Group;
    IDirect3DTexture9 *m_Texture; // a texture is shown flat
    ImVec2 m_TextureSize;
    int m_Kind; // 0 object, 1 model, 2 particles, 3 group, 4 texture
    xr_string m_Key;
    xr_vector<shared_str> m_Motions; // of a skeleton
    xr_string m_Name;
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
