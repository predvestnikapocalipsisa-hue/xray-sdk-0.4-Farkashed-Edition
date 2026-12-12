#include "stdafx.h"
#include "../Scene/ViewportOptimization.h"
#include "../LevelEditor/color_editor.h"
#include "UISceneTabBar.h"
#include "UIContentBrowser.h" 
#include "UIWorkspace.h"
#include "UICommandPalette.h"
#include "UIStatusBar.h"
#include "../Recovery/UILevelRecovery.h"

UIMainMenuForm::UIMainMenuForm()
{
    Colors::LoadSettings();
    Colors::UpdateImGuiStyle();


    m_ContentBrowser = xr_new<UIContentBrowser>();
    // The bottom drawer of the workspace
    m_ContentBrowser->Show();
}

void UIMainMenuForm::ShowAppearance() { Colors::Enable(); }

UIMainMenuForm::~UIMainMenuForm()
{
    UILevelRecovery::Shutdown();
    xr_delete(m_ContentBrowser);
}

void UIMainMenuForm::Draw()
{

    LUI->DrawOGSRSceneOptions();
    if (ImGui::BeginMainMenuBar())
    {
        // ---- File: levels and their files
        if (ImGui::BeginMenu("File"))
        {
            if (ImGui::MenuItem("New Level", CommandShortcutText(COMMAND_CLEAR).c_str()))
            {
                ExecCommand(COMMAND_CLEAR);
            }
            if (ImGui::MenuItem("Open Level...", CommandShortcutText(COMMAND_LOAD).c_str()))
            {
                ExecCommand(COMMAND_LOAD);
            }
            if (ImGui::BeginMenu("Open Recent", !EPrefs->scene_recent_list.empty()))
            {
                for (const auto &recentPath : EPrefs->scene_recent_list)
                {
                    if (ImGui::MenuItem(recentPath.c_str(), ""))
                    {
                        // Loading updates the recent list and may invalidate its elements.
                        const xr_string path = recentPath;
                        ExecCommand(COMMAND_LOAD, path);
                    }
                }
                ImGui::EndMenu();
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Save", CommandShortcutText(COMMAND_SAVE).c_str()))
            {
                ExecCommand(COMMAND_SAVE);
            }
            if (ImGui::MenuItem("Save As...", CommandShortcutText(COMMAND_SAVE, 1).c_str()))
                ExecCommand(COMMAND_SAVE, 0, 1);
            if (ImGui::MenuItem("Close Level", nullptr))
                UISceneTabBar::RequestClose(UISceneTabBar::s_activeIdx);
            ImGui::Separator();
            if (ImGui::BeginMenu("Compiled Level"))
            {
                if (ImGui::MenuItem("Open Compiled Level...", nullptr, false, UILevelRecovery::CanOpenCompiledLevel()))
                    UILevelRecovery::OpenCompiledLevel();
                if (ImGui::MenuItem("Recover Sources from Compiled Level..."))
                    UILevelRecovery::Open();
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Import"))
            {
                if (ImGui::MenuItem("Objects from Selection File..."))
                    ExecCommand(COMMAND_LOAD_SELECTION);
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Export"))
            {
                if (ImGui::MenuItem("Selection to Selection File..."))
                    ExecCommand(COMMAND_SAVE_SELECTION);
                ImGui::Separator();
                if (ImGui::MenuItem("Level as OBJ..."))
                    Scene->ExportObj(false);
                if (ImGui::MenuItem("Selection as OBJ..."))
                    Scene->ExportObj(true);
                ImGui::EndMenu();
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Exit"))
                ExecCommand(COMMAND_QUIT);
            ImGui::EndMenu();
        }

        // ---- Edit: history, clipboard, selection, settings
        if (ImGui::BeginMenu("Edit"))
        {
            if (ImGui::MenuItem("Undo", CommandShortcutText(COMMAND_UNDO).c_str()))
                ExecCommand(COMMAND_UNDO);
            if (ImGui::MenuItem("Redo", CommandShortcutText(COMMAND_REDO).c_str()))
                ExecCommand(COMMAND_REDO);
            ImGui::Separator();
            if (ImGui::MenuItem("Cut", CommandShortcutText(COMMAND_CUT).c_str()))
                ExecCommand(COMMAND_CUT);
            if (ImGui::MenuItem("Copy", CommandShortcutText(COMMAND_COPY).c_str()))
                ExecCommand(COMMAND_COPY);
            if (ImGui::MenuItem("Paste", CommandShortcutText(COMMAND_PASTE).c_str()))
                ExecCommand(COMMAND_PASTE);
            if (ImGui::MenuItem("Delete", CommandShortcutText(COMMAND_DELETE_SELECTION).c_str()))
                ExecCommand(COMMAND_DELETE_SELECTION);
            ImGui::Separator();
            if (ImGui::MenuItem("Select All", CommandShortcutText(COMMAND_SELECT_ALL).c_str()))
                ExecCommand(COMMAND_SELECT_ALL);
            if (ImGui::MenuItem("Deselect All", CommandShortcutText(COMMAND_DESELECT_ALL).c_str()))
                ExecCommand(COMMAND_DESELECT_ALL);
            if (ImGui::MenuItem("Invert Selection", CommandShortcutText(COMMAND_INVERT_SELECTION_ALL).c_str()))
                ExecCommand(COMMAND_INVERT_SELECTION_ALL);
            ImGui::Separator();
            if (ImGui::MenuItem("Hide Selected"))
                ExecCommand(COMMAND_HIDE_SEL, FALSE);
            if (ImGui::MenuItem("Hide Unselected"))
                ExecCommand(COMMAND_HIDE_UNSEL);
            if (ImGui::MenuItem("Show All"))
                ExecCommand(COMMAND_HIDE_ALL, TRUE);
            ImGui::Separator();
            if (ImGui::MenuItem("Preferences...", CommandShortcutText(COMMAND_EDITOR_PREF).c_str()))
                ExecCommand(COMMAND_EDITOR_PREF);
            ImGui::EndMenu();
        }

        // ---- View: how the scene is shown
        if (ImGui::BeginMenu("View"))
        {
            if (ImGui::MenuItem("Frame All", CommandShortcutText(COMMAND_ZOOM_EXTENTS).c_str()))
                ExecCommand(COMMAND_ZOOM_EXTENTS, FALSE);
            if (ImGui::MenuItem("Frame Selection", CommandShortcutText(COMMAND_ZOOM_EXTENTS, TRUE).c_str()))
                ExecCommand(COMMAND_ZOOM_EXTENTS, TRUE);
            ImGui::Separator();
            if (ImGui::BeginMenu("Render Resolution"))
            {
                static bool selected[4] = {false, false, true, false};
                static const char *names[4] = {"25%", "50%", "100%", "200%"};
                static const float scales[4] = {1 / 4.f, 1 / 2.f, 1.f, 2.f};
                for (int i = 0; i < 4; ++i)
                    if (ImGui::MenuItem(names[i], "", &selected[i]))
                    {
                        for (int j = 0; j < 4; ++j)
                            selected[j] = j == i;
                        UI->SetRenderQuality(scales[i]);
                        UI->RedrawScene();
                    }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Display Mode"))
            {
                bool fill[3] = {EDevice.dwFillMode == D3DFILL_POINT, EDevice.dwFillMode == D3DFILL_WIREFRAME, EDevice.dwFillMode == D3DFILL_SOLID};
                if (ImGui::MenuItem("Solid", "", &fill[2]))
                    EDevice.dwFillMode = D3DFILL_SOLID, UI->RedrawScene();
                if (ImGui::MenuItem("Wireframe", "", &fill[1]))
                    EDevice.dwFillMode = D3DFILL_WIREFRAME, UI->RedrawScene();
                if (ImGui::MenuItem("Points", "", &fill[0]))
                    EDevice.dwFillMode = D3DFILL_POINT, UI->RedrawScene();
                ImGui::Separator();
                bool shade[2] = {EDevice.dwShadeMode == D3DSHADE_FLAT, EDevice.dwShadeMode == D3DSHADE_GOURAUD};
                if (ImGui::MenuItem("Smooth Shading", "", &shade[1]))
                    EDevice.dwShadeMode = D3DSHADE_GOURAUD, UI->RedrawScene();
                if (ImGui::MenuItem("Flat Shading", "", &shade[0]))
                    EDevice.dwShadeMode = D3DSHADE_FLAT, UI->RedrawScene();
                ImGui::Separator();
                bool edges = psDeviceFlags.test(rsEdgedFaces);
                if (ImGui::MenuItem("Wireframe over Solid", "", &edges))
                    psDeviceFlags.set(rsEdgedFaces, edges), UI->RedrawScene();
                ImGui::EndMenu();
            }
            ImGui::Separator();
            // One switch per line: the flag, its name and what it redraws
            const auto flag = [](LPCSTR name, u32 bit, bool redraw) {
                bool on = psDeviceFlags.test(bit);
                if (ImGui::MenuItem(name, "", &on))
                {
                    psDeviceFlags.set(bit, on);
                    if (redraw)
                        UI->RedrawScene();
                }
            };
            flag("Textures", rsRenderTextures, true);
            flag("Lighting", rsLighting, true);
            if (ImGui::MenuItem("Object Instancing", nullptr, &ViewportOptimization::InstancingEnabled())) UI->RedrawScene();
            if (ImGui::MenuItem("Occlusion Culling", nullptr, &ViewportOptimization::OcclusionEnabled()))
            { ViewportOptimization::Invalidate(Scene); UI->RedrawScene(); }
            if (ImGui::IsItemHovered())
            {
                const auto stats = ViewportOptimization::GetStatistics(Scene);
                ImGui::BeginTooltip();
                ImGui::Text("Hidden objects: %u / %u eligible", stats.hidden, stats.candidates);
                ImGui::Text("Visibility tests: %u issued, %u pending", stats.issued, stats.pending);
                if (!stats.available) ImGui::TextUnformatted("GPU visibility queries are unavailable");
                else if (!stats.stable) ImGui::TextUnformatted("Waiting for the camera to stop");
                ImGui::EndTooltip();
            }
            flag("Fog", rsFog, true);
            flag("Linear Texture Filtering", rsFilterLinear, true);
            ImGui::Separator();
            flag("Grid", rsDrawGrid, true);
            flag("Safe Frame", rsDrawSafeRect, true);
            flag("Statistics", rsStatistic, true);
            ImGui::Separator();
            flag("Real-Time Rendering", rsRenderRealTime, false);
            flag("Mute Sounds", rsMuteSounds, false);
            {
                bool hardware = !HW.Caps.bForceGPU_SW;
                if (ImGui::MenuItem("Hardware Rendering", "", &hardware))
                {
                    HW.Caps.bForceGPU_SW = !hardware;
                    UI->Resize();
                }
            }
            ImGui::EndMenu();
        }

        // ---- Level: checks and information
        if (ImGui::BeginMenu("Level"))
        {
            if (ImGui::MenuItem("Validate Level"))
                ExecCommand(COMMAND_VALIDATE_SCENE);
            if (ImGui::BeginMenu("Validation Options"))
            {
                ImGui::MenuItem("Auto-fix Duplicate Group Objects", nullptr, &ESceneObjectTool::AutoRepairGroupDuplicates());
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Merge identical group/standalone objects during validation. Preserves groups and sector links; Undo is available. Different rotations, scales and materials are kept.");
                ImGui::MenuItem("Auto-fix Unassociated Meshes", nullptr, &EScene::AutoRepairValidation());
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Assign free meshes to the default sector before validation. Undo is available.");
                ImGui::MenuItem("Skip Unassociated Faces Check", nullptr, &EScene::BypassUnassociatedValidation());
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Session only. Leaves geometry unchanged; other validation errors still fail.");
                ImGui::MenuItem("Auto-fix OGSR Navigation", nullptr, &CLevelMain::AutoRepairOGSRNavigation());
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Session only. Normalize export normals, omit invalid nodes and disconnect their links. Original AI Map is unchanged.");
                ImGui::EndMenu();
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Level Statistics..."))
            {
                ExecCommand(COMMAND_CLEAR_SCENE_SUMMARY);
                ExecCommand(COMMAND_COLLECT_SCENE_SUMMARY);
                ExecCommand(COMMAND_SHOW_SCENE_SUMMARY);
            }
            if (ImGui::MenuItem("Find Texture Usage..."))
                ExecCommand(COMMAND_SCENE_HIGHLIGHT_TEXTURE);
            ImGui::Separator();
            if (ImGui::MenuItem("Clear Debug Markers"))
                ExecCommand(COMMAND_CLEAR_DEBUG_DRAW);
            ImGui::EndMenu();
        }

        // ---- Build: compilation of the level
        if (ImGui::BeginMenu("Build"))
        {
            if (ImGui::MenuItem("Build Level", CommandShortcutText(COMMAND_BUILD).c_str()))
                ExecCommand(COMMAND_BUILD);
            ImGui::Separator();
            if (ImGui::MenuItem("Build Game Data (level.spawn, ways)"))
                ExecCommand(COMMAND_MAKE_GAME);
            if (ImGui::MenuItem("Build Details"))
                ExecCommand(COMMAND_MAKE_DETAILS);
            if (ImGui::MenuItem("Build AI Map"))
                ExecCommand(COMMAND_MAKE_AIMAP);
            if (ImGui::MenuItem("Build Occlusion (HOM)"))
                ExecCommand(COMMAND_MAKE_HOM);
            if (ImGui::MenuItem("Build Sound Occlusion (SOM)"))
                ExecCommand(COMMAND_MAKE_SOM);
            ImGui::Separator();
            if (ImGui::BeginMenu("Compiler Errors"))
            {
                if (ImGui::MenuItem("Load Error List..."))
                    ExecCommand(COMMAND_IMPORT_COMPILER_ERROR);
                if (ImGui::MenuItem("Save Error List..."))
                    ExecCommand(COMMAND_EXPORT_COMPILER_ERROR);
                ImGui::Separator();
                if (ImGui::MenuItem("Clear Error List"))
                    ExecCommand(COMMAND_CLEAR_DEBUG_DRAW);
                ImGui::EndMenu();
            }
            ImGui::EndMenu();
        }

        // ---- Game: the level in the game engine
        if (ImGui::BeginMenu("Game"))
        {
            if (ImGui::MenuItem("Play in OGSR"))
                LUI->StartOGSRPreview();
            if (ImGui::MenuItem("In-Game Materials and Lighting..."))
                LUI->OpenOGSRSceneOptions();
            ImGui::Separator();
            if (ImGui::MenuItem("Check OGSR Compatibility"))
                LUI->ValidateOGSRBridge();
            ImGui::EndMenu();
        }

        // ---- Tools: other editors and resources
        if (ImGui::BeginMenu("Tools"))
        {
            if (ImGui::MenuItem("Object Library..."))
                ExecCommand(COMMAND_LIBRARY_EDITOR);
            if (ImGui::MenuItem("Image Editor..."))
                ExecCommand(COMMAND_IMAGE_EDITOR);
            if (ImGui::MenuItem("Sound Editor..."))
                ExecCommand(COMMAND_SOUND_EDITOR);
            if (ImGui::MenuItem("Light Animation Editor..."))
                ExecCommand(COMMAND_LIGHTANIM_EDITOR);
            if (ImGui::MenuItem("Minimap Editor..."))
                ExecCommand(COMMAND_MINIMAP_EDITOR);
            ImGui::Separator();
            if (ImGui::BeginMenu("Gamedata Hot Reload"))
            {
                bool enabled = GamedataHotReload::Enabled();
                if (ImGui::MenuItem("Automatic Reload", nullptr, &enabled)) GamedataHotReload::SetEnabled(enabled);
                if (ImGui::MenuItem("Reload Now")) GamedataHotReload::Request();
                ImGui::Separator();
                ImGui::TextWrapped("%s", GamedataHotReload::Status());
                ImGui::TextWrapped("Lua classes and character profiles update after closing scenes with spawn objects. Existing scene properties are preserved.");
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Objects"))
            {
                if (ImGui::MenuItem("Reload Objects"))
                    ExecCommand(COMMAND_RELOAD_OBJECTS);
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Textures"))
            {
                if (ImGui::MenuItem("Reload Textures"))
                    ExecCommand(COMMAND_RELOAD_TEXTURES);
                if (ImGui::MenuItem("Synchronize Textures"))
                    ExecCommand(COMMAND_REFRESH_TEXTURES);
                if (ImGui::MenuItem("Find New Textures"))
                    ExecCommand(COMMAND_CHECK_TEXTURES);
                ImGui::Separator();
                if (ImGui::MenuItem("Rewrite All THM Files"))
                {
                    FS_FileSet files;
                    FS.file_list(files, _textures_, FS_ListFiles, "*.thm");
                    for (FS_FileSet::iterator I = files.begin(); I != files.end(); ++I)
                    {
                        ETextureThumbnail *TH = xr_new<ETextureThumbnail>((*I).name.c_str(), false);
                        TH->Load((*I).name.c_str(), _textures_);
                        TH->Save();
                        xr_delete(TH);
                    }
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Sounds"))
            {
                if (ImGui::MenuItem("Synchronize Sounds"))
                    ExecCommand(COMMAND_SYNC_SOUNDS);
                ImGui::Separator();
                if (ImGui::MenuItem("Reload Sound Environments"))
                    ExecCommand(COMMAND_REFRESH_SOUND_ENVS);
                if (ImGui::MenuItem("Rebuild Sound Environment Geometry"))
                    ExecCommand(COMMAND_REFRESH_SOUND_ENV_GEOMETRY);
                ImGui::EndMenu();
            }
            ImGui::EndMenu();
        }

        Colors::Render();
        Colors::UpdateImGuiStyle();

        // ---- Window: panels of the workspace
        if (ImGui::BeginMenu("Window"))
        {
            {
                bool selected = !MainForm->GetPropertiesFrom()->IsClosed();
                if (ImGui::MenuItem("Inspector", "", &selected))
                {
                    if (selected)
                        MainForm->GetPropertiesFrom()->Open();
                    else
                        MainForm->GetPropertiesFrom()->Close();
                }
            }
            {
                bool selected = UIObjectList::IsOpen();
                if (ImGui::MenuItem("Object List", "", &selected))
                {
                    if (selected)
                        UIObjectList::Show();
                    else
                        UIObjectList::Close();
                }
            }
            {
                bool visible = m_ContentBrowser->IsVisible();
                if (ImGui::MenuItem("Content Browser", "", &visible))
                {
                    if (visible)
                        m_ContentBrowser->Show();
                    else
                        m_ContentBrowser->Hide();
                }
            }
            {
                bool selected = AllowLogCommands();
                if (ImGui::MenuItem("Log", "", &selected))
                    ExecCommand(COMMAND_LOG_COMMANDS);
            }
            ImGui::Separator();
            {
                bool selected = Colors::IsOpen();
                if (ImGui::MenuItem("Appearance...", "Ins", &selected))
                {
                    if (selected)
                        Colors::Enable();
                    else
                        Colors::Disable();
                }
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Reset Layout"))
                UIWorkspace::ResetRequested() = true;
            ImGui::EndMenu();
        }

        // ---- Help
        if (ImGui::BeginMenu("Help"))
        {
            if (ImGui::MenuItem("Command Palette", "Ctrl+Space"))
                UICommandPalette::Open();
            ImGui::Separator();
            if (ImGui::MenuItem("About X-Ray SDK"))
                XrUIManager::ShowAbout();
            ImGui::EndMenu();
        }
        ImGui::EndMainMenuBar();
    }

    if (m_ContentBrowser)
        m_ContentBrowser->Draw();
    UILevelRecovery::Draw();
}
