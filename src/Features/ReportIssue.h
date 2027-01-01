// Debug builds only: "report issue here", for playtesting. F9 saves what's needed to find and repeat an
// issue, then pauses the game (in single player) and asks the player to describe it (TextPrompt.h). Enter
// saves the description, Esc leaves it for later. Where the game can't ask, such as in its menus, it's only saved.
//
//   report [NOTE]   the same from outside, without asking; replies with the issue's number
//
// Each report is a row in the repository's docs/issues.tsv, with the status "new" until it's described, then
// "open", and a folder docs/issues/NNN:
//   report.json        map, position, weapon, cover, held keys, characters and objects nearby, and every simple
//                      property of the player's pawn, controller and weapon
//   screenshot.png     the next frame
//   R6_SaveCHECKPOINT  the campaign checkpoint at that time
//   HouseRules.ini, log.txt   the mod's settings and its last log lines
#pragma once
#include "CommandListener.h"
#include "CoverControl.h"
#include "GameThread.h"
#include "GamepadControl.h"
#include "Notice.h"
#include "Screenshot.h"
#include "TextPrompt.h"
#include <algorithm>
#include <deque>
#include <fstream>
#include <shlobj.h>
#include <sstream>

// The game's objects as JSON. Game thread only.
class ObjectReport
{
public:
    using Json = CommandPipe::Json;

    // Reads every loaded class's properties and every actor: one pass over some 140,000 objects.
    ObjectReport()
    {
        using namespace Vegas2::Engine;
        TArray objects;
        if (!Locate() || !SafeRead(Detail::g_objects, objects))
            return;
        for (int i = 0; i < objects.num; i++)
        {
            uint8_t *o, *c;
            if (!SafeRead(objects.data + i * 4, o) || !o || !SafeRead(o + ObjectClass, c) || !c)
                continue;
            const ClassInfo& info = InfoOf(c);
            if (info.property)
                m_properties[OuterOf(o)].push_back(o);
            else if (info.actor)
                m_actors.push_back(o);
        }
    }

    // Every property with a simple value, declared in the object's class or one it derives from.
    std::string Properties(uint8_t* object)
    {
        using namespace Vegas2::Engine;
        Json j;
        for (uint8_t* c = ClassOf(object); c; c = SuperOf(c))
        {
            Json own;
            for (uint8_t* p : m_properties[c])
                Value(own, object, p);
            if (!own.Members().empty())
                j.Raw(ObjectNameOf(c).c_str(), own.Object());
        }
        return j.Object();
    }

    // The characters anywhere on the map, and the closest other actors within Radius.
    void Surroundings(Json& j, const float* center)
    {
        using namespace Vegas2;
        struct Found
        {
            double distance;
            std::string json;
        };
        std::vector<Found> characters, others;
        for (uint8_t* a : m_actors)
        {
            float at[3];
            if (!SafeRead(a + Actors::Actor::Location, at) || (at[0] == 0 && at[1] == 0 && at[2] == 0))
                continue;
            const double x = at[0] - center[0], y = at[1] - center[1], z = at[2] - center[2],
                         distance = sqrt(x * x + y * y + z * z);
            const bool character = InfoOf(Engine::ClassOf(a)).pawn;
            if (!(character || distance < Radius))
                continue;
            Json one;
            const double location[3] = { at[0], at[1], at[2] };
            one.Str("class", Engine::ObjectNameOf(Engine::ClassOf(a))).Str("name", Engine::ObjectNameOf(a));
            one.Num("distance", distance).Nums("location", location, 3);
            (character ? characters : others).push_back({ distance, one.Object() });
        }
        for (auto* list : { &characters, &others })
        {
            std::sort(list->begin(), list->end(), [](const Found& a, const Found& b) { return a.distance < b.distance; });
            std::string all;
            for (size_t i = 0; i < list->size() && i < MaxListed; i++)
                all += (i ? "," : "") + (*list)[i].json;
            j.Raw(list == &characters ? "characters" : "nearby", "[" + all + "]");
        }
    }

private:
    static constexpr double Radius = 800;  // Unreal units
    static constexpr size_t MaxListed = 80;

