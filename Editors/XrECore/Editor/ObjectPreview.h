#pragma once

#include "ViewportEffects.h"

class CEditableObject;
class IRenderVisual;

// Whatever the preview can show: it has a box and draws itself
class ECORE_API CPreviewDrawable
{
public:
    virtual ~CPreviewDrawable() {}
    virtual bool GetBox(Fbox &box) = 0;
    virtual void Draw(const Fmatrix &world, int priority, bool strict) = 0;
    virtual void DrawEdges(const Fmatrix &world) {}
};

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

// A model of the game (.ogf) or a particle system: what spawn elements and particle objects show.
// Particles are played at once and advanced to a moment where they are visible.
class ECORE_API CPreviewVisual : public CPreviewDrawable
{
public:
    enum EKind
    {
        vkModel,
        vkParticles
    };
    CPreviewVisual() : m_Visual(nullptr), m_Kind(vkModel) {}
    ~CPreviewVisual() { Clear(); }

    bool Set(EKind kind, LPCSTR name);
    void Clear();
    bool Is(EKind kind, LPCSTR name) const { return name && m_Kind == kind && m_Name == name; }
    IRenderVisual *Get() const { return m_Visual; }
    LPCSTR Name() const { return m_Name.c_str(); }
    // Particles live on: advance them by dt seconds. A skeleton plays its motion while one is chosen.
    void Update(float dt);

    // Motions of a skeleton. Without a chosen motion the skeleton stands in the first frame of its idle.
    void Motions(xr_vector<shared_str> &names) const;
    bool PlayMotion(LPCSTR name); // null: back to the static pose
    LPCSTR Motion() const { return m_Motion.c_str(); }

    virtual bool GetBox(Fbox &box);
    virtual void Draw(const Fmatrix &world, int priority, bool strict);

private:
    CPreviewVisual(const CPreviewVisual &);
    CPreviewVisual &operator=(const CPreviewVisual &);

    bool Pose(LPCSTR motion, float dt);

    xr_string m_Name;
    xr_string m_Motion;
    // The camera frames this box: a model keeps the box of its static pose, particles only grow it,
    // so the view doesn't follow every motion
    Fbox m_Box;
    bool m_HasBox = false;
    IRenderVisual *m_Visual;
    EKind m_Kind;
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
    bool Render(CPreviewDrawable *drawable, u32 width, u32 height, const SCamera &camera, const SOptions &options);
    IDirect3DTexture9 *Texture() const { return m_Color; }
    // Square picture downsampled by an integer factor, colors are not multiplied by alpha
    bool Read(u32 size, xr_vector<u32> &pixels);

    // Pictures survive device reset
    static IDirect3DTexture9 *CreatePicture(u32 size, const xr_vector<u32> &pixels);
    static IDirect3DTexture9 *LoadPicture(LPCSTR path, u32 size);
    // Any image file in its own size
    static IDirect3DTexture9 *LoadImage(LPCSTR path, u32 &width, u32 &height);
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
