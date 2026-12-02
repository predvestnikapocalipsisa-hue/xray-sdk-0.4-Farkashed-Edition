#include "stdafx.h"
#include "UIBigPreview.h"

namespace
{
const float HeaderHeight = 46.f;
const float FooterHeight = 46.f;
const float InfoWidth = 250.f;

ImVec2 Mix(const ImVec2 &a, const ImVec2 &b, float t)
{
    return ImVec2(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t);
}

float Saturate(float v)
{
    return v < 0.f ? 0.f : (v > 1.f ? 1.f : v);
}

ImU32 Fade(ImGuiCol color, float alpha)
{
    ImVec4 c = ImGui::GetStyleColorVec4(color);
    c.w *= alpha;
    return ImGui::ColorConvertFloat4ToU32(c);
}

bool ToggleButton(LPCSTR label, bool &value)
{
    const bool active = value;
    if (active)
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    const bool clicked = ImGui::Button(label);
    if (active)
        ImGui::PopStyleColor();
    if (clicked)
        value = !value;
    return clicked;
}
}

void SOrbit::Reset()
{
    // Return by the shortest way
    const float turn = PI_MUL_2;
    wanted = CObjectPreview::SCamera();
    current.yaw -= floorf((current.yaw - wanted.yaw) / turn + 0.5f) * turn;
}

void SOrbit::Rotate(float dx, float dy)
{
    wanted.yaw += dx * 0.008f;
    wanted.pitch += dy * 0.008f;
    clamp(wanted.pitch, -1.5f, 1.5f);
}

void SOrbit::Pan(float dx, float dy)
{
    wanted.panX -= dx;
    wanted.panY += dy;
    clamp(wanted.panX, -2.f, 2.f);
    clamp(wanted.panY, -2.f, 2.f);
}

void SOrbit::Zoom(float wheel)
{
    wanted.zoom *= powf(0.88f, wheel);
    clamp(wanted.zoom, 0.08f, 4.f);
}

void SOrbit::Update(float dt)
{
    const float k = 1.f - expf(-dt * 14.f);
    current.yaw += (wanted.yaw - current.yaw) * k;
    current.pitch += (wanted.pitch - current.pitch) * k;
    current.zoom += (wanted.zoom - current.zoom) * k;
    current.panX += (wanted.panX - current.panX) * k;
    current.panY += (wanted.panY - current.panY) * k;
}

UIBigPreview::UIBigPreview()
    : m_Texture(nullptr), m_Kind(0), m_Open(false), m_Focus(false), m_AutoRotate(false), m_Failed(false), m_Position(0.f), m_Velocity(0.f), m_Switch(1.f)
{
    m_Options.transparent = true;
    m_Options.background = 0x00202020;
}

void UIBigPreview::Release()
{
    m_Object.Clear();
    m_Visual.Clear();
    m_Group.Clear();
    _RELEASE(m_Texture);
    m_Key.clear();
    m_Motions.clear();
}