    struct ClassInfo
    {
        bool property, actor, pawn;
    };

    static uint8_t* SuperOf(const uint8_t* cls)
    {
        uint8_t* super;
        return SafeRead(cls + Vegas2::Engine::StructSuper, super) ? super : nullptr;
    }

    const ClassInfo& InfoOf(uint8_t* cls)
    {
        auto it = m_classes.find(cls);
        if (it != m_classes.end())
            return it->second;
        ClassInfo info = {};
        int depth = 0;
        for (uint8_t* c = cls; c && depth < 32; c = SuperOf(c), depth++)
        {
            const std::string name = Vegas2::Engine::ObjectNameOf(c);
            info.property |= name == "Property";
            info.actor |= name == Vegas2::Actors::Actor::Class;
            info.pawn |= name == Vegas2::Actors::Pawn::Class;
        }
        return m_classes[cls] = info;
    }

    template <typename T>
    static T Read(const uint8_t* at)
    {
        T value = {};
        SafeRead(at, value);
        return value;
    }

    static double Finite(float f) { return isfinite(f) ? f : 0; }  // JSON has no NaN

    static void Value(Json& j, uint8_t* object, uint8_t* property)
    {
        using namespace Vegas2::Engine;
        const std::string type = ObjectNameOf(ClassOf(property)), name = ObjectNameOf(property);
        const uint8_t* at = object + Read<int32_t>(property + PropertyOffset);
        if (type == "BoolProperty")
            j.Bool(name.c_str(), (Read<uint32_t>(at) & Read<uint32_t>(property + BoolPropertyBitMask)) != 0);
        else if (type == "ByteProperty")
            j.Int(name.c_str(), Read<uint8_t>(at));
        else if (type == "IntProperty")
            j.Int(name.c_str(), Read<int32_t>(at));
        else if (type == "FloatProperty")
            j.Num(name.c_str(), Finite(Read<float>(at)));
        else if (type == "NameProperty")
        {
            const uint32_t value = Read<uint32_t>(at), number = value >> NameIndexBits;
            j.Str(name.c_str(), NameText(value & ((1u << NameIndexBits) - 1)) +
                                    (number ? "_" + std::to_string(number - 1) : std::string()));
        }
        else if (type == "ObjectProperty")
        {
            uint8_t* value = Read<uint8_t*>(at);
            j.Str(name.c_str(), IsAlive(value) ? ObjectNameOf(value) : "None");
        }
        else if (type == "StructProperty")
        {
            const std::string kind = ObjectNameOf(Read<uint8_t*>(property + StructPropertyStruct));
            double v[3];
            for (int i = 0; i < 3; i++)
                v[i] = kind == "Vector" ? Finite(Read<float>(at + i * 4))
                                        : CommandListener::Degrees(Read<int32_t>(at + i * 4));
            if (kind == "Vector" || kind == "Rotator")
                j.Nums(name.c_str(), v, 3);
        }
    }

    std::map<uint8_t*, ClassInfo> m_classes;
    std::map<uint8_t*, std::vector<uint8_t*>> m_properties;  // by the class that declares them
    std::vector<uint8_t*> m_actors;
};

class ReportIssue final : public DebugTool
{
public:
    bool Install(const ModuleText& m) override
    {
        if (!GameThread::Create(m))
            return false;
        if (!Notice::Create() || !GameThread::OnTick(&OnTick))
        {
            GameThread::Remove(&OnTick);
            return false;
        }
        if (!TextPrompt::Create(m))
            Warn("report issue: can't ask for descriptions in the game, only save issues");
        CommandPipe::Register("report", "report [NOTE]  (save everything about this moment as an issue, like F9 in the game)",
                              [](const CommandPipe::RequestPtr& r) {
                                  std::string error;
                                  const int number = Report(r->rest, false, error);
                                  if (number)
                                      r->Reply(CommandPipe::Json().Int("issue", number).Str("folder", Folder(number)));
                                  else
                                      r->Fail("%s", error.c_str());
                              });
        return true;
    }

