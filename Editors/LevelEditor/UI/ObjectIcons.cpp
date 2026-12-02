#include "stdafx.h"
#include "ObjectIcons.h"

namespace
{
const u32 IconSize = 144;
const u32 IconSamples = 3;
const u32 IconVersion = 3; // change when the look of icons changes
const size_t MaxIcons = 500;
const float FrameBudget = 0.005f; // seconds
}

CObjectIcons::CObjectIcons() : m_Frame(-1), m_Resume(0)
{
}

CObjectIcons::~CObjectIcons()
{
    Clear();
}

bool CObjectIcons::IsFailed(LPCSTR key) const
{
    IconMap::const_iterator it = m_Icons.find(key ? key : "");
    return it != m_Icons.end() && it->second.failed;
}

void CObjectIcons::Clear()
{
    for (auto &icon : m_Icons)
        _RELEASE(icon.second.texture);
    m_Icons.clear();
}

bool CObjectIcons::CacheName(LPCSTR key, string_path &path) const
{
    string_path source;
    FS.update_path(source, "$objects$", key);
    xr_strcat(source, ".object");
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExA(source, GetFileExInfoStandard, &data))
        return false;

    // FNV-1a of the name and the state of the file
    u64 hash = 14695981039346656037ULL;
    auto add = [&hash](const void *memory, size_t size) {
        for (size_t i = 0; i < size; ++i)
            hash = (hash ^ ((const u8 *)memory)[i]) * 1099511628211ULL;
    };
    const u32 version = IconVersion * 10000 + IconSize;
    add(&version, sizeof(version));
    add(source, xr_strlen(source));
    add(&data.ftLastWriteTime, sizeof(data.ftLastWriteTime));
    add(&data.nFileSizeLow, sizeof(data.nFileSizeLow));

    if (!FS.path_exist("$temp$"))
    {
        path[0] = 0;
        return true;
    }
    string_path folder;
    FS.update_path(folder, "$temp$", "object_icons");
    CreateDirectoryA(folder, nullptr);
    xr_sprintf(path, sizeof(path), "%s\\%02x", folder, u32(hash & 0xFF));
    CreateDirectoryA(path, nullptr);
    xr_sprintf(path, sizeof(path), "%s\\%02x\\%08x%08x.png", folder, u32(hash & 0xFF), u32(hash >> 32), u32(hash));
    return true;
}

IDirect3DTexture9 *CObjectIcons::Create(LPCSTR key, LPCSTR path)
{
    CPreviewObject object;
    xr_vector<u32> pixels;
    if (!object.Set(key) ||
        !m_Preview.Render(object.Get(), IconSize * IconSamples, IconSize * IconSamples, CObjectPreview::SCamera(), CObjectPreview::SOptions()) ||
        !m_Preview.Read(IconSize, pixels))
        return nullptr;

    IDirect3DTexture9 *texture = CObjectPreview::CreatePicture(IconSize, pixels);
    CObjectPreview::SavePicture(path, texture);
    return texture;
}

void CObjectIcons::Evict(int frame)
{
    while (m_Icons.size() > MaxIcons)
    {
        IconMap::iterator oldest = m_Icons.end();
        for (IconMap::iterator it = m_Icons.begin(); it != m_Icons.end(); ++it)
            if (it->second.frame < frame - 1 && (oldest == m_Icons.end() || it->second.frame < oldest->second.frame))
                oldest = it;
        if (oldest == m_Icons.end())
            return;
        _RELEASE(oldest->second.texture);
        m_Icons.erase(oldest);
    }
}

ImTextureID CObjectIcons::Get(LPCSTR key, float &alpha)
{
    alpha = 0.f;
    if (!key || !key[0])
        return nullptr;
    const int frame = ImGui::GetFrameCount();
    if (frame != m_Frame)
    {
        m_Frame = frame;
        m_Budget.Start();
        Evict(frame);
        // Loading of a big model is a visible pause, don't do it under the user's hands
        const ImGuiIO &io = ImGui::GetIO();
        if (io.MouseWheel != 0.f || ImGui::IsAnyMouseDown())
            m_Resume = _max(m_Resume, ImGui::GetTime() + 0.2);
    }

    IconMap::iterator it = m_Icons.find(key);
    if (it == m_Icons.end())
    {
        // Several icons per frame when they are cheap, the rest appears during the next frames
        if (m_Budget.GetElapsed_sec() > FrameBudget)
            return nullptr;
        SIcon icon;
        string_path path;
        if (CacheName(key, path))
        {
            icon.texture = CObjectPreview::LoadPicture(path, IconSize);
            if (!icon.texture)
            {
                if (ImGui::GetTime() < m_Resume)
                    return nullptr;
                CTimer timer;
                timer.Start();
                icon.texture = Create(key, path);
                const float cost = timer.GetElapsed_sec();
                if (cost > 0.02f)
                    m_Resume = ImGui::GetTime() + cost * 2.5f;
            }
        }
        icon.failed = !icon.texture;
        icon.born = ImGui::GetTime();
        it = m_Icons.insert(std::make_pair(xr_string(key), icon)).first;
    }
    it->second.frame = frame;
    if (it->second.failed)
        return nullptr;
    const float t = float((ImGui::GetTime() - it->second.born) / 0.25);
    alpha = t < 0.f ? 0.f : (t > 1.f ? 1.f : t * t * (3.f - 2.f * t));
    return it->second.texture;
}
