#pragma once

#include "../../XrECore/Editor/ObjectPreview.h"

// 3D icons of library objects. An icon is rendered from the model once and kept on disk
// until the model changes, nothing but the .object file is required.
class CObjectIcons
{
public:
    CObjectIcons();
    ~CObjectIcons();

    // Null while the icon is not ready. Alpha grows from 0 to 1 after the icon appears.
    ImTextureID Get(LPCSTR key, float &alpha);
    bool IsFailed(LPCSTR key) const;
    void Clear();

private:
    struct SIcon
    {
        IDirect3DTexture9 *texture;
        double born;
        int frame;
        bool failed;
        SIcon() : texture(nullptr), born(0), frame(0), failed(false) {}
    };
    typedef xr_map<xr_string, SIcon> IconMap;

    bool CacheName(LPCSTR key, string_path &path) const;
    IDirect3DTexture9 *Create(LPCSTR key, LPCSTR path);
    void Evict(int frame);

    IconMap m_Icons;
    CObjectPreview m_Preview;
    int m_Frame;
    double m_Resume; // icons are not created before this time
    CTimer m_Budget;
};