void UIBigPreview::DrawMotions(const ImVec2 &min, const ImVec2 &max, float alpha)
{
    ImGui::GetWindowDrawList()->AddLine(min, ImVec2(min.x, max.y), Fade(ImGuiCol_Border, alpha));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * alpha);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 10));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::SetCursorScreenPos(ImVec2(min.x + 1, min.y + 1));
    if (ImGui::BeginChild("##motions", ImVec2(max.x - min.x - 2, max.y - min.y - 2), false, ImGuiWindowFlags_AlwaysUseWindowPadding))
    {
        ImGui::TextDisabled("Animations (%d)", int(m_Motions.size()));
        ImGui::Separator();
        const LPCSTR current = m_Visual.Motion();
        if (ImGui::Selectable("Static pose", !current[0]))
            m_Visual.PlayMotion(nullptr);
        for (const shared_str &motion : m_Motions)
            if (ImGui::Selectable(*motion, !xr_strcmp(current, *motion)))
                m_Visual.PlayMotion(*motion);
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

CPreviewDrawable *UIBigPreview::Drawable()
{
    switch (m_Kind)
    {
    case ikModel:
    case ikParticles: return m_Visual.Get() ? &m_Visual : nullptr;
    case ikGroup: return m_Group.Count() ? &m_Group : nullptr;
    default: return nullptr;
    }
}

void UIBigPreview::Open(LPCSTR key, const ImVec2 &min, const ImVec2 &max)
{
    if (!key || !key[0])
        return;
    m_SourceMin = min;
    m_SourceMax = max;
    if (m_Key != key)
    {
        Release();
        m_Key = key;
        LPCSTR name = key;
        if (!strncmp(key, "tex:", 4))
        {
            name = key + 4;
            m_Kind = 4;
            string_path path;
            FS.update_path(path, _game_textures_, name);
            xr_strcat(path, ".dds");
            u32 w = 0, h = 0;
            m_Texture = CObjectPreview::LoadImage(path, w, h);
            m_TextureSize = ImVec2(float(w), float(h));
            m_Failed = !m_Texture;
        }
        else
        {
            const EIconKind kind = IconKind(key, name);
            m_Kind = kind;
            if (kind == ikModel || kind == ikParticles)
            {
                m_Failed = !m_Visual.Set(kind == ikModel ? CPreviewVisual::vkModel : CPreviewVisual::vkParticles, name);
                m_Visual.Motions(m_Motions);
            }
            else if (kind == ikGroup)
                m_Failed = !m_Group.Set(name);
            else
                m_Failed = !m_Object.Set(name);
        }
        m_Name = name;
        m_Switch = 0.f;
    }
    m_Open = true;
    m_Focus = true;
    // The object turns to the viewer while the window grows
    m_Orbit.wanted = CObjectPreview::SCamera();
    m_Orbit.current = m_Orbit.wanted;
    m_Orbit.current.yaw -= 2.2f;
    m_Orbit.current.zoom = 1.7f;
    m_Options.lightYaw = CObjectPreview::SOptions().lightYaw;
    m_Options.lightPitch = CObjectPreview::SOptions().lightPitch;
}

void UIBigPreview::Close()
{
    m_Open = false;
}

void UIBigPreview::CloseImmediately()
{
    if (!IsOpen())
        return;
    m_Open = false;
    m_Position = m_Velocity = 0.f;
    Release();
    XrUIManager::BlockShortcuts(false);
}

void UIBigPreview::Animate(float dt)
{
    // Spring: continuous when the window is closed in the middle of opening.
    // Opening overshoots a little, closing doesn't.
    const float target = m_Open ? 1.f : 0.f;
    const float frequency = m_Open ? 15.f : 20.f;
    const float damping = m_Open ? 0.78f : 1.f;
    for (float rest = dt; rest > 0.f; rest -= 0.004f)
    {
        const float step = rest < 0.004f ? rest : 0.004f;
        const float force = frequency * frequency * (target - m_Position) - 2.f * damping * frequency * m_Velocity;
        m_Velocity += force * step;
        m_Position += m_Velocity * step;
    }
    if (m_Open && _abs(m_Position - 1.f) < 0.0005f && _abs(m_Velocity) < 0.005f)
    {
        m_Position = 1.f;
        m_Velocity = 0.f;
    }
    if (!m_Open && m_Position < 0.004f)
    {
        m_Position = m_Velocity = 0.f;
        Release();
    }
    // Particles and animations live in the window
    if (m_Kind == ikParticles || m_Kind == ikModel)
        m_Visual.Update(dt);
    m_Switch = Saturate(m_Switch + dt / 0.35f);
    m_Orbit.Update(dt);
    if (m_AutoRotate && m_Open)
        m_Orbit.wanted.yaw += dt * 0.6f;
}

void UIBigPreview::Draw()
{
    if (!IsOpen())
        return;
    ImGuiIO &io = ImGui::GetIO();
    const float dt = io.DeltaTime < 0.05f ? io.DeltaTime : 0.05f;
    Animate(dt);
    XrUIManager::BlockShortcuts(IsOpen());
    if (!IsOpen())
        return;

    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->Pos);
    ImGui::SetNextWindowSize(viewport->Size);
    ImGui::SetNextWindowViewport(viewport->ID);
    if (m_Focus)
        ImGui::SetNextWindowFocus();
    m_Focus = false;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
    const bool visible = ImGui::Begin("##big_preview", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar(3);
    if (visible)
    {
        const float position = Saturate(m_Position);
        ImDrawList *list = ImGui::GetWindowDrawList();
        list->AddRectFilled(viewport->Pos, ImVec2(viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y),
            IM_COL32(0, 0, 0, int(165 * position)));

        const ImVec2 size(viewport->Size.x * 0.80f, viewport->Size.y * 0.84f);
        const ImVec2 targetMin(viewport->Pos.x + (viewport->Size.x - size.x) * 0.5f, viewport->Pos.y + (viewport->Size.y - size.y) * 0.5f);
        const ImVec2 targetMax(targetMin.x + size.x, targetMin.y + size.y);
        const ImVec2 min = Mix(m_SourceMin, targetMin, m_Position);
        const ImVec2 max = Mix(m_SourceMax, targetMax, m_Position);

        // Click outside of the panel
        if (m_Open && position > 0.9f && ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
            !ImGui::IsMouseHoveringRect(min, max))
            Close();

        const float rounding = 4.f + 6.f * position;
        list->AddRectFilled(ImVec2(min.x - 1, min.y + 6), ImVec2(max.x + 1, max.y + 10), IM_COL32(0, 0, 0, int(90 * position)), rounding + 4.f);
        list->AddRectFilled(min, max, Fade(ImGuiCol_WindowBg, 1.f) | IM_COL32(0, 0, 0, 255), rounding);
        list->AddRect(min, max, Fade(ImGuiCol_Border, 1.f), rounding, 0, 1.f);
        DrawContent(list, min, max, Saturate((position - 0.55f) / 0.4f));

        if (m_Open && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            Close();
    }
    ImGui::End();
}

void UIBigPreview::DrawContent(ImDrawList *list, const ImVec2 &min, const ImVec2 &max, float alpha)
{
    ImGuiIO &io = ImGui::GetIO();
    // Bars and the side panel slide out when the window is nearly opened
    const float header = HeaderHeight * alpha, footer = FooterHeight * alpha;
    const float info = (max.x - min.x > InfoWidth * 2.5f ? InfoWidth : 0.f) * alpha;
    const ImVec2 imageMin(min.x + 1, min.y + header), imageMax(max.x - info - 1, max.y - footer);
    const ImVec2 imageSize(imageMax.x - imageMin.x, imageMax.y - imageMin.y);
    if (imageSize.x < 8.f || imageSize.y < 8.f)
        return;
    const bool interactive = m_Open && alpha > 0.8f;

    if (interactive)
    {
        ImGui::SetCursorScreenPos(imageMin);
        ImGui::InvisibleButton("##view", imageSize,
            ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
        if (ImGui::IsItemActive())
        {
            const ImVec2 d = io.MouseDelta;
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && io.KeyShift)
            {
                m_Options.lightYaw += d.x * 0.01f;
                m_Options.lightPitch -= d.y * 0.01f;
                clamp(m_Options.lightPitch, 0.1f, 1.5f);
            }
            else if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
                m_Orbit.Rotate(d.x, d.y);
            else
                m_Orbit.Pan(d.x * 2.f / imageSize.y, d.y * 2.f / imageSize.y);
        }
        if (ImGui::IsItemHovered())
        {
            if (io.MouseWheel != 0.f)
                m_Orbit.Zoom(io.MouseWheel);
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                m_Orbit.Reset();
        }
    }

    // Rendered with supersampling
    float quality = 1.5f;
    const float largest = imageSize.x > imageSize.y ? imageSize.x : imageSize.y;
    if (largest * quality > 2560.f)
        quality = 2560.f / largest;
    // The size is rounded while the window is moving, otherwise targets are recreated every frame
    const u32 step = m_Position == 1.f ? 2 : 128;
    const u32 width = (u32(imageSize.x * quality) + step - 1) / step * step;
    const u32 height = (u32(imageSize.y * quality) + step - 1) / step * step;
    bool rendered = false;
    if (!m_Failed && m_Kind == 4)
    {
        // A texture: as large as it fits, on a checker so its alpha is visible
        list->PushClipRect(imageMin, imageMax, true);
        const float fit = _min((imageMax.x - imageMin.x - 40.f) / m_TextureSize.x, (imageMax.y - imageMin.y - 40.f) / m_TextureSize.y);
        const float scale = _min(fit, 4.f) / _max(0.05f, m_Orbit.current.zoom); // the wheel zooms the picture
        const ImVec2 size(m_TextureSize.x * scale, m_TextureSize.y * scale);
        const ImVec2 c((imageMin.x + imageMax.x) * 0.5f, (imageMin.y + imageMax.y) * 0.5f);
        const ImVec2 a(c.x - size.x * 0.5f, c.y - size.y * 0.5f), b(c.x + size.x * 0.5f, c.y + size.y * 0.5f);
        const float cell = 12.f;
        for (float y = a.y; y < b.y; y += cell)
            for (float x = a.x; x < b.x; x += cell)
                list->AddRectFilled(ImVec2(x, y), ImVec2(_min(x + cell, b.x), _min(y + cell, b.y)),
                    (int((x - a.x) / cell) + int((y - a.y) / cell)) & 1 ? IM_COL32(70, 70, 70, int(255 * alpha)) : IM_COL32(50, 50, 50, int(255 * alpha)));
        list->AddImage(m_Texture, a, b, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * m_Switch * alpha)));
        list->PopClipRect();
        rendered = true;
    }
    else if (!m_Failed)
    {
        CPreviewDrawable *drawable = Drawable();
        rendered = drawable ? m_Preview.Render(drawable, width, height, m_Orbit.current, m_Options)
                            : m_Preview.Render(m_Object.Get(), width, height, m_Orbit.current, m_Options);
    }

    list->PushClipRect(imageMin, imageMax, true);
    if (m_Kind == 4 && rendered)
    {
    }
    else if (rendered)
        list->AddImage(m_Preview.Texture(), imageMin, imageMax, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * m_Switch)));
    else
    {
        LPCSTR text = "The object can't be displayed";
        const ImVec2 size = ImGui::CalcTextSize(text);
        list->AddText(ImVec2((imageMin.x + imageMax.x - size.x) * 0.5f, (imageMin.y + imageMax.y - size.y) * 0.5f), Fade(ImGuiCol_TextDisabled, alpha), text);
    }
    list->PopClipRect();
    if (alpha <= 0.f)
        return;

    // Header
    const float pad = 14.f;
    list->AddLine(ImVec2(min.x, min.y + header), ImVec2(max.x, min.y + header), Fade(ImGuiCol_Border, alpha));
    list->PushClipRect(min, ImVec2(max.x, min.y + header), true);
    const xr_string name = XrUIManager::ConvertCP1251ToUTF8(Name());
    const size_t slash = name.rfind('\\');
    const xr_string title = slash == xr_string::npos ? name : name.substr(slash + 1);
    const xr_string folder = slash == xr_string::npos ? xr_string() : name.substr(0, slash);
    const float line = ImGui::GetTextLineHeight();
    const float textY = min.y + (header - line) * 0.5f;
    list->AddText(ImVec2(min.x + pad, textY), Fade(ImGuiCol_Text, alpha), title.c_str());
    list->AddText(ImVec2(min.x + pad * 2 + ImGui::CalcTextSize(title.c_str()).x, textY), Fade(ImGuiCol_TextDisabled, alpha), folder.c_str());
    list->PopClipRect();

    const ImVec2 cross(max.x - header * 0.5f - 2.f, min.y + header * 0.5f);
    bool hovered = false;
    if (interactive)
    {
        ImGui::SetCursorScreenPos(ImVec2(cross.x - 15, cross.y - 15));
        if (ImGui::InvisibleButton("##close", ImVec2(30, 30)))
            Close();
        hovered = ImGui::IsItemHovered();
    }
    if (hovered)
        list->AddCircleFilled(cross, 15.f, IM_COL32(200, 50, 50, int(220 * alpha)), 24);
    const ImU32 crossColor = Fade(ImGuiCol_Text, alpha);
    list->AddLine(ImVec2(cross.x - 5, cross.y - 5), ImVec2(cross.x + 5, cross.y + 5), crossColor, 1.6f);
    list->AddLine(ImVec2(cross.x + 5, cross.y - 5), ImVec2(cross.x - 5, cross.y + 5), crossColor, 1.6f);

    // Footer
    list->AddLine(ImVec2(min.x, imageMax.y), ImVec2(max.x, imageMax.y), Fade(ImGuiCol_Border, alpha));
    if (interactive)
    {
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * alpha);
        ImGui::SetCursorScreenPos(ImVec2(min.x + pad, imageMax.y + (footer - ImGui::GetFrameHeight()) * 0.5f));
        ToggleButton("Rotate", m_AutoRotate);
        ImGui::SameLine();
        ToggleButton("Wireframe", m_Options.wireframe);
        ImGui::SameLine();
        ToggleButton("Grid", m_Options.grid);
        ImGui::SameLine();
        if (ImGui::Button("Reset view"))
        {
            m_Orbit.Reset();
            m_Options.lightYaw = CObjectPreview::SOptions().lightYaw;
            m_Options.lightPitch = CObjectPreview::SOptions().lightPitch;
        }
        ImGui::SameLine(0, 20);
        LPCSTR hint = "LMB rotate   RMB pan   Wheel zoom   Shift+LMB light   Double click reset   Esc close";
        if (ImGui::GetCursorScreenPos().x + ImGui::CalcTextSize(hint).x < max.x - pad)
        {
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", hint);
        }
        ImGui::PopStyleVar();
    }
    if (info > 1.f)
    {
        if (m_Kind == ikModel && !m_Motions.empty())
            DrawMotions(ImVec2(imageMax.x, imageMin.y), ImVec2(max.x, imageMax.y), alpha);
        else
            DrawInfo(ImVec2(imageMax.x, imageMin.y), ImVec2(max.x, imageMax.y), alpha);
    }
}

