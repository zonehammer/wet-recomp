// WET Launcher: a small settings window that edits wet.ini (the same file the
// in-game F1 overlay uses) and starts WetRecomp.exe. It is drawn by menu/menu.h, the same
// menu as F1 in the game, into a bitmap (canvas.h). Keys it doesn't know are kept as they are.
#ifndef UNICODE
#define UNICODE
#endif
#define NOMINMAX
#include "wet_version.h"
#include "keybinds.h"
#include "gpu_info.h"
#include "maintenance.h"
#include "theme.h"
#include "canvas.h"
#include "pad.h"
#include "../menu/bindings.h"
#include "../menu/pages.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <commctrl.h>
#include <shellapi.h>
#include <winhttp.h>
#include <xinput.h>
#include <mmsystem.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    // ---- wet.ini: the lines as they are, values updated in place ----
    struct Ini
    {
        std::vector<std::string> lines;
        std::map<std::string, std::string> values;

        static std::string Trim(const std::string& s)
        {
            size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
            return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
        }

        void Load(const fs::path& path)
        {
            std::ifstream in(path);
            std::string line;
            while (std::getline(in, line))
            {
                lines.push_back(line);
                std::string t = Trim(line);
                size_t eq = t.find('=');
                if (t.empty() || t[0] == '#' || eq == std::string::npos)
                    continue;
                values[Trim(t.substr(0, eq))] = Trim(t.substr(eq + 1));
            }
        }

        std::string GetString(const std::string& key, const std::string& fallback) const
        {
            auto it = values.find(key);
            return it == values.end() || it->second.empty() ? fallback : it->second;
        }

        int Get(const std::string& key, int fallback) const
        {
            auto it = values.find(key);
            return it == values.end() || it->second.empty() ? fallback : std::atoi(it->second.c_str());
        }

        void Set(const std::string& key, int value) { SetString(key, std::to_string(value)); }

        void SetString(const std::string& key, const std::string& v)
        {
            values[key] = v;
            for (auto& line : lines)
            {
                std::string t = Trim(line);
                size_t eq = t.find('=');
                if (!t.empty() && t[0] != '#' && eq != std::string::npos && Trim(t.substr(0, eq)) == key)
                {
                    line = key + " = " + v;
                    return;
                }
            }
            lines.push_back(key + " = " + v);
        }

        bool Save(const fs::path& path) const
        {
            std::ofstream out(path, std::ios::trunc);
            if (!out)
                return false;
            if (lines.empty())
                out << "# WET Recomp options (F1, or Back + Start on a controller, opens the settings overlay in game)\n";
            for (auto& line : lines)
                out << line << "\n";
            return bool(out);
        }
    };

    HWND s_window = nullptr;
    fs::path s_dir, s_iniPath, s_gameDir, s_hddDir;
    Ini s_ini;

    std::wstring Wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }
    std::wstring FromUtf8(const std::string& s)
    {
        if (s.empty()) return {};
        int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
        std::wstring w(size_t(std::max(n, 0)), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
        return w;
    }
    std::string ToUtf8(const std::wstring& s)
    {
        if (s.empty()) return {};
        int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr);
        std::string u(size_t(std::max(n, 0)), '\0');
        WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), u.data(), n, nullptr, nullptr);
        return u;
    }

    // ---- The menu (menu/menu.h, the same one as F1 in the game) ----
    menu::Menu s_menu(false);
    menu::Bindings s_bindings;
    std::unique_ptr<launcher::BitmapCanvas> s_canvas;
    menu::Input s_input;             // gathered until the menu is next drawn
    std::string s_updateNote;        // the update check's answer, on the Help page
    bool s_testing = false;          // the controller test is open

    constexpr UINT kUpdateResult = WM_APP + 1;   // lParam: new std::wstring*
    constexpr UINT kLater = WM_APP + 2;          // lParam: new std::function<void()>*
    constexpr UINT_PTR kTick = 1;

    // What a button does runs once the menu has finished drawing: it may open a window or
    // a message box, or change the pages.
    std::function<void()> Later(std::function<void()> act)
    {
        return [act] { PostMessageW(s_window, kLater, 0, LPARAM(new std::function<void()>(act))); };
    }

    // The menu's pictures and fonts are inside this exe (menu/menu.rc).
    launcher::Bytes ReadAll(const fs::path& path)
    {
        std::ifstream f(path, std::ios::binary);
        return launcher::Bytes(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    }
    launcher::Bytes LoadArt(const std::string& name)
    {
        // Your own background: launcher_background.png / .jpg next to the launcher.
        if (name == "back")
            for (const char* own : { "launcher_background.png", "launcher_background.jpg" })
                if (std::error_code ec; fs::exists(s_dir / own, ec))
                    return ReadAll(s_dir / own);
        std::wstring id = name.rfind("font_", 0) == 0 ? L"" : L"ART_";
        for (char c : name)
            id += c == '-' ? L'_' : wchar_t(towupper(wint_t(c)));
        HMODULE self = GetModuleHandleW(nullptr);
        HRSRC r = FindResourceW(self, id.c_str(), MAKEINTRESOURCEW(10));   // RT_RCDATA
        HGLOBAL g = r ? LoadResource(self, r) : nullptr;
        const uint8_t* p = g ? static_cast<const uint8_t*>(LockResource(g)) : nullptr;
        return p ? launcher::Bytes(p, p + SizeofResource(self, r)) : launcher::Bytes();
    }
    // Folder names in other alphabets: Windows' own fonts.
    std::vector<launcher::Bytes> OtherFonts()
    {
        std::vector<launcher::Bytes> out;
        wchar_t dir[MAX_PATH] = {};
        GetWindowsDirectoryW(dir, MAX_PATH);
        for (const wchar_t* f : { L"segoeui.ttf", L"msyh.ttc", L"msgothic.ttc", L"malgun.ttf" })
            out.push_back(ReadAll(fs::path(dir) / L"Fonts" / f));
        return out;
    }

    void Redraw() { InvalidateRect(s_window, nullptr, FALSE); }
    void DrawMenu()
    {
        const menu::Input in = s_input;
        s_input.moved = s_input.click = s_input.rightClick = false, s_input.wheel = 0;
        s_input.up = s_input.dn = s_input.left = s_input.right = s_input.ok = s_input.back = s_input.prev = s_input.next = false;
        s_canvas->Clear();
        s_menu.Draw(*s_canvas, in, double(GetTickCount64()) / 1000);
    }
    void Act()   // something was pressed: act on it now
    {
        DrawMenu();
        Redraw();
    }

    // ---- The options and what they are before you change them ----
    struct Option { const char* key; int def; bool keep; };   // keep: "Reset to defaults" leaves it alone
    const Option kOptions[] = {
        { "fps", 30, false }, { "resolution_scale", 1, true }, { "fullscreen", 0, true }, { "show_fps", 0, false },
        { "filter", 0, true }, { "sharpness", 50, false }, { "antialiasing", 0, true }, { "vsync", 0, false },
        { "widescreen", 0, false }, { "widescreen_hud", 1, false }, { "fast_memory_tracking", 0, false }, { "fov", 90, false },
        { "button_prompts", 0, false }, { "mouse_aim", 1, false }, { "mouse_sensitivity", 50, false }, { "mouse_invert_y", 0, false },
        { "brightness", 0, false }, { "contrast", 100, false }, { "gamma", 100, false }, { "saturation", 100, false },
        { "vibration", 1, false }, { "shader_cache", 1, false }, { "video_mode", 1, false }, { "achievement_popups", 1, false },
        { "skip_intro", 1, false }, { "anisotropic_filtering", 1, false }, { "save_backups", 1, false },
        { "async_shaders", 1, false }, { "shader_preload", 0, false }, { "language", 0, false },
        { "film_grain", 100, false }, { "hide_borders", 0, false }, { "mouse_native", 1, false }, { "mouse_direct", 1, false },
        { "cutscene_30fps", 1, false }, { "music_mode", 0, false }, { "music_volume", 80, false }, { "music_shuffle", 1, false },
        { "outfit_colour", 0, false }, { "hair_colour", 0, false }, { "motion_blur", 1, false }, { "depth_of_field", 1, false },
        { "camera_shake", 1, false }, { "gpu_wait", 1, false },
    };
    int Get(const char* key)
    {
        for (const Option& o : kOptions)
            if (!std::strcmp(o.key, key))
                return s_ini.Get(key, o.def);
        return s_ini.Get(key, 0);
    }
    std::function<int()> Reads(const char* key) { return [key] { return Get(key); }; }
    std::function<void(int)> Writes(const char* key) { return [key](int v) { s_ini.Set(key, v); }; }

    menu::Row Button(const char* name, const char* label, std::function<void()> act, const char* help)
    {
        return menu::Button(name, label, Later(std::move(act)), help);
    }

    void SaveSettings()
    {
        for (const Option& o : kOptions)
            s_ini.Set(o.key, s_ini.Get(o.key, o.def));
        if (!s_ini.Save(s_iniPath))
            MessageBoxW(s_window, L"Could not save wet.ini.", L"WET Launcher", MB_ICONERROR);
    }

    // ---- Your music: the folder (empty = "music" next to the game) ----
    std::string s_musicFolder, s_musicText;   // s_musicText: the folder and its songs, on the Music page

    fs::path MusicFolder()
    {
        if (!s_musicFolder.empty())
            return fs::path(std::u8string(s_musicFolder.begin(), s_musicFolder.end()));
        return s_dir / L"music";
    }

    void UpdateMusicFolder()
    {
        fs::path folder = MusicFolder();
        int songs = 0;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end;
             it != end && songs < 100000; it.increment(ec))
        {
            std::wstring ext = it->path().extension().wstring();
            for (auto& c : ext)
                c = wchar_t(towlower(c));
            if (ext == L".mp3" || ext == L".m4a" || ext == L".aac" || ext == L".flac" || ext == L".wav" || ext == L".wma")
                songs++;
        }
        s_musicText = ToUtf8(folder.wstring()) + "  (" + std::to_string(songs) + " songs)";
    }

    void ChooseMusicFolder()
    {
        IFileOpenDialog* dlg = nullptr;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog,
                                    reinterpret_cast<void**>(&dlg))))
            return;
        DWORD opts = 0;
        dlg->GetOptions(&opts);
        dlg->SetOptions(opts | FOS_PICKFOLDERS);
        dlg->SetTitle(L"The folder with your songs (MP3, M4A, FLAC, WAV, WMA; subfolders too)");
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->Show(s_window)) && SUCCEEDED(dlg->GetResult(&item)))
        {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
            {
                int n = WideCharToMultiByte(CP_UTF8, 0, path, -1, nullptr, 0, nullptr, nullptr);
                std::string utf8(size_t(std::max(n, 1)) - 1, '\0');
                WideCharToMultiByte(CP_UTF8, 0, path, -1, utf8.data(), n, nullptr, nullptr);
                s_musicFolder = utf8;
                s_ini.SetString("music_folder", s_musicFolder);
                CoTaskMemFree(path);
                UpdateMusicFolder();
            }
            item->Release();
        }
        dlg->Release();
    }

    void OpenMusicFolder()
    {
        std::error_code ec;
        fs::create_directories(MusicFolder(), ec);
        ShellExecuteW(s_window, L"open", MusicFolder().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        UpdateMusicFolder();
    }

    // game/extracted above the launcher's folder (as WetRecomp.exe looks for it).
    fs::path FindGame()
    {
        std::error_code ec;
        for (fs::path dir = s_dir; !dir.empty(); dir = dir.parent_path())
        {
            if (fs::exists(dir / "game" / "extracted" / "default.xex", ec))
                return dir / "game" / "extracted";
            if (dir == dir.parent_path())
                break;
        }
        return {};
    }

    void Play()
    {
        SaveSettings();
        std::wstring exe = (s_dir / "WetRecomp.exe").wstring();
        std::wstring cmd = L"\"" + exe + L"\"";
        STARTUPINFOW si{ sizeof(si) };
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, s_dir.c_str(), &si, &pi))
        {
            MessageBoxW(s_window, L"Could not start WetRecomp.exe.", L"WET Launcher", MB_ICONERROR);
            return;
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        DestroyWindow(s_window);
    }

    // ---- Saves: back up and import ----
    // The saves are game\hdd\content\425307DB\00000001\WETSAVEGAME (the game's
    // own files: CHKPTS.DAT, COLLECT.DAT, ACHIEVE.DAT...), the achievements
    // game\hdd\achievements.ini.
    fs::path SaveFolder() { return s_hddDir / L"content" / L"425307DB" / L"00000001" / L"WETSAVEGAME"; }

    // PowerShell's Compress-Archive / Expand-Archive, hidden; true when it worked.
    bool PowerShell(const std::wstring& script)
    {
        std::wstring cmd = L"powershell -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \"" + script + L"\"";
        STARTUPINFOW si{ sizeof(si) };
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, s_dir.c_str(), &si,
                            &pi))
            return false;
        WaitForSingleObject(pi.hProcess, 120000);
        DWORD code = 1;
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return code == 0;
    }

    std::wstring Stamp()
    {
        SYSTEMTIME t;
        GetLocalTime(&t);
        wchar_t text[32];
        std::swprintf(text, 32, L"%04d-%02d-%02d_%02d-%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute);
        return text;
    }

    // Zips the saves (content folder) and achievements.ini to `zip`.
    bool BackupTo(const fs::path& zip)
    {
        std::error_code ec;
        std::vector<std::wstring> parts;
        if (fs::exists(s_hddDir / L"content", ec))
            parts.push_back(L"'" + (s_hddDir / L"content").wstring() + L"'");
        if (fs::exists(s_hddDir / L"achievements.ini", ec))
            parts.push_back(L"'" + (s_hddDir / L"achievements.ini").wstring() + L"'");
        if (parts.empty())
            return false;
        std::wstring list;
        for (auto& p : parts)
            list += (list.empty() ? L"" : L",") + p;
        fs::create_directories(zip.parent_path(), ec);
        return PowerShell(L"Compress-Archive -Force -Path " + list + L" -DestinationPath '" + zip.wstring() + L"'") &&
               fs::exists(zip, ec);
    }

    bool HaveSaves()
    {
        std::error_code ec;
        return fs::exists(SaveFolder(), ec) && !fs::is_empty(SaveFolder(), ec);
    }

    void BackupSaves()
    {
        if (!HaveSaves())
        {
            MessageBoxW(s_window, L"There are no saves yet.", L"WET Launcher", MB_ICONINFORMATION);
            return;
        }
        wchar_t file[MAX_PATH] = {};
        std::wstring name = L"WET-saves-" + Stamp() + L".zip";
        wcsncpy(file, name.c_str(), MAX_PATH - 1);
        wchar_t docs[MAX_PATH] = {};
        SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, 0, docs);
        OPENFILENAMEW ofn{ sizeof(ofn) };
        ofn.hwndOwner = s_window;
        ofn.lpstrFilter = L"Zip files (*.zip)\0*.zip\0";
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrInitialDir = docs;
        ofn.lpstrDefExt = L"zip";
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
        if (!GetSaveFileNameW(&ofn))
            return;
        if (BackupTo(file))
        {
            std::wstring select = L"/select,\"" + std::wstring(file) + L"\"";
            ShellExecuteW(s_window, L"open", L"explorer.exe", select.c_str(), nullptr, SW_SHOWNORMAL);
            MessageBoxW(s_window, (L"Saves and achievements backed up to\n" + std::wstring(file)).c_str(), L"WET Launcher",
                        MB_ICONINFORMATION);
        }
        else
            MessageBoxW(s_window, L"Couldn't make the backup.", L"WET Launcher", MB_ICONWARNING);
    }

    // The folder of save files in `dir`: a WETSAVEGAME folder anywhere below it
    // (our backups, Xenia's content folder), or `dir` itself if it holds the
    // game's save files.
    fs::path FindSaveFiles(const fs::path& dir)
    {
        std::error_code ec;
        for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
             it != end; it.increment(ec))
        {
            if (it.depth() > 8)
            {
                it.disable_recursion_pending();
                continue;
            }
            std::wstring n = it->path().filename().wstring();
            for (auto& c : n)
                c = wchar_t(towupper(c));
            if (it->is_directory(ec) && n == L"WETSAVEGAME")
                return it->path();
        }
        for (const wchar_t* f : { L"CHKPTS.DAT", L"COLLECT.DAT", L"ACHIEVE.DAT" })
            if (fs::exists(dir / f, ec))
                return dir;
        return {};
    }

    void ImportSaves(bool fromZip)
    {
        fs::path source;
        if (fromZip)
        {
            wchar_t file[MAX_PATH] = {};
            OPENFILENAMEW ofn{ sizeof(ofn) };
            ofn.hwndOwner = s_window;
            ofn.lpstrFilter = L"Save backups (*.zip)\0*.zip\0";
            ofn.lpstrFile = file;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
            if (!GetOpenFileNameW(&ofn))
                return;
            source = file;
        }
        else
        {
            IFileOpenDialog* dlg = nullptr;
            if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog,
                                        reinterpret_cast<void**>(&dlg))))
                return;
            DWORD opts = 0;
            dlg->GetOptions(&opts);
            dlg->SetOptions(opts | FOS_PICKFOLDERS);
            dlg->SetTitle(L"The folder with your WET saves (a WETSAVEGAME folder, or one above it, e.g. Xenia's content folder)");
            IShellItem* item = nullptr;
            if (SUCCEEDED(dlg->Show(s_window)) && SUCCEEDED(dlg->GetResult(&item)))
            {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
                {
                    source = path;
                    CoTaskMemFree(path);
                }
                item->Release();
            }
            dlg->Release();
            if (source.empty())
                return;
        }

        std::error_code ec;
        fs::path temp;
        fs::path from = source;
        if (fromZip)
        {
            wchar_t tmp[MAX_PATH];
            GetTempPathW(MAX_PATH, tmp);
            temp = fs::path(tmp) / (L"wet-save-import-" + Stamp());
            fs::remove_all(temp, ec);
            if (!PowerShell(L"Expand-Archive -Force -Path '" + source.wstring() + L"' -DestinationPath '" + temp.wstring() + L"'"))
            {
                MessageBoxW(s_window, L"Couldn't open that zip.", L"WET Launcher", MB_ICONWARNING);
                return;
            }
            from = temp;
        }
        fs::path saves = FindSaveFiles(from);
        if (saves.empty())
        {
            fs::remove_all(temp, ec);
            MessageBoxW(s_window,
                        L"No WET saves found there (a WETSAVEGAME folder, or CHKPTS.DAT / COLLECT.DAT files).",
                        L"WET Launcher", MB_ICONWARNING);
            return;
        }
        // Our own backup also has achievements.ini at its top.
        fs::path achievements = from / L"achievements.ini";
        bool withAchievements = fromZip && fs::exists(achievements, ec);
        if (MessageBoxW(s_window,
                        (L"Import the saves from\n" + saves.wstring() + L"?\n\nYour current saves" +
                         std::wstring(withAchievements ? L" and achievements" : L"") +
                         L" are replaced. They're backed up first to game\\hdd\\save-backups. Close the game before "
                         L"importing.")
                            .c_str(),
                        L"WET Launcher", MB_YESNO | MB_ICONQUESTION) != IDYES)
        {
            fs::remove_all(temp, ec);
            return;
        }
        if (HaveSaves() && !BackupTo(s_hddDir / L"save-backups" / (L"before-import-" + Stamp() + L".zip")))
        {
            fs::remove_all(temp, ec);
            MessageBoxW(s_window, L"Couldn't back up the current saves, so nothing was imported.", L"WET Launcher",
                        MB_ICONWARNING);
            return;
        }
        fs::path target = SaveFolder();
        fs::remove_all(target, ec);
        fs::create_directories(target, ec);
        fs::copy(saves, target, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
        bool ok = !ec;
        if (ok && withAchievements)
            fs::copy_file(achievements, s_hddDir / L"achievements.ini", fs::copy_options::overwrite_existing, ec);
        fs::remove_all(temp, ec);
        MessageBoxW(s_window, ok ? L"Saves imported." : L"Some files couldn't be copied (is the game running?).",
                    L"WET Launcher", ok ? MB_ICONINFORMATION : MB_ICONWARNING);
    }

    // ---- Free up space: what only building needed (launcher/maintenance.h) ----
    void FreeSpace()
    {
        fs::path repo = s_dir.parent_path().parent_path();   // <repo>\build\runtime
        std::error_code ec;
        std::vector<wet::maintenance::Part> parts;
        if (fs::exists(repo / L".git", ec) || fs::exists(repo / L"CMakeLists.txt", ec))
        {
            parts.push_back(wet::maintenance::Leftovers(repo));
            parts.push_back(wet::maintenance::Tools(repo));
        }
        parts.push_back(wet::maintenance::Captures(s_dir));
        uint64_t total = 0;
        std::wstring list;
        for (auto& p : parts)
            if (p.bytes)
            {
                total += p.bytes;
                list += L"  \u2022 " + p.what + L": " + wet::maintenance::Size(p.bytes) + L"\n";
            }
        if (!total)
        {
            MessageBoxW(s_window, L"Nothing to clean up.", L"WET Launcher", MB_ICONINFORMATION);
            return;
        }
        if (MessageBoxW(s_window,
                        (L"Delete these?\n\n" + list + L"\nThat frees " + wet::maintenance::Size(total) +
                         L". The game keeps working, and your saves and settings stay. The next update downloads the "
                         L"tools again and rebuilds from scratch, so it takes as long as the first install.")
                            .c_str(),
                        L"WET Launcher - free up space", MB_YESNO | MB_ICONQUESTION) != IDYES)
            return;
        bool ok = true;
        for (auto& p : parts)
            ok &= wet::maintenance::Delete(p);
        MessageBoxW(s_window, ok ? (L"Freed " + wet::maintenance::Size(total) + L".").c_str()
                                 : L"Some files couldn't be deleted (is something using them?).",
                    L"WET Launcher", ok ? MB_ICONINFORMATION : MB_ICONWARNING);
    }

    void OpenSaves()
    {
        std::error_code ec;
        fs::create_directories(s_hddDir, ec);
        ShellExecuteW(s_window, L"open", s_hddDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }

    void ClearShaders()
    {
        fs::path dir = s_hddDir / "shaders";
        std::error_code ec;
        if (!fs::exists(dir, ec))
        {
            MessageBoxW(s_window, L"The shader cache is already empty.", L"WET Launcher", MB_ICONINFORMATION);
            return;
        }
        if (MessageBoxW(s_window,
                        L"Delete the shader cache?\n\nIt is rebuilt as you play; effects stutter once more the "
                        L"first time they appear.",
                        L"WET Launcher", MB_YESNO | MB_ICONQUESTION) != IDYES)
            return;
        fs::remove_all(dir, ec);
        MessageBoxW(s_window, ec ? L"Some files could not be deleted (is the game running?)." : L"Shader cache cleared.",
                    L"WET Launcher", ec ? MB_ICONWARNING : MB_ICONINFORMATION);
    }

    // ---- Update check: the latest release on GitHub vs. this build ----
    bool s_checking = false;

    std::string HttpsGet(const wchar_t* host, const wchar_t* path)
    {
        std::string body;
        HINTERNET session = WinHttpOpen(L"WET-Launcher", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                        WINHTTP_NO_PROXY_BYPASS, 0);
        if (!session)
            return body;
        WinHttpSetTimeouts(session, 5000, 5000, 5000, 5000);
        HINTERNET connect = WinHttpConnect(session, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
        HINTERNET request = connect ? WinHttpOpenRequest(connect, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                                         WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                                    : nullptr;
        if (request && WinHttpSendRequest(request, L"Accept: application/vnd.github+json\r\n", DWORD(-1), nullptr, 0,
                                          0, 0) &&
            WinHttpReceiveResponse(request, nullptr))
        {
            DWORD size = 0;
            while (WinHttpQueryDataAvailable(request, &size) && size)
            {
                std::string chunk(size, '\0');
                DWORD read = 0;
                if (!WinHttpReadData(request, chunk.data(), size, &read) || !read)
                    break;
                body.append(chunk.data(), read);
            }
        }
        if (request)
            WinHttpCloseHandle(request);
        if (connect)
            WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return body;
    }

    // "0.1.0" -> {0, 1, 0}
    std::vector<int> VersionNumbers(const std::string& v)
    {
        std::vector<int> out;
        int n = -1;
        for (char c : v)
        {
            if (c >= '0' && c <= '9')
                n = (n < 0 ? 0 : n * 10) + (c - '0');
            else if (c == '.' && n >= 0)
            {
                out.push_back(n);
                n = -1;
            }
            else if (n >= 0 || !out.empty())
                break;
        }
        if (n >= 0)
            out.push_back(n);
        return out;
    }

    std::atomic<bool> s_updateAvailable{ false };

    // Update now: Setup (built with the launcher) updates the source to the
    // latest release and rebuilds. It runs from a copy, since the build replaces
    // the programs in this folder, and the launcher closes so its exe can be replaced.
    void UpdateNow()
    {
        fs::path repo = s_dir.parent_path().parent_path();   // <repo>\build\runtime
        fs::path setup = s_dir / L"WetSetup.exe";
        std::error_code ec;
        if (!fs::exists(repo / L".git", ec) || !fs::exists(setup, ec))
        {
            MessageBoxW(s_window,
                        L"This copy can't update itself (it isn't a built source folder with WetSetup.exe). Download "
                        L"WetSetup.exe from the GitHub releases page and run it.",
                        L"WET Launcher", MB_ICONINFORMATION);
            ShellExecuteW(s_window, L"open", L"https://github.com/zonehammer/wet-recomp/releases/latest", nullptr,
                          nullptr, SW_SHOWNORMAL);
            return;
        }
        if (MessageBoxW(s_window,
                        L"Update to the latest version?\n\nThe launcher closes, Setup downloads the new code and "
                        L"rebuilds (a few minutes, longer if the tools have to be downloaded again), then the launcher "
                        L"opens again. Your saves and settings stay. Close the game first.",
                        L"WET Launcher", MB_YESNO | MB_ICONQUESTION) != IDYES)
            return;
        SaveSettings();
        wchar_t tmp[MAX_PATH];
        GetTempPathW(MAX_PATH, tmp);
        fs::path copy = fs::path(tmp) / L"WetSetup-update.exe";
        fs::copy_file(setup, copy, fs::copy_options::overwrite_existing, ec);
        std::wstring cmd = L"\"" + copy.wstring() + L"\" --update \"" + repo.parent_path().wstring() + L"\"";
        STARTUPINFOW si{ sizeof(si) };
        PROCESS_INFORMATION pi{};
        if (ec || !CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, tmp, &si, &pi))
        {
            MessageBoxW(s_window, L"Couldn't start Setup for the update.", L"WET Launcher", MB_ICONWARNING);
            return;
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        DestroyWindow(s_window);
    }

    void CheckForUpdates()
    {
        if (s_updateAvailable)
        {
            UpdateNow();
            return;
        }
        if (s_checking)
            return;
        s_checking = true;
        s_updateNote.clear();
        std::thread([] {
            std::string json = HttpsGet(L"api.github.com", L"/repos/zonehammer/wet-recomp/releases/latest");
            std::wstring* text = new std::wstring;
            size_t at = json.find("\"tag_name\"");
            size_t q1 = at == std::string::npos ? at : json.find('"', json.find(':', at) + 1);
            size_t q2 = q1 == std::string::npos ? q1 : json.find('"', q1 + 1);
            if (q2 == std::string::npos)
                *text = L"Couldn't reach GitHub (offline?).";
            else
            {
                std::string tag = json.substr(q1 + 1, q2 - q1 - 1);
                std::vector<int> latest = VersionNumbers(tag), mine = VersionNumbers(WET_VERSION);
                std::wstring wtag(tag.begin(), tag.end());
                if (latest > mine)
                {
                    *text = L"Version " + wtag + L" is out: press Update now to get it (it rebuilds; 2-30 minutes).";
                    s_updateAvailable = true;
                }
                else
                    *text = L"Up to date (latest release " + wtag + L").";
            }
            PostMessageW(s_window, kUpdateResult, 0, LPARAM(text));
        }).detach();
    }

    // ---- Bug report: wet.log, wet.ini, xenia_gpu.log and system info in a zip ----
    std::wstring RegString(const wchar_t* key, const wchar_t* value)
    {
        wchar_t buf[256] = {};
        DWORD size = sizeof(buf);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, key, value, RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS)
            return buf;
        return L"?";
    }

    void ReportBug()
    {
        std::error_code ec;
        fs::path dir = s_dir / L"bug-report";
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        for (const wchar_t* name : { L"wet.log", L"wet.ini", L"xenia_gpu.log", L"profile.txt" })
            if (fs::exists(s_dir / name, ec))
                fs::copy_file(s_dir / name, dir / name, fs::copy_options::overwrite_existing, ec);
        {
            std::wofstream info(dir / L"system.txt");
            info << L"WET Recomp " << std::wstring(WET_VERSION, WET_VERSION + std::strlen(WET_VERSION)) << L"\n";
            const wchar_t* nt = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
            info << L"Windows: " << RegString(nt, L"ProductName") << L" " << RegString(nt, L"DisplayVersion")
                 << L" build " << RegString(nt, L"CurrentBuild") << L"\n";
            info << L"CPU: " << RegString(L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString")
                 << L"\n";
            DISPLAY_DEVICEW dev{ sizeof(dev) };
            for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &dev, 0); i++)
                if (dev.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)
                    info << L"GPU: " << dev.DeviceString << L"\n";
            MEMORYSTATUSEX mem{ sizeof(mem) };
            GlobalMemoryStatusEx(&mem);
            info << L"RAM: " << (mem.ullTotalPhys >> 20) << L" MB\n";
            info << L"Screen: " << GetSystemMetrics(SM_CXSCREEN) << L"x" << GetSystemMetrics(SM_CYSCREEN) << L"\n";
        }
        SYSTEMTIME t;
        GetLocalTime(&t);
        wchar_t name[64];
        std::swprintf(name, 64, L"WET-bug-report-%04d%02d%02d-%02d%02d.zip", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute);
        fs::path zip = s_dir / name;
        std::wstring cmd = L"powershell -NoProfile -NonInteractive -Command \"Compress-Archive -Force -Path '" +
                           (dir / L"*").wstring() + L"' -DestinationPath '" + zip.wstring() + L"'\"";
        STARTUPINFOW si{ sizeof(si) };
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION pi{};
        bool ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                                 s_dir.c_str(), &si, &pi);
        if (ok)
        {
            WaitForSingleObject(pi.hProcess, 30000);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
        if (!ok || !fs::exists(zip, ec))
        {
            MessageBoxW(s_window, (L"Couldn't make the zip. The files are in:\n" + dir.wstring()).c_str(),
                        L"WET Launcher", MB_ICONWARNING);
            ShellExecuteW(s_window, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return;
        }
        fs::remove_all(dir, ec);
        std::wstring select = L"/select,\"" + zip.wstring() + L"\"";
        ShellExecuteW(s_window, L"open", L"explorer.exe", select.c_str(), nullptr, SW_SHOWNORMAL);
        if (MessageBoxW(s_window,
                        (std::wstring(L"Saved ") + name +
                         L" (logs, settings and system info - nothing else).\n\nOpen the GitHub issue page to "
                         L"report the bug? Attach the zip and describe what happened.")
                            .c_str(),
                        L"WET Launcher", MB_YESNO | MB_ICONINFORMATION) == IDYES)
            ShellExecuteW(s_window, L"open", L"https://github.com/zonehammer/wet-recomp/issues/new", nullptr, nullptr,
                          SW_SHOWNORMAL);
    }

    // ---- Monitor choice (wet.ini monitor = \\.\DISPLAYn; empty = the main display) ----
    std::vector<std::wstring> s_monitors;   // device names, in the list's order after "Main display"
    std::vector<std::string> s_monitorNames{ "Main display" };

    void FindMonitors()
    {
        EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM) -> BOOL {
            MONITORINFOEXW info{};
            info.cbSize = sizeof(info);
            if (!GetMonitorInfoW(m, &info)) return TRUE;
            DEVMODEW mode{};
            mode.dmSize = sizeof(mode);
            EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode);
            std::wstring name = info.szDevice;
            wchar_t text[160];
            std::swprintf(text, 160, L"%ls: %ldx%ld, %lu Hz%ls", name.substr(name.find_last_of(L'\\') + 1).c_str(),
                          info.rcMonitor.right - info.rcMonitor.left, info.rcMonitor.bottom - info.rcMonitor.top, mode.dmDisplayFrequency,
                          (info.dwFlags & MONITORINFOF_PRIMARY) ? L" (main)" : L"");
            s_monitors.push_back(name);
            s_monitorNames.push_back(ToUtf8(text));
            return TRUE;
        }, 0);
    }
    int ChosenMonitor()
    {
        const std::wstring want = Wide(s_ini.GetString("monitor", ""));
        for (size_t i = 0; i < s_monitors.size() && !want.empty(); i++)
            if (_wcsicmp(want.c_str(), s_monitors[i].c_str()) == 0)
                return int(i) + 1;
        return 0;
    }
    void ChooseMonitor(int sel)
    {
        std::string name;
        if (sel > 0 && size_t(sel) <= s_monitors.size())
            for (wchar_t c : s_monitors[size_t(sel) - 1])
                name += char(c);   // \\.\DISPLAYn: ASCII
        s_ini.SetString("monitor", name);
    }

    // ---- Achievements ----
    // The game writes <hdd>/achievements_list.txt (tab-separated: id, gamerscore,
    // unlocked, unlock time, secret, name, description).
    std::vector<menu::Row> s_awards;

    void OpenAchievements()
    {
        std::ifstream in(s_hddDir / "achievements_list.txt");
        if (!in)
        {
            s_menu.notice = "No achievements list yet: start the game once and it is written.";
            return;
        }
        std::vector<menu::Row> rows;
        int got = 0, total = 0, pts = 0, totalPts = 0;
        std::string line;
        while (std::getline(in, line))
        {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == '#') continue;
            std::vector<std::string> f;
            size_t a = 0;
            for (size_t b; (b = line.find('\t', a)) != std::string::npos; a = b + 1)
                f.push_back(line.substr(a, b - a));
            f.push_back(line.substr(a));
            if (f.size() < 7) continue;
            const int points = std::atoi(f[1].c_str());
            const bool unlocked = f[2] == "1";
            menu::Row r;
            r.kind = menu::Kind::Award;
            r.name = f[5], r.sub = f[6], r.dim = !unlocked;
            r.text = std::to_string(points) + " G";
            unsigned long long t = std::strtoull(f[3].c_str(), nullptr, 10);
            if (unlocked && t)
            {
                // A FILETIME (100 ns since 1601) or a Unix time.
                FILETIME ft;
                ULARGE_INTEGER u;
                u.QuadPart = t > 100000000000ull ? t : t * 10000000ull + 116444736000000000ull;
                ft.dwLowDateTime = u.LowPart;
                ft.dwHighDateTime = u.HighPart;
                SYSTEMTIME st, local;
                FileTimeToSystemTime(&ft, &st);
                SystemTimeToTzSpecificLocalTime(nullptr, &st, &local);
                char d[64];
                std::snprintf(d, 64, "%04d-%02d-%02d     ", local.wYear, local.wMonth, local.wDay);
                r.text = d + r.text;
            }
            total++;
            totalPts += points;
            if (unlocked) { got++; pts += points; }
            rows.push_back(std::move(r));
        }
        std::stable_sort(rows.begin(), rows.end(), [](const menu::Row& x, const menu::Row& y) { return x.dim < y.dim; });
        s_awards = std::move(rows);
        char help[128];
        std::snprintf(help, 128, "%d of %d unlocked, %d of %d G.", got, total, pts, totalPts);
        s_menu.Open({ "achievements", "Achievements", help, [] { return s_awards; } });
    }

    // ---- Controller test ----
    // XInput pads and other game controllers (DirectInput / WinMM: PlayStation pads and the like), live.
    typedef DWORD(WINAPI* XInputGetStateFn)(DWORD, XINPUT_STATE*);
    XInputGetStateFn s_xinput = nullptr;

    std::vector<menu::Row> PadReport()
    {
        std::vector<menu::Row> out;
        char text[200];
        if (s_xinput)
            for (DWORD i = 0; i < 4; i++)
            {
                XINPUT_STATE st{};
                if (s_xinput(i, &st) != ERROR_SUCCESS) continue;
                const XINPUT_GAMEPAD& g = st.Gamepad;
                static const struct { WORD bit; const char* name; } buttons[] = {
                    { XINPUT_GAMEPAD_A, "A" }, { XINPUT_GAMEPAD_B, "B" }, { XINPUT_GAMEPAD_X, "X" },
                    { XINPUT_GAMEPAD_Y, "Y" }, { XINPUT_GAMEPAD_LEFT_SHOULDER, "LB" },
                    { XINPUT_GAMEPAD_RIGHT_SHOULDER, "RB" }, { XINPUT_GAMEPAD_BACK, "Back" },
                    { XINPUT_GAMEPAD_START, "Start" }, { XINPUT_GAMEPAD_LEFT_THUMB, "L-stick" },
                    { XINPUT_GAMEPAD_RIGHT_THUMB, "R-stick" }, { XINPUT_GAMEPAD_DPAD_UP, "Up" },
                    { XINPUT_GAMEPAD_DPAD_DOWN, "Down" }, { XINPUT_GAMEPAD_DPAD_LEFT, "Left" },
                    { XINPUT_GAMEPAD_DPAD_RIGHT, "Right" },
                };
                std::string pressed;
                for (auto& b : buttons)
                    if (g.wButtons & b.bit) pressed += std::string(pressed.empty() ? "" : " ") + b.name;
                out.push_back(menu::Note("Controller " + std::to_string(i + 1), pressed.empty() ? "connected" : pressed));
                std::snprintf(text, 200, "%+.2f  %+.2f      %+.2f  %+.2f", g.sThumbLX / 32767.0, g.sThumbLY / 32767.0, g.sThumbRX / 32767.0, g.sThumbRY / 32767.0);
                out.push_back(menu::Note("Left and right stick", text));
                std::snprintf(text, 200, "%d%%      %d%%", g.bLeftTrigger * 100 / 255, g.bRightTrigger * 100 / 255);
                out.push_back(menu::Note("Left and right trigger", text));
            }
        // Other controllers (WinMM also lists XInput pads: skip ones with the XInput name).
        UINT n = joyGetNumDevs();
        for (UINT i = 0; i < n && i < 16; i++)
        {
            JOYINFOEX ji{ sizeof(ji) };
            ji.dwFlags = JOY_RETURNALL;
            if (joyGetPosEx(i, &ji) != JOYERR_NOERROR) continue;
            JOYCAPSW caps{};
            joyGetDevCapsW(i, &caps, sizeof(caps));
            std::wstring name = caps.szPname;
            if (name.find(L"XINPUT") != std::wstring::npos || name.find(L"Xbox") != std::wstring::npos) continue;
            std::string pressed;
            for (int b = 0; b < 32; b++)
                if (ji.dwButtons & (1u << b)) pressed += (pressed.empty() ? "" : " ") + std::to_string(b + 1);
            auto axis = [](DWORD v, UINT lo, UINT hi) { return hi > lo ? (int(v) - int(lo)) * 2.0 / (hi - lo) - 1.0 : 0.0; };
            out.push_back(menu::Note(name.empty() ? "Game controller" : ToUtf8(name), pressed.empty() ? "connected" : pressed));
            std::snprintf(text, 200, "%+.2f  %+.2f      %+.2f  %+.2f", axis(ji.dwXpos, caps.wXmin, caps.wXmax),
                          axis(ji.dwYpos, caps.wYmin, caps.wYmax), axis(ji.dwZpos, caps.wZmin, caps.wZmax), axis(ji.dwRpos, caps.wRmin, caps.wRmax));
            out.push_back(menu::Note("Axes", text));
        }
        if (out.empty())
            out.push_back(menu::Note("No controller found. Connect one by USB or Bluetooth."));
        return out;
    }

    void OpenPadTest()
    {
        if (!s_xinput)
            if (HMODULE x = LoadLibraryW(L"xinput1_4.dll"); x || (x = LoadLibraryW(L"xinput9_1_0.dll")))
                s_xinput = reinterpret_cast<XInputGetStateFn>(reinterpret_cast<void*>(GetProcAddress(x, "XInputGetState")));
        s_testing = true;
        s_menu.Open({ "controller", "Controller", "Press the buttons to try them. Hold B for a second, or press Esc, to go back.", PadReport });
    }

    // ---- What the launcher line at the foot says ----
    void UpdateStatus()
    {
        s_menu.canPlay = false;
        if (!fs::exists(s_dir / "WetRecomp.exe"))
            s_menu.status = "WetRecomp.exe is missing: the launcher must be next to it.";
        else if (s_gameDir.empty())
            s_menu.status = "Game files not found: put your extracted disc in game\\extracted (with default.xex).";
        else
            s_menu.status = "Game files: " + ToUtf8(s_gameDir.wstring()), s_menu.canPlay = true;
    }

    // Handheld PCs (Ryzen Z1 Extreme class): 720p + FSR, FXAA, 40 FPS with V-Sync, shaders built first.
    void HandheldPreset()
    {
        const std::pair<const char*, int> kPreset[] = { { "resolution_scale", 1 }, { "filter", 2 }, { "antialiasing", 1 }, { "fps", 40 }, { "vsync", 1 },
                                                        { "async_shaders", 1 }, { "shader_preload", 1 }, { "shader_cache", 1 }, { "gpu_wait", 1 } };
        for (auto& [key, value] : kPreset)
            s_ini.Set(key, value);
        SaveSettings();
        s_menu.notice = "Handheld settings are on: 720p with AMD FSR, FXAA, 40 FPS, V-Sync, shaders built before play.";
    }

    menu::Pages s_pages;

    void BuildMenu()
    {
        using menu::Row;
        s_menu.version = std::string(WET_VERSION).substr(0, std::string(WET_VERSION).find(' '));   // the plain number; the commit is in the bug report
        s_menu.play = Later(Play);
        s_menu.handheld = [] {
            s_menu.Ask({ "Use the handheld preset?",
                         { "For handheld PCs (Ryzen Z1 Extreme and similar): 720p with AMD FSR, FXAA,", "40 FPS, V-Sync on, and shaders built before play." },
                         "Apply", Later(HandheldPreset) });
        };
        s_menu.busy = [] { return s_bindings.Waiting(); };
        s_bindings.key = [](int i) { return s_ini.GetString(std::string("key_") + wet::keybinds::kActions[i].id, wet::keybinds::kActions[i].fallback); };
        s_bindings.setKey = [](int i, const std::string& v) { s_ini.SetString(std::string("key_") + wet::keybinds::kActions[i].id, v); };
        s_bindings.mouse = [](int b) { return s_ini.GetString(wet::keybinds::kMouseButtons[b].id, wet::keybinds::kMouseButtons[b].fallback); };
        s_bindings.setMouse = [](int b, const std::string& v) { s_ini.SetString(wet::keybinds::kMouseButtons[b].id, v); };
        s_bindings.down = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };

        s_pages.get = Get;
        s_pages.set = [](const char* key, int v) { s_ini.Set(key, v); };
        s_pages.keyBindings = Later([] {
            s_menu.Open({ "key-bindings", "Key bindings", "Which key or mouse button does what.", [] { return s_bindings.Rows(); } });
        });
        s_menu.sections = s_pages.All();
        auto& all = s_menu.sections;
        // What only the launcher has, on the same pages.
        auto add = [&all](const std::string& id, bool first, std::function<std::vector<Row>()> more) {
            for (auto& s : all)
                if (s.id == id)
                    s.rows = [rows = s.rows, first, more] {
                        std::vector<Row> a = first ? more() : rows(), b = first ? rows() : more();
                        a.insert(a.end(), std::make_move_iterator(b.begin()), std::make_move_iterator(b.end()));
                        return a;
                    };
        };
        add("general", false, [] {
            return std::vector<Row>{
                Button("Saves", "Manage", [] {
                    s_menu.Open({ "saves", "Saves", "Back up your saves, or bring them in from another PC.", [] {
                        return std::vector<Row>{
                            Button("Saves folder", "Open", OpenSaves, "Shows the folder with your saves and achievements."),
                            Button("Back up", "Save as", BackupSaves, "Puts your saves and achievements in one zip file."),
                            Button("Import a backup", "Choose", [] { ImportSaves(true); }, "Brings saves back from such a zip file. The current ones are backed up first."),
                            Button("Import a folder", "Choose", [] { ImportSaves(false); }, "Brings saves in from another PC or from Xenia. The current ones are backed up first."),
                        };
                    } });
                }, "Open the saves folder, back your saves up, or import them."),
                Button("Clean up", "Choose", [] {
                    s_menu.Open({ "clean-up", "Clean up", "Free up disk space, or start the shader cache afresh.", [] {
                        return std::vector<Row>{
                            Button("Disk space", "Free up", FreeSpace, "Deletes what only building the game needed. You are asked first."),
                            Button("Shader cache", "Clear", ClearShaders, "It is rebuilt as you play. You are asked first."),
                        };
                    } });
                }, "Free up disk space, or clear the shader cache."),
            };
        });
        add("display", true, [] {
            return std::vector<Row>{ menu::List("Monitor", s_monitorNames, ChosenMonitor, ChooseMonitor, "The screen the game opens on.") };
        });
        add("controls", false, [] {
            return std::vector<Row>{ Button("Controller test", "Open", OpenPadTest, "Shows what the game sees from your controllers.") };
        });
        all.push_back({ "music", "Music", "Your own songs in place of the game's music.", [] {
            std::vector<Row> rows{
                menu::List("Play your songs", { "Off", "With the game's music", "All the time" }, Reads("music_mode"), Writes("music_mode"),
                     "A new song each time the game's music starts, or one after another. Turn the game's own music down in its options."),
                menu::Slide("Volume", 0, 100, "%", Reads("music_volume"), Writes("music_volume"), "How loud your songs play."),
                menu::Check("Shuffle", Reads("music_shuffle"), Writes("music_shuffle"), "Plays your songs in a random order."),
                Button("Music folder", "Choose", ChooseMusicFolder, "Where your MP3, M4A, FLAC, WAV or WMA files are."),
                Button("Open the folder", "Open", OpenMusicFolder, "Put your songs in here."),
                menu::Note(s_musicText),
            };
            return rows;
        } });
        all.push_back({ "help", "Help", "Updates, bug reports and your achievements.", [] {
            std::vector<Row> rows{
                Button("Updates", s_updateAvailable ? "Update now" : s_checking ? "Checking..." : "Check", CheckForUpdates, "Looks for a new release on GitHub."),
                Button("Report a bug", "Open", ReportBug, "Gathers the logs and opens the bug report page."),
                Button("Achievements", "Show", OpenAchievements, "What you have unlocked so far."),
                Button("All options", "Reset", [] {
                    s_menu.Ask({ "Reset all options?",
                                 { "Every option goes back to its default.", "Kept: key bindings, monitor, fullscreen, resolution, anti-aliasing and scaling." },
                                 "Reset", [] {
                                     for (const Option& o : kOptions)
                                         if (!o.keep)
                                             s_ini.Set(o.key, o.def);
                                     s_pages.customFps = false;
                                     s_menu.notice = "The options are back to their defaults.";
                                 }, true });
                }, "Puts the options back to how they came."),
            };
            if (!s_updateNote.empty())
                rows.push_back(menu::Note(s_updateNote));
            return rows;
        } });
    }

    // ---- The window ----
    // The page keeps its 16:9 shape; a window of another shape has black beside it.
    void Paint(HWND hwnd)
    {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT r;
        GetClientRect(hwnd, &r);
        if (r.right > 0 && r.bottom > 0)
        {
            s_canvas->Resize(r.right, r.bottom);
            DrawMenu();
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
            bi.bmiHeader.biWidth = r.right;
            bi.bmiHeader.biHeight = -r.bottom;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            SetDIBitsToDevice(dc, 0, 0, DWORD(r.right), DWORD(r.bottom), 0, 0, 0, UINT(r.bottom), s_canvas->Pixels(), &bi, DIB_RGB_COLORS);
        }
        EndPaint(hwnd, &ps);
    }

    void Mouse(LPARAM lp)
    {
        s_input.x = s_canvas->UnitX(short(LOWORD(lp))), s_input.y = s_canvas->UnitY(short(HIWORD(lp)));
    }

    LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        switch (msg)
        {
        case WM_PAINT: Paint(hwnd); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_SIZE: Redraw(); return 0;
        case WM_GETMINMAXINFO:
            reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize = { 800, 480 };
            return 0;
        case WM_MOUSEMOVE:
        {
            const float x = s_input.x, y = s_input.y;
            Mouse(lp);
            if (x == s_input.x && y == s_input.y)
                return 0;   // Windows also sends these when only what is under the mouse changed
            s_input.moved = true;
            s_input.down = (wp & MK_LBUTTON) != 0;
            TRACKMOUSEEVENT t{ sizeof(t), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&t);
            Redraw();
            return 0;
        }
        case WM_MOUSELEAVE:
            s_input.x = s_input.y = -1;
            Redraw();
            return 0;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
            SetCapture(hwnd);
            Mouse(lp);
            s_bindings.Stop();
            s_input.down = s_input.click = true;
            Act();
            return 0;
        case WM_LBUTTONUP:
            ReleaseCapture();
            s_input.down = false;
            Redraw();
            return 0;
        case WM_RBUTTONDOWN:
            Mouse(lp);
            s_input.rightClick = true;
            Act();
            return 0;
        case WM_MOUSEWHEEL:
            s_input.wheel += float(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA;
            Redraw();
            return 0;
        case WM_KEYDOWN:
            if (s_bindings.Waiting())
                return 0;
            switch (wp)
            {
            case VK_UP: s_input.up = true; break;
            case VK_DOWN: s_input.dn = true; break;
            case VK_LEFT: s_input.left = true; break;
            case VK_RIGHT: s_input.right = true; break;
            case VK_RETURN:
            case VK_SPACE:
                if (lp & (1 << 30))
                    return 0;   // held down: once is enough
                s_input.ok = true;
                break;
            case VK_ESCAPE:
            case VK_BACK: s_input.back = true; break;
            case VK_PRIOR: s_input.prev = true; break;
            case VK_NEXT: s_input.next = true; break;
            case VK_TAB: (GetKeyState(VK_SHIFT) < 0 ? s_input.prev : s_input.next) = true; break;
            default: return 0;
            }
            Act();
            return 0;
        case WM_TIMER:
            if (s_testing && !s_menu.Paged())
                s_testing = false;
            if (s_bindings.Poll() || s_testing)
                Redraw();
            return 0;
        case kLater:
        {
            std::unique_ptr<std::function<void()>> act(reinterpret_cast<std::function<void()>*>(lp));
            (*act)();
            Redraw();
            return 0;
        }
        case kUpdateResult:
        {
            std::unique_ptr<std::wstring> text(reinterpret_cast<std::wstring*>(lp));
            s_checking = false;
            s_updateNote = ToUtf8(*text);
            Redraw();
            return 0;
        }
        case WM_CLOSE:
            SaveSettings();   // keep changes even without playing
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    // --snapshot <png> [section] [row] [page]: a picture of the menu, without opening a window
    // (page: 1 opens the lit row's page). The GitHub build takes one of every section.
    int Snapshot(int argc, wchar_t** argv)
    {
        s_canvas->Resize(1920, 1080);
        s_menu.Go(argc > 3 ? _wtoi(argv[3]) : 0, argc > 4 ? _wtoi(argv[4]) : -1);
        DrawMenu();
        if (argc > 5 && _wtoi(argv[5]))
        {
            s_input.ok = true;
            DrawMenu();
            MSG msg;
            while (PeekMessageW(&msg, s_window, kLater, kLater, PM_REMOVE))
                DispatchMessageW(&msg);
            DrawMenu();
        }
        std::vector<uint8_t> rgb;
        rgb.reserve(1920 * 1080 * 3);
        for (int i = 0; i < 1920 * 1080; i++)
            for (int shift : { 16, 8, 0 })
                rgb.push_back(uint8_t(s_canvas->Pixels()[i] >> shift));
        int size = 0;
        unsigned char* png = stbi_write_png_to_mem(rgb.data(), 1920 * 3, 1920, 1080, 3, &size);
        std::ofstream out(fs::path(argv[2]), std::ios::binary);
        out.write(reinterpret_cast<const char*>(png), size);
        return out ? 0 : 1;
    }

    // Controllers: the same keys as above, through pad.h.
    void StartPad()
    {
        launcher_pad::Host host;
        host.window = s_window;
        host.play = [] {
            if (s_menu.canPlay && !s_testing)
                Later(Play)();
        };
        host.section = [](int way) { PostMessageW(s_window, WM_KEYDOWN, way < 0 ? VK_PRIOR : VK_NEXT, 0); };
        host.testing = [] { return s_testing; };
        host.back = [] { PostMessageW(s_window, WM_KEYDOWN, VK_ESCAPE, 0); };
        host.changed = [](bool, bool) { Redraw(); };
        launcher_pad::Start(host);
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show)
{
    SetProcessDPIAware();
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    s_dir = fs::path(self).parent_path();
    s_iniPath = s_dir / "wet.ini";
    s_gameDir = FindGame();
    s_hddDir = s_gameDir.empty() ? s_dir / "game" / "hdd" : s_gameDir.parent_path() / "hdd";
    // First start (no wet.ini yet): resolution and anti-aliasing to suit the
    // graphics card, rather than the same for every PC.
    if (!fs::exists(s_iniPath))
    {
        wet::gpu_info::Info gpu = wet::gpu_info::Query();
        wet::gpu_info::Recommended r = wet::gpu_info::Recommend(gpu);
        s_ini.Set("resolution_scale", r.scale);
        s_ini.Set("antialiasing", r.aa);
        s_ini.Set("filter", r.filter);
        if (gpu.found)
            s_menu.notice = "Settings picked for " + gpu.name + " (" + r.tier + "). Change them here any time.";
    }
    s_ini.Load(s_iniPath);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    s_canvas = std::make_unique<launcher::BitmapCanvas>(LoadArt, OtherFonts);
    s_musicFolder = s_ini.GetString("music_folder", "");
    UpdateMusicFolder();
    FindMonitors();
    UpdateStatus();
    BuildMenu();

    WNDCLASSEXW wc{ sizeof(wc) };
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"WetLauncher";
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    RegisterClassExW(&wc);

    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const bool snapshot = argc > 2 && !lstrcmpW(argv[1], L"--snapshot");

    // As large as reads well: 1440 x 810 at 100%, within the screen.
    HDC screen = GetDC(nullptr);
    const double dpi = GetDeviceCaps(screen, LOGPIXELSY) / 96.0;
    ReleaseDC(nullptr, screen);
    RECT work{ 0, 0, 1920, 1080 };
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const DWORD style = WS_OVERLAPPEDWINDOW;
    RECT edge{ 0, 0, 0, 0 };
    AdjustWindowRect(&edge, style, FALSE);
    const int frameW = edge.right - edge.left, frameH = edge.bottom - edge.top;
    const double room = std::min((work.right - work.left) * 0.94 - frameW, ((work.bottom - work.top) * 0.94 - frameH) * 16 / 9);
    const int cw = int(std::min(room, 1440 * dpi)), w = cw + frameW, h = cw * 9 / 16 + frameH;
    std::wstring title = L"WET Recompiled " + Wide(s_menu.version);
    s_window = CreateWindowExW(0, wc.lpszClassName, title.c_str(), style, work.left + (work.right - work.left - w) / 2,
                               work.top + (work.bottom - work.top - h) / 2, w, h, nullptr, nullptr, instance, nullptr);
    if (snapshot)
        return Snapshot(argc, argv);
    wet::theme::DarkTitleBar(s_window);
    ShowWindow(s_window, show);
    SetTimer(s_window, kTick, 30, nullptr);
    StartPad();

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0))
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    launcher_pad::Stop();
    return 0;
}
