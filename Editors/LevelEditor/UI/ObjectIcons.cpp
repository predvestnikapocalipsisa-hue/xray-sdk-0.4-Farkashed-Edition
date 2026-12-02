#include "stdafx.h"
#include "ObjectIcons.h"

namespace
{
const u32 IconSize = 144;
const u32 IconSamples = 3;
const u32 IconVersion = 4; // change when the look of icons changes
const size_t MaxIcons = 500;
const float FrameBudget = 0.005f; // seconds
}

EIconKind IconKind(LPCSTR key, LPCSTR &name)
{
    name = key ? key : "";
    static const struct { LPCSTR prefix; EIconKind kind; } kinds[] = {{"ogf:", ikModel}, {"ps:", ikParticles}, {"grp:", ikGroup}};
    for (const auto &k : kinds)
    {
        const size_t length = xr_strlen(k.prefix);
        if (!strncmp(name, k.prefix, length))
        {
            name += length;
            return k.kind;
        }
    }
    return ikObject;
}

// ---- CPreviewGroup

bool CPreviewGroup::Collect(CCustomObject *object)
{
    object->UpdateTransform(true);
    m_Objects.push_back(object);
    return true;
}

bool CPreviewGroup::Set(LPCSTR name)
{
    if (Is(name))
        return !m_Objects.empty();
    Clear();
    if (!name || !name[0])
        return false;
    m_Name = name;
    xr_string file = EFS.ChangeFileExt(xr_string(name), ".group");
    IReader *R = FS.r_open(_groups_, file.c_str());
    if (!R)
        return false;
    try
    {
        xrEditorOperationScope recovery;
        // The same chunks as CGroupObject::LoadStream, but the objects come to the preview, not to the scene
        u16 version = 0;
        if (R->r_chunk(0x0000, &version) && version >= 0x0011)
            Scene->ReadObjectsStream(*R, 0x0001, EScene::TAppendObject(this, &CPreviewGroup::Collect), nullptr);
    }
    catch (const xrEditorOperationError &error)
    {
        Msg("! Preview: group [%s] is not loaded: %s", name, error.details);
    }
    FS.r_close(R);
    return !m_Objects.empty();
}

void CPreviewGroup::Clear()
{
    for (CCustomObject *object : m_Objects)
        xr_delete(object);
    m_Objects.clear();
    m_Name.clear();
}

bool CPreviewGroup::GetBox(Fbox &box)
{
    box.invalidate();
    for (CCustomObject *object : m_Objects)
    {
        Fbox part;
        if (object->GetBox(part))
            box.merge(part);
    }
    return box.is_valid();
}

void CPreviewGroup::Draw(const Fmatrix &world, int priority, bool strict)
{
    for (CCustomObject *object : m_Objects)
    {
        CSceneObject *scene = dynamic_cast<CSceneObject *>(object);
        CEditableObject *reference = scene ? scene->GetReference() : nullptr;
        if (!reference)
            continue;
        Fmatrix transform;
        transform.mul(world, scene->_Transform());
        // Occluders are shown as ordinary geometry
        const Flags32 flags = reference->m_objectFlags;
        reference->m_objectFlags.set(CEditableObject::eoHOM | CEditableObject::eoSoundOccluder, FALSE);
        reference->Render(transform, priority, strict);
        reference->m_objectFlags = flags;
    }
}

// ---- CObjectIcons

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
    // The file the icon is made of: when it changes, the icon is made again
    LPCSTR name;
    const EIconKind kind = IconKind(key, name);
    string_path source;
    switch (kind)
    {
    case ikModel:
        FS.update_path(source, _game_meshes_, name);
        xr_strcat(source, ".ogf");
        break;
    case ikParticles:
        FS.update_path(source, _game_data_, "particles.xr");
        break;
    case ikGroup:
        FS.update_path(source, _groups_, name);
        xr_strcat(source, ".group");
        break;
    default:
        FS.update_path(source, "$objects$", name);
        xr_strcat(source, ".object");
        break;
    }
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
    add(key, xr_strlen(key)); // all particle systems share one file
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
    LPCSTR name;
    const EIconKind kind = IconKind(key, name);
    const u32 size = IconSize * IconSamples;
    xr_vector<u32> pixels;
    bool rendered = false;
    if (kind == ikModel || kind == ikParticles)
    {
        CPreviewVisual visual;
        rendered = visual.Set(kind == ikModel ? CPreviewVisual::vkModel : CPreviewVisual::vkParticles, name) &&
            m_Preview.Render(&visual, size, size, CObjectPreview::SCamera(), CObjectPreview::SOptions());
    }
    else if (kind == ikGroup)
    {
        CPreviewGroup group;
        rendered = group.Set(name) && m_Preview.Render(&group, size, size, CObjectPreview::SCamera(), CObjectPreview::SOptions());
    }
    else
    {
        CPreviewObject object;
        rendered = object.Set(name) && m_Preview.Render(object.Get(), size, size, CObjectPreview::SCamera(), CObjectPreview::SOptions());
    }
    if (!rendered || !m_Preview.Read(IconSize, pixels))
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
