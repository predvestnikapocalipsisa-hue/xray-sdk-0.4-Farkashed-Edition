// Legacy xr_map/xr_multimap use a pre-C++17 allocator value_type. Keep their
// existing ABI in this translation unit while using std::filesystem below.
#define _ENFORCE_MATCHING_ALLOCATORS 0
#include "stdafx.h"
#include "XrlWorkspace.h"
#include "XrlContainer.h"

#include <commdlg.h>
#include <shellapi.h>
#include <commctrl.h>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>

#pragma comment(lib, "comctl32.lib")

namespace Xrl
{
namespace
{
    namespace fs = std::filesystem;

    void Check(bool condition, const std::string& error)
    {
        if (!condition) throw std::runtime_error("XRL: " + error);
    }

    // All paths passed to the legacy editor must round-trip through its code page.
    std::string EditorPath(const fs::path& path)
    {
        const auto wide = path.wstring();
        const bool utf8 = GetACP() == CP_UTF8;
        BOOL substituted = FALSE;
        const DWORD flags = utf8 ? 0 : WC_NO_BEST_FIT_CHARS;
        const int length = WideCharToMultiByte(CP_ACP, flags, wide.c_str(), -1,
            nullptr, 0, nullptr, utf8 ? nullptr : &substituted);
        Check(length > 0 && length < sizeof(string_path) && !substituted,
            "path cannot be represented by the editor: " + path.u8string());
        std::string result(length, '\0');
        WideCharToMultiByte(CP_ACP, flags, wide.c_str(), -1, &result[0], length,
            nullptr, utf8 ? nullptr : &substituted);
        Check(!substituted, "unsupported characters in path");
        result.pop_back();
        return result;
    }

    class Scratch
    {
    public:
        fs::path path;
        explicit Scratch(const fs::path& parent)
        {
            fs::create_directories(parent);
            for (unsigned i = 0; i < 100; ++i)
            {
                const auto name = L"xrl_" + std::to_wstring(GetCurrentProcessId()) + L"_" +
                    std::to_wstring(GetTickCount64()) + L"_" + std::to_wstring(i);
                const auto candidate = parent / name;
                if (fs::create_directory(candidate))
                {
                    path = fs::canonical(candidate);
                    return;
                }
            }
            throw std::runtime_error("XRL: cannot create a private workspace");
        }
        ~Scratch()
        {
            // path is the exact directory created above, never an archive-supplied path.
            std::error_code ignored;
            if (!path.empty()) fs::remove_all(path, ignored);
        }
        Scratch(const Scratch&) = delete;
        Scratch& operator=(const Scratch&) = delete;
    };

    std::unique_ptr<Scratch> workspace;
    fs::path startupArchive;
    bool consumed = false;

    bool ResourceAlias(const std::string& alias)
    {
        if (alias.size() < 3 || alias.front() != '$' || alias.back() != '$') return false;
        for (std::size_t i = 1; i + 1 < alias.size(); ++i)
            if (!((alias[i] >= 'a' && alias[i] <= 'z') || (alias[i] >= '0' && alias[i] <= '9') || alias[i] == '_'))
                return false;
        static const std::set<std::string> infrastructure = {
            "$app_root$", "$fs_root$", "$server_root$", "$local_root$", "$logs$", "$temp$", "$maps$",
            "$import$", "$build_copy$", "$level$", "$game_levels$", "$game_saves$", "$screenshots$",
            "$app_data_root$", "$game_spawn$", "$game_ai$"
        };
        return infrastructure.count(alias) == 0;
    }

    bool Within(const fs::path& path, const fs::path& parent)
    {
        const auto relative = path.lexically_relative(parent);
        if (relative.empty()) return false;
        for (const auto& part : relative) if (part == "..") return false;
        return true;
    }

    void WriteText(const fs::path& path, const std::string& value)
    {
        fs::create_directories(path.parent_path());
        std::ofstream file(path, std::ios::binary);
        file.write(value.data(), value.size());
        file.close();
        Check(bool(file), "cannot write workspace metadata");
    }