    void Tick() override
    {
        if (!m_drawing)
            m_drawing = D3D9Draws::Acquire();
    }

    void Remove() override
    {
        TextPrompt::Remove();
        GameThread::Remove(&OnTick);
        if (m_drawing)
            D3D9Draws::Release();
        m_drawing = false;
    }

private:
    static constexpr int Key = VK_F9;
    static constexpr size_t LogLines = 150;

    static void OnTick(uint8_t*)
    {
        static bool wasDown = false;
        const bool down = (GetAsyncKeyState(Key) & 0x8000) != 0;
        DWORD process = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &process);
        if (down && !wasDown && process == GetCurrentProcessId() && !TextPrompt::IsOpen())
            CommandPipe::Post([] {  // so a crash in it is caught
                std::string error;
                if (!Report("", true, error))
                {
                    Warn("report issue: %s", error.c_str());
                    Notice::Show("Issue NOT saved: " + error);
                }
            });
        wasDown = down;
    }

    static std::string DocsFolder()
    {
        // The debug build compiles with /FC, which makes __FILE__ this header's full path.
        std::string path = __FILE__;
        for (int up = 0; up < 3; up++)  // ReportIssue.h, Features, src
            path.resize((std::min)(path.size(), path.find_last_of("\\/")));
        return path + "\\docs\\";
    }

    static std::string Folder(int number)
    {
        char name[16];
        sprintf_s(name, "%03d", number);
        return DocsFolder() + "issues\\" + name;
    }

    // The number after the last one in the list; 0 if there's no folder for it.
    static int NewIssue(const std::string& list, std::string& error)
    {
        int number = 1;
        std::ifstream file(list);
        for (std::string row; std::getline(file, row);)
            number = (std::max)(number, atoi(row.c_str()) + 1);
        CreateDirectoryA((DocsFolder() + "issues").c_str(), nullptr);
        while (!CreateDirectoryA(Folder(number).c_str(), nullptr))
        {
            if (GetLastError() != ERROR_ALREADY_EXISTS)
            {
                error = "can't create " + Folder(number);
                return 0;
            }
            number++;
        }
        return number;
    }

    // Saves everything but the screenshot, which follows with the next frame. Returns the issue's number, or 0.
    // With ask, the player is then asked for a description.
    static int Report(const std::string& note, bool ask, std::string& error)
    {
        using namespace Vegas2;
        const std::string list = DocsFolder() + "issues.tsv";
        const int number = NewIssue(list, error);
        if (!number)
            return 0;
        const std::string folder = Folder(number);
        SYSTEMTIME t;
        GetLocalTime(&t);
        char time[32];
        sprintf_s(time, "%04d-%02d-%02d %02d:%02d:%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);

        uint8_t *pc = CommandListener::LocalController(), *pawn = CommandListener::LocalPawn();
        uint8_t* weapon = CommandListener::ObjectProperty(pawn, Actors::Pawn::Class, Actors::Pawn::WeaponProperty);
        CommandPipe::Json j;
        j.Int("issue", number).Str("time", time).Str("build", __DATE__ " " __TIME__).Str("note", note);
        j.Raw("state", CommandListener::State().Object());
        if (pc)
            j.Raw("cover", CoverControl::State(pc).Object());
        j.Strs("keys", HeldKeys()).Raw("controller", GamepadControl::Pads());
        {
            ObjectReport objects;
            float location[3];
            if (pawn && SafeRead(pawn + Actors::Actor::Location, location))
                objects.Surroundings(j, location);
            if (pawn)
                j.Raw("pawn", objects.Properties(pawn));
            if (pc)
                j.Raw("playerController", objects.Properties(pc));
            if (weapon)
                j.Raw("weapon", objects.Properties(weapon));
        }
        std::ofstream report(folder + "\\report.json", std::ios::binary);
        report << j.Object() << "\n";
        report.close();
        if (!report)
        {
            error = "can't write " + folder + "\\report.json";
            return 0;
        }
        CopyFileA((std::string(ModuleDir()) + "HouseRules.ini").c_str(), (folder + "\\HouseRules.ini").c_str(), FALSE);
        SaveLog(folder + "\\log.txt");
        char documents[MAX_PATH];
        if (SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_PERSONAL, nullptr, 0, documents)))
            CopyFileA((std::string(documents) + "\\" + Mission::SaveFolder + "\\" + Mission::CheckpointFile).c_str(),
                      (folder + "\\" + Mission::CheckpointFile).c_str(), FALSE);
        if (!AddRow(list, number, time, pawn, pc, weapon, note))
        {
            error = "can't write to " + list + " (is it open in another program?)";
            return 0;
        }
        Log("report issue: saved issue %d", number);
        SaveScreenshot(number, folder + "\\screenshot.png", ask);
        return number;
    }

    static bool AddRow(const std::string& list, int number, const char* time, uint8_t* pawn, uint8_t* pc,
                       uint8_t* weapon, std::string note)
    {
        using namespace Vegas2;
        const bool isNew = GetFileAttributesA(list.c_str()) == INVALID_FILE_ATTRIBUTES;
        std::ofstream file(list, std::ios::binary | std::ios::app);
        if (isNew)
            file << "issue\ttime\tmap\tx\ty\tz\tpitch\tyaw\tweapon\tstatus\tdescription\n";
        float at[3] = {};
        int32_t view[3] = {};
        if (pawn)
            SafeRead(pawn + Actors::Actor::Location, at);
        const int rotation = CommandListener::PropertyOffset(Actors::Actor::Class, Actors::Actor::RotationProperty,
                                                             "StructProperty");
        if (pc && rotation >= 0)
            SafeRead(pc + rotation, view);
        char numbers[128];
        sprintf_s(numbers, "%.1f\t%.1f\t%.1f\t%.1f\t%.1f", at[0], at[1], at[2], CommandListener::Degrees(view[0]),
                  CommandListener::Degrees(view[1]));
        std::replace(note.begin(), note.end(), '\t', ' ');
        file << number << '\t' << time << '\t' << CommandListener::MapName() << '\t' << numbers << '\t'
             << (weapon ? Engine::ObjectNameOf(Engine::ClassOf(weapon)) : "") << (note.empty() ? "\tnew\t" : "\topen\t")
             << note << '\n';
        file.close();
        return !file.fail();
    }

    static void SaveLog(const std::string& path)
    {
        std::ifstream log(std::string(ModuleDir()) + "HouseRules.log");
        std::deque<std::string> last;
        for (std::string line; std::getline(log, line);)
        {
            last.push_back(line);
            if (last.size() > LogLines)
                last.pop_front();
        }
        std::ofstream out(path);
        for (const std::string& line : last)
            out << line << '\n';
    }

    // Opens the text box, and pauses the game meanwhile if it's single player and not paused already.
    static void Ask(int number)
    {
        const std::string name = "Issue " + std::to_string(number);
        const bool asked = TextPrompt::Open(L"ISSUE " + std::to_wstring(number) + L": ",
                                            [number, name](bool sent, const std::string& text) {
                                                CommandPipe::Post(Resume);  // not from inside the game's menu code
                                                if (!sent)
                                                    Notice::Show(name + " saved, without a description");
                                                else if (Describe(number, text))
                                                    Notice::Show(name + " saved");
                                                else
                                                    Notice::Show(name + " saved, but the list is locked: see description.txt");
                                            });
        if (!asked)
            return Notice::Show(name + " saved");
        uint8_t* world = World();
        uint8_t netMode;
        const int mode = CommandListener::PropertyOffset(Vegas2::Engine::WorldInfo::Class, Vegas2::Engine::WorldInfo::NetModeProperty, "ByteProperty");
        s_paused = world && mode >= 0 && SafeRead(world + mode, netMode) && netMode == Vegas2::Engine::WorldInfo::Standalone &&
                   !Paused(world);
        if (s_paused)
            TogglePause();
    }

    static void Resume()
    {
        uint8_t* world = World();
        if (s_paused && world && Paused(world))
            TogglePause();
        s_paused = false;
    }

    static uint8_t* World()
    {
        return CommandListener::ObjectProperty(CommandListener::LocalController(), Vegas2::Engine::WorldInfo::OwnerClass,
                                               Vegas2::Engine::WorldInfo::OwnerProperty);
    }

    static bool Paused(uint8_t* world)
    {
        return CommandListener::ObjectProperty(world, Vegas2::Engine::WorldInfo::Class, Vegas2::Engine::WorldInfo::PauserProperty) != nullptr;
    }

    static void TogglePause()
    {
        std::string output, error;
        if (!CommandListener::ConsoleCommand(Vegas2::Engine::WorldInfo::PauseCommand, output, error))
            Warn("report issue: pausing failed: %s", error.c_str());
    }

    // Puts the description in the issue's row. If the list can't be written, it goes into the issue's folder.
    static bool Describe(int number, std::string text)
    {
        std::replace(text.begin(), text.end(), '\t', ' ');
        const std::string list = DocsFolder() + "issues.tsv", changed = list + ".tmp";
        std::stringstream rows;
        rows << std::ifstream(list, std::ios::binary).rdbuf();
        std::string all;
        bool found = false;
        for (std::string row; std::getline(rows, row);)
        {
            const size_t description = row.rfind('\t');
            const size_t status = description == std::string::npos || !description ? std::string::npos
                                                                                    : row.rfind('\t', description - 1);
            if (atoi(row.c_str()) == number && status != std::string::npos)
            {
                const bool cr = row.back() == '\r';
                row = row.substr(0, status) + "\topen\t" + text + (cr ? "\r" : "");
                found = true;
            }
            all += row + "\n";
        }
        if (found)
        {
            std::ofstream file(changed, std::ios::binary);
            file << all;
            file.close();
            if (file && MoveFileExA(changed.c_str(), list.c_str(), MOVEFILE_REPLACE_EXISTING))
                return true;
            DeleteFileA(changed.c_str());
        }
        Warn("report issue: can't write the description of issue %d to %s", number, list.c_str());
        std::ofstream(Folder(number) + "\\description.txt", std::ios::binary) << text << "\n";
        return false;
    }

    // The frame is copied before the notice or the text box is drawn over it.
    static void SaveScreenshot(int number, const std::string& path, bool ask)
    {
        ScreenshotCapture::Request({ 0, "", [number, path, ask](std::vector<uint8_t> bgr, UINT width, UINT height,
                                                                const char* error) {
            const std::string saved = "Issue " + std::to_string(number) + " saved";
            if (ask)
                CommandPipe::Post([number] { Ask(number); });
            if (error)
            {
                Warn("report issue: no screenshot: %s", error);
                Notice::Show(saved + ", without a screenshot");
                return;
            }
            std::thread([saved, ask, path, bgr = std::move(bgr), width, height] {  // encoding takes a while
                const bool failed = !Png::Write(path, bgr, width, height);
                if (failed)
                    Warn("report issue: writing the PNG failed: %s", path.c_str());
                if (failed || !ask)
                    Notice::Show(failed ? saved + ", without a screenshot" : saved);
            }).detach();
        } });
    }

    // Names of the keys and mouse buttons down now, but for the report key itself.
    static std::vector<std::string> HeldKeys()
    {
        static const char* const mouse[] = { "", "Left mouse", "Right mouse", "", "Middle mouse", "Mouse 4", "Mouse 5" };
        std::vector<std::string> held;
        for (int key = 1; key < 255; key++)
        {
            // Shift, Ctrl and Alt also come as their left and right versions
            if (key == Key || key == VK_SHIFT || key == VK_CONTROL || key == VK_MENU || !(GetAsyncKeyState(key) & 0x8000))
                continue;
            char name[64] = "";
            if (key < 7)
                strcpy_s(name, mouse[key]);
            else if (const UINT scan = MapVirtualKeyA(key, MAPVK_VK_TO_VSC_EX))
                GetKeyNameTextA((scan & 0xFF) << 16 | ((scan & 0xFF00) ? 1 << 24 : 0), name, sizeof(name));
            held.push_back(name[0] ? name : "key " + std::to_string(key));
        }
        return held;
    }

    bool m_drawing = false;
    static inline bool s_paused = false;  // by Ask
};
