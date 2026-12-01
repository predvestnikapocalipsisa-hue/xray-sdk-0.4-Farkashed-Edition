#pragma once

#include "ViewportEffects.h"

class CEditableObject;

// Reference to a library object. The object is unloaded again when nobody else has used it.
class ECORE_API CPreviewObject
{
public:
    CPreviewObject() : m_Object(nullptr), m_WasLoaded(false) {}
    ~CPreviewObject() { Clear(); }

    bool Set(LPCSTR name);
    void Clear();
    CEditableObject *Get() const { return m_Object; }
    bool Is(LPCSTR name) const { return name && m_Name == name; }
    LPCSTR Name() const { return m_Name.c_str(); }

private:
    CPreviewObject(const CPreviewObject &);
    CPreviewObject &operator=(const CPreviewObject &);

    xr_string m_Name;
    CEditableObject *m_Object;
    bool m_WasLoaded;
};

// Renders a single object into a texture: lit, with its own camera and without any scene.
class ECORE_API CObjectPreview
{
public:
    struct SCamera
    {
        float yaw;
        float pitch;
        float zoom; // 1 - the whole object is visible
        float panX;
        float panY;
        SCamera() : yaw(0.6f), pitch(0.35f), zoom(1.f), panX(0.f), panY(0.f) {}
    };
    struct SOptions
    {
        bool transparent; // background is not a part of the picture
        bool wireframe;
        bool grid;
        u32 background;
        float lightYaw; // relative to the camera
        float lightPitch;
        SOptions() : transparent(true), wireframe(false), grid(false), background(0x002D2D2D), lightYaw(-0.7f), lightPitch(0.8f) {}
    };

    CObjectPreview();
    ~CObjectPreview();

    // Must be called between EDevice.Begin() and EDevice.End()
    bool Render(CEditableObject *object, u32 width, u32 height, const SCamera &camera, const SOptions &options);
    IDirect3DTexture9 *Texture() const { return m_Color; }
    // Square picture downsampled by an integer factor, colors are not multiplied by alpha
    bool Read(u32 size, xr_vector<u32> &pixels);

    // Pictures survive device reset
    static IDirect3DTexture9 *CreatePicture(u32 size, const xr_vector<u32> &pixels);
    static IDirect3DTexture9 *LoadPicture(LPCSTR path, u32 size);
    static void SavePicture(LPCSTR path, IDirect3DTexture9 *texture);

    static void DestroyDeviceObjects();

private:
    CObjectPreview(const CObjectPreview &);
    CObjectPreview &operator=(const CObjectPreview &);

    bool CreateTargets(u32 width, u32 height);
    void Destroy();
    void DrawGrid(float floor, float unit);

    CViewportEffects m_Effects;
    IDirect3DTexture9 *m_Color;
    IDirect3DTexture9 *m_Depth;
    u32 m_Width;
    u32 m_Height;
};