void UIBigPreview::DrawInfo(const ImVec2 &min, const ImVec2 &max, float alpha)
{
    ImGui::GetWindowDrawList()->AddLine(min, ImVec2(min.x, max.y), Fade(ImGuiCol_Border, alpha));
    CEditableObject *object = m_Kind == ikObject ? m_Object.Get() : nullptr;
    if (!object)
        return;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * alpha);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 10));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::SetCursorScreenPos(ImVec2(min.x + 1, min.y + 1));
    if (ImGui::BeginChild("##info", ImVec2(max.x - min.x - 2, max.y - min.y - 2), false, ImGuiWindowFlags_AlwaysUseWindowPadding))
    {
        Fvector size;
        object->GetBox().getsize(size);
        ImGui::TextDisabled("Size");
        ImGui::Text("%.2f x %.2f x %.2f m", size.x, size.y, size.z);
        ImGui::Spacing();
        ImGui::TextDisabled("Geometry");
        ImGui::Text("%d faces, %d vertices", object->GetFaceCount(), object->GetVertexCount());
        ImGui::Text("%d meshes, %d bones", object->MeshCount(), object->BoneCount());
        ImGui::Spacing();
        ImGui::TextDisabled("Materials (%d)", object->SurfaceCount());
        ImGui::Separator();
        SurfaceVec &surfaces = object->Surfaces();
        for (CSurface *surface : surfaces)
        {
            ImGui::TextWrapped("%s", XrUIManager::ConvertCP1251ToUTF8(surface->_Texture()).c_str());
            ImGui::TextDisabled("%s", XrUIManager::ConvertCP1251ToUTF8(surface->_ShaderName()).c_str());
            ImGui::Spacing();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}