    std::string ReadText(const fs::path& path, std::uintmax_t limit)
    {
        Check(fs::is_regular_file(path) && fs::file_size(path) <= limit, "missing/oversized metadata: " + path.u8string());
        std::ifstream file(path, std::ios::binary);
        std::string result(std::size_t(fs::file_size(path)), '\0');
        file.read(result.empty() ? nullptr : &result[0], result.size());
        Check(bool(file), "cannot read workspace metadata");
        return result;
    }

    struct ProgressBar
    {
        SPBItem* item;
        explicit ProgressBar(const char* caption) : item(UI->ProgressStart(1.f, caption)) {}
        ~ProgressBar() { UI->ProgressEnd(item); }
        void Update(const std::string& name, std::size_t index, std::size_t count)
        {
            item->Info(name.c_str());
            item->Update(float(index + 1) / float(count));
        }
    };

    struct StartupProgress
    {
        HWND window = nullptr, label = nullptr, bar = nullptr;
        StartupProgress()
        {
            INITCOMMONCONTROLSEX controls = { sizeof(controls), ICC_PROGRESS_CLASS };
            InitCommonControlsEx(&controls);
            window = CreateWindowExW(WS_EX_DLGMODALFRAME, L"STATIC", L"Opening portable X-Ray location",
                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
                560, 135, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
            if (!window) return;
            label = CreateWindowExW(0, L"STATIC", L"Checking container...", WS_CHILD | WS_VISIBLE,
                18, 16, 510, 22, window, nullptr, GetModuleHandleW(nullptr), nullptr);
            bar = CreateWindowExW(0, PROGRESS_CLASSW, nullptr, WS_CHILD | WS_VISIBLE,
                18, 50, 510, 20, window, nullptr, GetModuleHandleW(nullptr), nullptr);
            SendMessageW(label, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
            UpdateWindow(window);
        }
        ~StartupProgress() { if (window && IsWindow(window)) DestroyWindow(window); }
        void Update(const std::string& name, std::size_t index, std::size_t count)
        {
            if (!window) return;
            Check(IsWindow(window) != FALSE, "opening cancelled");
            const auto text = fs::u8path(name).filename().wstring();
            SetWindowTextW(label, text.c_str());
            SendMessageW(bar, PBM_SETPOS, WPARAM(100 * (index + 1) / count), 0);
            MSG message;
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
            {
                if (message.message == WM_QUIT) throw std::runtime_error("XRL: opening cancelled");
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            Check(IsWindow(window) != FALSE, "opening cancelled");
        }
    };

    std::wstring Quote(const std::wstring& value)
    {
        std::wstring result = L"\"";
        std::size_t slashes = 0;
        for (wchar_t ch : value)
        {
            if (ch == L'\\') { ++slashes; continue; }
            result.append(ch == L'"' ? slashes * 2 + 1 : slashes, L'\\');
            result += ch;
            slashes = 0;
        }
        result.append(slashes * 2, L'\\');
        return result + L'"';
    }

    std::string JsonString(const std::string& value)
    {
        std::string result = "\"";
        for (unsigned char ch : value)
        {
            if (ch == '\\' || ch == '"') result += '\\';
            if (ch < 32) { result += ' '; continue; }
            result += char(ch);
        }
        return result + '"';
    }

    void FlushFile(const fs::path& path)
    {
        HANDLE handle = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        Check(handle != INVALID_HANDLE_VALUE, "cannot flush completed container");
        const BOOL ok = FlushFileBuffers(handle);
        CloseHandle(handle);
        Check(ok != FALSE, "cannot flush completed container");
    }

    UINT_PTR CALLBACK SaveDialogHook(HWND window, UINT message, WPARAM, LPARAM parameter)
    {
        if (message == WM_NOTIFY)
        {
            const auto* notification = reinterpret_cast<const OFNOTIFYA*>(parameter);
            if (notification->hdr.code == CDN_TYPECHANGE)
            {
                const char* extension = notification->lpOFN->nFilterIndex == 2 ? "level" : "xrl";
                SendMessageA(GetParent(window), CDM_SETDEFEXT, 0, reinterpret_cast<LPARAM>(extension));
            }
        }
        return 0;
    }
}

bool IsContainer(const char* path)
{
    if (!path) return false;
    const char* extension = strrchr(path, '.');
    return extension && _stricmp(extension, ".xrl") == 0;
}

bool IsIsolated() { return workspace != nullptr; }

bool HasPreparedScene(const char* path)
{
    if (!workspace || consumed || !path) return false;
    return _wcsicmp(fs::absolute(fs::path(path)).lexically_normal().c_str(), startupArchive.c_str()) == 0;
}

bool ConsumePreparedScene(const char* path, xr_string& sceneFile)
{
    if (!HasPreparedScene(path)) return false;
    sceneFile = EditorPath(workspace->path / "scene/scene.level").c_str();
    consumed = true;
    return true;
}

bool PrepareStartup()
{
    try
    {
        int count = 0;
        LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &count);
        Check(args != nullptr, "cannot read launcher arguments");
        fs::path archive;
        for (int i = 1; i + 1 < count; ++i)
            if (wcscmp(args[i], L"--launcher-open") == 0) { archive = args[i + 1]; break; }
        LocalFree(args);
        if (archive.empty() || _wcsicmp(archive.extension().c_str(), L".xrl") != 0) return true;
        archive = fs::absolute(archive).lexically_normal();
        EditorPath(archive);
        auto prepared = std::make_unique<Scratch>(fs::temp_directory_path() / "XRayXrl");
        Msg("[XRL] Unpacking location and private resources: %s", EditorPath(archive).c_str());
        StartupProgress progress;
        Extract(archive, prepared->path, [&](const std::string& name, std::size_t index, std::size_t count) {
            progress.Update(name, index, count);
        });
        Check(!ReadText(prepared->path / "manifest.json", 64 * 1024).empty(), "container has no manifest");
        const auto profile = ReadText(prepared->path / "scene/profile", 32);
        Check(profile == "soc\n" || profile == "cop\n", "unsupported scene profile");
        const auto scenePath = prepared->path / "scene/scene.level";
        Check(fs::is_regular_file(scenePath) && fs::file_size(scenePath) < INT_MAX,
            "scene is missing or exceeds the editor's 2 GiB scene-stream limit");
        EditorPath(scenePath);
        const auto definitions = ReadText(prepared->path / "workspace/aliases.txt", 1024 * 1024);
        std::map<std::string, std::string> aliases;
        std::size_t begin = 0;
        while (begin < definitions.size())
        {
            const auto end = definitions.find('\n', begin);
            Check(end != std::string::npos, "invalid resource alias metadata");
            const auto line = definitions.substr(begin, end - begin);
            const auto equal = line.find('=');
            Check(equal != std::string::npos, "invalid resource alias record");
            const auto alias = line.substr(0, equal), relative = line.substr(equal + 1);
            Check(ResourceAlias(alias) && ValidName(relative) && relative.compare(0, 10, "resources/") == 0,
                "invalid resource alias: " + alias);
            const auto root = prepared->path / fs::u8path(relative);
            fs::create_directories(root);
            const auto resolved = EditorPath(root) + "\\";
            Check(aliases.emplace(alias, resolved).second, "duplicate resource alias");
            begin = end + 1;
        }
        Check(aliases.count("$objects$") && aliases.count("$game_data$"), "container has no object/game data roots");
        // Check all names before touching global FS state. Every library is still unloaded here.
        for (const auto& item : fs::recursive_directory_iterator(prepared->path)) EditorPath(item.path());
        xr_vector<shared_str> existing;
        FS.path_aliases(existing);
        for (const auto& alias : existing)
        {
            if (!ResourceAlias(alias.c_str()) || aliases.count(alias.c_str())) continue;
            const auto empty = prepared->path / "absent" / (std::string(alias.c_str()).substr(1, alias.size() - 2));
            fs::create_directories(empty);
            aliases.emplace(alias.c_str(), EditorPath(empty) + "\\");
        }
        for (const auto& alias : aliases)
        {
            if (FS.path_exist(alias.first.c_str()))
            {
                FS_Path* path = FS.get_path(alias.first.c_str());
                path->_set("");
                path->_set_root(alias.second.c_str());
            }
            else
                FS.append_path(alias.first.c_str(), alias.second.c_str(), "", TRUE);
        }
        Core.SocSdk = profile == "soc\n";
        startupArchive = archive;
        workspace = std::move(prepared);
        consumed = false;
        Msg("[XRL] Private resource workspace is ready.");
        return true;
    }
    catch (const std::exception& error)
    {
        MessageBoxA(nullptr, error.what(), "Cannot open XRL location", MB_OK | MB_ICONERROR);
        return false;
    }
}

void CleanupWorkspace()
{
    workspace.reset();
    startupArchive.clear();
    consumed = false;
}

bool OpenInNewSession(const char* path)
{
    try
    {
        const auto host = fs::path(Core.ApplicationPath) / "Launcher.exe";
        const auto document = fs::absolute(fs::path(path));
        Check(fs::is_regular_file(document) && fs::is_regular_file(host), "location or Launcher.exe does not exist");
        std::wstring command = Quote(host.wstring()) + L" --sdk-editor level --launcher-open " + Quote(document.wstring());
        if (Core.DebugMode) command += L" -sdk_debug";
        STARTUPINFOW startup = { sizeof(STARTUPINFOW) };
        PROCESS_INFORMATION process = {};
        const auto directory = fs::path(Core.WorkingPath).wstring();
        Check(CreateProcessW(host.c_str(), &command[0], nullptr, nullptr, FALSE, 0, nullptr,
            directory.c_str(), &startup, &process) != FALSE, "cannot start isolated editor session");
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return true;
    }
    catch (const std::exception& error)
    {
        ELog.DlgMsg(mtError, "%s", error.what());
        return false;
    }
}

bool ChooseSceneFile(HWND window, bool save, xr_string& path)
{
    char buffer[sizeof(string_path)] = {};
    if (!path.empty()) xr_strcpy(buffer, path.c_str());
    OPENFILENAMEA dialog = {};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = window;
    dialog.lpstrFile = buffer;
    dialog.nMaxFile = sizeof(buffer);
    dialog.lpstrInitialDir = FS.get_path(_maps_)->m_Path;
    dialog.lpstrFilter = save ?
        "Portable X-Ray location (*.xrl)\0*.xrl\0Legacy X-Ray level (*.level)\0*.level\0\0" :
        "X-Ray locations (*.xrl;*.level)\0*.xrl;*.level\0Portable X-Ray location (*.xrl)\0*.xrl\0Legacy X-Ray level (*.level)\0*.level\0\0";
    dialog.nFilterIndex = save && !path.empty() && !IsContainer(path.c_str()) ? 2 : 1;
    dialog.lpstrDefExt = save && dialog.nFilterIndex == 2 ? "level" : "xrl";
    dialog.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY |
        (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (save) { dialog.Flags |= OFN_ENABLEHOOK; dialog.lpfnHook = SaveDialogHook; }
    if (!(save ? GetSaveFileNameA(&dialog) : GetOpenFileNameA(&dialog))) return false;
    path = buffer;
    return true;
}

bool SaveLocation(const char* filename, const void* scene, size_t bytes)
{
    try
    {
        Check(filename && *filename && bytes && bytes < INT_MAX, "scene is empty or exceeds the editor's 2 GiB limit");
        const auto output = fs::absolute(fs::path(filename)).lexically_normal();
        Scratch staging(output.parent_path());
        ProgressBar progress("Packing portable location...");
        const auto sceneFile = staging.path / "scene.level";
        {
            std::ofstream file(sceneFile, std::ios::binary);
            file.write(static_cast<const char*>(scene), bytes);
            file.close();
            Check(bool(file), "cannot stage scene data");
        }
        WriteText(staging.path / "profile", Core.SocSdk ? "soc\n" : "cop\n");
        std::vector<Input> files = { { "scene/scene.level", sceneFile }, { "scene/profile", staging.path / "profile" } };
        xr_vector<shared_str> pathNames;
        FS.path_aliases(pathNames);
        std::map<std::string, fs::path> aliases;
        std::vector<fs::path> roots, exclusions = { staging.path, output };
        for (const char* alias : { _maps_, _temp_, "$logs$", "$game_levels$", "$game_saves$", "$screenshots$" })
            if (FS.path_exist(alias)) exclusions.push_back(fs::weakly_canonical(fs::path(FS.get_path(alias)->m_Path)));
        // An isolated session's cache is the source of its assets, not an exclusion.
        for (const auto& name : pathNames)
        {
            if (!ResourceAlias(name.c_str())) continue;
            const auto root = fs::weakly_canonical(fs::path(FS.get_path(name.c_str())->m_Path));
            Check(!root.empty() && root != root.root_path(), "resource alias points at a drive root: " + std::string(name.c_str()));
            aliases.emplace(name.c_str(), root);
        }
        Check(aliases.count("$objects$") && aliases.count("$game_data$"), "objects/game data aliases are not configured");
        for (const auto& alias : aliases)
        {
            const auto& root = alias.second;
            bool covered = false;
            for (const auto& existing : roots) if (Within(root, existing)) { covered = true; break; }
            if (covered) continue;
            roots.erase(std::remove_if(roots.begin(), roots.end(), [&](const fs::path& existing) { return Within(existing, root); }), roots.end());
            roots.push_back(root);
        }
        std::sort(roots.begin(), roots.end());
        std::string definitions;
        for (const auto& alias : aliases)
        {
            for (std::size_t i = 0; i < roots.size(); ++i)
            {
                if (!Within(alias.second, roots[i])) continue;
                auto relative = alias.second.lexically_relative(roots[i]).generic_u8string();
                if (relative == ".") relative.clear();
                definitions += alias.first + "=resources/" + std::to_string(i) +
                    (relative.empty() ? "" : "/" + relative) + "\n";
                break;
            }
        }
        for (std::size_t i = 0; i < roots.size(); ++i)
        {
            const auto& root = roots[i];
            if (!fs::exists(root)) continue; // An unused optional alias can legitimately be empty.
            Check(fs::is_directory(root), "resource root is not a directory: " + root.u8string());
            std::vector<fs::path> ancestors = { fs::canonical(root) };
            for (fs::recursive_directory_iterator it(root, fs::directory_options::follow_directory_symlink), end; it != end; ++it)
            {
                const auto path = it->path();
                const auto physical = fs::canonical(path);
                bool excluded = false;
                for (const auto& skip : exclusions)
                    if (Within(path, skip) || Within(physical, skip)) { excluded = true; break; }
                // Never recursively pack previous locations or their save staging directories.
                if (_wcsicmp(path.extension().c_str(), L".xrl") == 0 ||
                    _wcsicmp(path.extension().c_str(), L".~xrl") == 0) excluded = true;
                if (excluded) { if (it->is_directory()) it.disable_recursion_pending(); continue; }
                if (it->is_directory())
                {
                    ancestors.resize(std::size_t(it.depth()) + 1);
                    Check(std::find(ancestors.begin(), ancestors.end(), physical) == ancestors.end(),
                        "cyclic resource junction/symlink: " + path.u8string());
                    ancestors.push_back(physical);
                    continue;
                }
                Check(it->is_regular_file(), "unsupported resource file: " + path.u8string());
                const auto relative = path.lexically_relative(root).generic_u8string();
                files.push_back({ "resources/" + std::to_string(i) + "/" + relative, physical });
            }
        }
        std::sort(files.begin() + 2, files.end(), [](const Input& a, const Input& b) { return a.name < b.name; });
        // Capture the models actually used by the scene, including edits not yet
        // written to the object library. The stream overload does not change the
        // model's load path, version or modified flag.
        const auto objectsRoot = aliases.at("$objects$");
        std::string objectsPrefix;
        for (std::size_t i = 0; i < roots.size(); ++i)
            if (Within(objectsRoot, roots[i]))
            {
                auto relative = objectsRoot.lexically_relative(roots[i]).generic_u8string();
                if (relative == ".") relative.clear();
                objectsPrefix = "resources/" + std::to_string(i) + (relative.empty() ? "" : "/" + relative) + "/";
                break;
            }
        Check(!objectsPrefix.empty(), "object library root was not captured");
        std::set<std::string> capturedObjects;
        for (CCustomObject* object : Scene->ListObj(OBJCLASS_SCENEOBJECT))
        {
            auto* reference = static_cast<CSceneObject*>(object)->GetReference();
            Check(reference != nullptr, "a scene object has no library model");
            const auto relative = fs::path(EFS.ChangeFileExt(reference->GetName(), ".object").c_str()).generic_u8string();
            Check(ValidName(relative), "unsafe object reference: " + relative);
            const auto name = objectsPrefix + relative;
            if (!capturedObjects.insert(name).second) continue;
            const auto staged = staging.path / "objects" / fs::u8path(relative);
            fs::create_directories(staged.parent_path());
            CMemoryWriter model;
            model.open_chunk(EOBJ_CHUNK_OBJECT_BODY);
            reference->Save(model);
            model.close_chunk();
            std::ofstream file(staged, std::ios::binary);
            file.write(reinterpret_cast<const char*>(model.pointer()), model.size());
            file.close();
            Check(bool(file), "cannot stage object model: " + relative);
            auto found = std::find_if(files.begin(), files.end(), [&](const Input& input) {
                return _wcsicmp(fs::u8path(input.name).c_str(), fs::u8path(name).c_str()) == 0;
            });
            if (found != files.end()) found->file = staged;
            else files.push_back({ name, staged });
        }
        WriteText(staging.path / "aliases.txt", definitions);
        files.push_back({ "workspace/aliases.txt", staging.path / "aliases.txt" });
        const std::string manifest = "{\n  \"format\": \"XRL\",\n  \"version\": 1,\n  \"scene\": \"scene/scene.level\",\n"
            "  \"profile\": " + JsonString(Core.SocSdk ? "soc" : "cop") + ",\n  \"resources\": \"complete-alias-snapshot\",\n"
            "  \"name\": " + JsonString(output.stem().u8string()) + ",\n  \"entries\": " + std::to_string(files.size() + 1) + "\n}\n";
        WriteText(staging.path / "manifest.json", manifest);
        files.push_back({ "manifest.json", staging.path / "manifest.json" });
        const auto packed = staging.path / "payload.xrl";
        Pack(packed, files, [&](const std::string& name, std::size_t index, std::size_t count) { progress.Update(name, index, count); });
        FlushFile(packed);
        // Copy the previous version without moving it out of the way. A failed
        // publication must leave the original pathname and data intact.
        if (fs::exists(output))
        {
            const auto backup = output.parent_path() / (output.stem().wstring() + L".~xrl");
            Check(CopyFileW(output.c_str(), backup.c_str(), FALSE) != FALSE, "cannot preserve the previous location backup");
        }
        Check(MoveFileExW(packed.c_str(), output.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE,
            "cannot replace location file (check permissions and whether another program has it open)");
        Msg("[XRL] Saved %zu entries: %s", files.size(), filename);
        return true;
    }
    catch (const std::exception& error)
    {
        ELog.DlgMsg(mtError, "%s", error.what());
        return false;
    }
}

bool ReadScene(const char* path, CMemoryWriter& scene)
{
    try
    {
        Scratch staging(fs::temp_directory_path() / "XRayXrl");
        const auto file = staging.path / "scene.level";
        ExtractEntry(fs::path(path), "scene/scene.level", file);
        Check(fs::file_size(file) < INT_MAX, "scene exceeds the editor's 2 GiB stream limit");
        std::ifstream input(file, std::ios::binary);
        char buffer[128 * 1024];
        while (input)
        {
            input.read(buffer, sizeof(buffer));
            if (input.gcount()) scene.w(buffer, u32(input.gcount()));
        }
        Check(input.eof() && !input.bad(), "cannot read embedded scene");
        return true;
    }
    catch (const std::exception& error)
    {
        ELog.DlgMsg(mtError, "%s", error.what());
        return false;
    }
}
}
