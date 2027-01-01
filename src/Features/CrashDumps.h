// Debug builds only: every crash leaves a dump in Binaries\CrashDumps, however the game was started.
//
//   crash_DATE_TIME.dmp   threads, stacks, modules, the modules' data and what the stacks point to
//   crash_DATE_TIME.txt   the exception, where it happened, the registers and the game's own message
//
// `python tools/crash.py` reads the newest. A crash ends in one of three places, and each is watched:
//   CrashFilter   exceptions in the game's main loop and render thread
//   HandleError   the last thing before the game's error box, for fatal errors without an exception
//   Windows' unhandled exception filter, for the other threads and until the game's loop runs
// The game runs for some seconds before the features are installed, so main.cpp's settings thread calls
// InstallEarly as soon as SteamStub has decrypted the code.
//
// The dump is written by a thread of its own, started beforehand: the one that crashed may be out of stack.
// It uses Windows' dbghelp.dll; the one in the game's folder is older.
#pragma once
#include "CommandListener.h"
#include "../Core/D3D9Draws.h"
#include <dbghelp.h>
#include <algorithm>
#include <string>
#include <vector>

class CrashDumps final : public DebugTool
{
public:
    // From DllMain: before the game's code runs.
    static void Prepare()
    {
        s_request = CreateEventA(nullptr, FALSE, FALSE, nullptr);
        s_done = CreateEventA(nullptr, FALSE, FALSE, nullptr);
        CloseHandle(CreateThread(nullptr, 0, Writer, nullptr, 0, nullptr));
        WatchUnhandled();
    }

    // Settings thread, until Install has run. The code is decrypted bit by bit, so both functions must have been
    // there in two rounds before they're hooked.
    static void InstallEarly(const ModuleText& m)
    {
        WatchUnhandled();  // the game's C runtime sets its own while it starts
        if (s_hooked || s_failed)
            return;
        static bool seen;
        const bool there = Contains(m, FilterMark) && Contains(m, ErrorMark);
        if (there && seen && Hooks::Initialize())
            Hook(m);
        seen = there;
    }

    bool Install(const ModuleText& m) override
    {
        if (!s_hooked && !s_failed)
            Hook(m);
        WatchUnhandled();
        D3D9Draws::OnPresent(&OnPresent);
        if (GameThread::Create(m))
        {
            GameThread::OnTick(&OnTick);
            s_onTick = true;
        }
        CommandPipe::Register("crash", "crash main|render|thread  (crash the game there, to test the crash dumps)",
                              [](const CommandPipe::RequestPtr& r) {
                                  if (r->rest == "main")
                                      s_crashMain = true;
                                  else if (r->rest == "render")
                                      s_crashRender = true;
                                  else if (r->rest == "thread")
                                      CloseHandle(CreateThread(nullptr, 0, CrashThread, nullptr, 0, nullptr));
                                  else
                                      return r->Fail("main, render or thread?");
                                  r->Reply();
                              });
        return true;
    }

    // The C runtimes set filters of their own.
    void Tick() override { WatchUnhandled(); }

    void Remove() override
    {
        s_filter.Remove();
        s_handleError.Remove();
        s_hooked = false;
        if (s_onTick)
            GameThread::Remove(&OnTick);
        s_onTick = false;
        SetUnhandledExceptionFilter(s_previous);
    }

private:
    static constexpr int Keep = 10;      // dumps in the folder
    static constexpr LONG MaxDumps = 3;  // of one run: several threads can crash, and one can again and again
    static constexpr DWORD WriteMs = 60000;

    // Parts of the two signatures without addresses, to look for cheaply.
    static constexpr uint8_t FilterMark[] = { 0x81, 0xEC, 0xD4, 0x01, 0x00, 0x00, 0x53, 0x33, 0xDB, 0x68 };
    static constexpr uint8_t ErrorMark[] = { 0x51, 0x53, 0x56, 0x33, 0xF6, 0x57, 0x89, 0x35 };

    template <size_t N>
    static bool Contains(const ModuleText& m, const uint8_t (&mark)[N])
    {
        const uint8_t* end = m.text + m.textSize;
        return std::search((const uint8_t*)m.text, end, mark, mark + N) != end;
    }

    static void Hook(const ModuleText& m)
    {
        using namespace Vegas2::Crashes;
        uint8_t* filter = FindUnique(m, CrashFilterSig);
        uint8_t* error = FindUnique(m, ErrorDevice::HandleErrorSig);
        if (error)
            s_message = *(const wchar_t**)(error + ErrorDevice::MessageAddr);
        const bool ok = filter && s_filter.Create(filter, (void*)&CrashFilter, "crash filter") && s_filter.Enable();
        const bool errorOk = error && s_handleError.Create(error, (void*)&HandleError, "fatal error") && s_handleError.Enable();
        s_hooked = ok || errorOk;
        s_failed = !s_hooked;
        if (ok && errorOk)
            Log("crash dumps: on");
        else
            Warn("crash dumps: crash filter %s, fatal errors %s", ok ? "on" : "not found", errorOk ? "on" : "not found");
    }

    static void WatchUnhandled()
    {
        LPTOP_LEVEL_EXCEPTION_FILTER old = SetUnhandledExceptionFilter(&Unhandled);
        if (old != &Unhandled)
            s_previous = old;
    }

    static int __cdecl CrashFilter(EXCEPTION_POINTERS* e)
    {
        Dump(e, "the game's crash filter");
        return s_filter.Original()(e);
    }

    static void __fastcall HandleError(void* device, void*)
    {
        if (!s_dumps)  // otherwise it's the message of the crash that was dumped
            Dump(nullptr, "a fatal error of the game");
        s_handleError.Original()(device);
    }

    static LONG WINAPI Unhandled(EXCEPTION_POINTERS* e)
    {
        Dump(e, "an unhandled exception");
        return s_previous && s_previous != &Unhandled ? s_previous(e) : EXCEPTION_CONTINUE_SEARCH;
    }

    // ---- writing ----

    static void Dump(EXCEPTION_POINTERS* e, const char* from)
    {
        while (InterlockedCompareExchange(&s_busy, 1, 0))  // another thread crashed too
            Sleep(10);
        // Windows can ask more than once about the same crash.
        static void* lastAddress;
        static DWORD lastThread;
        void* address = e ? e->ExceptionRecord->ExceptionAddress : nullptr;
        const bool again = s_dumps && address == lastAddress && GetCurrentThreadId() == lastThread;
        lastAddress = address;
        lastThread = GetCurrentThreadId();
        if (!again && s_dumps < MaxDumps)
        {
            s_dumps++;
            s_exception = e;
            s_from = from;
            s_thread = GetCurrentThreadId();
            SetEvent(s_request);
            if (WaitForSingleObject(s_done, WriteMs) == WAIT_OBJECT_0)
                LogSummary();
        }
        InterlockedExchange(&s_busy, 0);
    }

    static void LogSummary()
    {
        __try
        {
            Warn("CRASH: %s", s_summary);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }
    }

    static DWORD WINAPI Writer(LPVOID)
    {
        char path[MAX_PATH];
        GetSystemDirectoryA(path, MAX_PATH);
        strcat_s(path, "\\dbghelp.dll");
        HMODULE dbghelp = LoadLibraryA(path);
        s_write = dbghelp ? (MiniDumpWriteDump_t)GetProcAddress(dbghelp, "MiniDumpWriteDump") : nullptr;
        if (!s_write)
            Warn("crash dumps: no MiniDumpWriteDump, only text");
        sprintf_s(s_folder, "%sCrashDumps\\", ModuleDir());
        Prune();
        for (;;)
        {
            WaitForSingleObject(s_request, INFINITE);
            WriteGuarded();
            SetEvent(s_done);
        }
    }

    static void WriteGuarded()
    {
        __try
        {
            Write();
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            strcat_s(s_summary, " (writing the report failed)");
        }
    }

    // No memory from the heap here: the crash may have left it broken or locked.
    static void Write()
    {
        CreateDirectoryA(s_folder, nullptr);
        SYSTEMTIME t;
        GetLocalTime(&t);
        static char name[MAX_PATH], path[MAX_PATH];
        sprintf_s(name, "crash_%04d-%02d-%02d_%02d-%02d-%02d-%03d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
                  t.wSecond, t.wMilliseconds);

        const EXCEPTION_RECORD* record = s_exception ? s_exception->ExceptionRecord : nullptr;
        static char where[MAX_PATH];
        strcpy_s(where, "no exception");
        if (record)
            Describe(record->ExceptionAddress, where);
        sprintf_s(s_summary, "%s, code %08lX at %s, thread %lu; %s.dmp", s_from, record ? record->ExceptionCode : 0, where,
                  s_thread, name);

        sprintf_s(path, "%s%s.dmp", s_folder, name);
        const bool dumped = WriteMiniDump(path);
        if (!dumped)
            strcat_s(s_summary, " (couldn't be written)");

        static char text[16384];
        int n = sprintf_s(text, "%s\r\nDirect3D device hooked: %s\r\n", s_summary, D3D9Draws::Detail::g_hooked ? "yes" : "no");
        if (record)
        {
            const CONTEXT& c = *s_exception->ContextRecord;
            for (DWORD i = 0; i < record->NumberParameters && i < EXCEPTION_MAXIMUM_PARAMETERS; i++)
                n += sprintf_s(text + n, sizeof(text) - n, "parameter %lu: %08lX\r\n", i, (DWORD)record->ExceptionInformation[i]);
            n += sprintf_s(text + n, sizeof(text) - n,
                           "eip %08lX esp %08lX ebp %08lX\r\neax %08lX ebx %08lX ecx %08lX edx %08lX esi %08lX edi %08lX\r\n",
                           c.Eip, c.Esp, c.Ebp, c.Eax, c.Ebx, c.Ecx, c.Edx, c.Esi, c.Edi);
        }
        static wchar_t message[4096];
        if (s_message && SafeRead(s_message, message, sizeof(message)) && message[0])
        {
            message[4095] = 0;
            n += sprintf_s(text + n, sizeof(text) - n, "the game's message: ");
            n += WideCharToMultiByte(CP_UTF8, 0, message, -1, text + n, (int)sizeof(text) - n, nullptr, nullptr);
        }
        sprintf_s(path, "%s%s.txt", s_folder, name);
        HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        DWORD written;
        if (file != INVALID_HANDLE_VALUE)
        {
            WriteFile(file, text, (DWORD)strlen(text), &written, nullptr);
            CloseHandle(file);
        }
    }

    static bool WriteMiniDump(const char* path)
    {
        if (!s_write)
            return false;
        HANDLE file = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;
        MINIDUMP_EXCEPTION_INFORMATION e = { s_thread, s_exception, FALSE };
        const int rich = MiniDumpWithDataSegs | MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithThreadInfo |
                         MiniDumpWithUnloadedModules;
        bool ok = false;
        for (int type : { rich, (int)MiniDumpNormal })
        {
            SetFilePointer(file, 0, nullptr, FILE_BEGIN);
            SetEndOfFile(file);
            ok = s_write(GetCurrentProcess(), GetCurrentProcessId(), file, (MINIDUMP_TYPE)type, s_exception ? &e : nullptr,
                         nullptr, nullptr) != FALSE;
            if (ok)
                break;
        }
        CloseHandle(file);
        return ok;
    }

    // "module.dll+RVA"
    static void Describe(const void* address, char (&out)[MAX_PATH])
    {
        MEMORY_BASIC_INFORMATION mbi;
        char path[MAX_PATH];
        if (VirtualQuery(address, &mbi, sizeof(mbi)) && mbi.AllocationBase &&
            GetModuleFileNameA((HMODULE)mbi.AllocationBase, path, MAX_PATH))
        {
            const char* slash = strrchr(path, '\\');
            sprintf_s(out, "%s+%X", slash ? slash + 1 : path, (unsigned)((uintptr_t)address - (uintptr_t)mbi.AllocationBase));
        }
        else
            sprintf_s(out, "%p", address);
    }

    // Deletes all but the newest dumps, which are the last by name.
    static void Prune()
    {
        for (const char* type : { ".dmp", ".txt" })
        {
            std::vector<std::string> names;
            WIN32_FIND_DATAA found;
            HANDLE find = FindFirstFileA((std::string(s_folder) + "crash_*" + type).c_str(), &found);
            if (find == INVALID_HANDLE_VALUE)
                continue;
            do
                names.push_back(found.cFileName);
            while (FindNextFileA(find, &found));
            FindClose(find);
            std::sort(names.begin(), names.end());
            for (size_t i = 0; i + Keep < names.size(); i++)
                DeleteFileA((s_folder + names[i]).c_str());
        }
    }

    // ---- the test command ----

    static void Crash() { *(volatile int*)0x10 = 1; }
    static DWORD WINAPI CrashThread(LPVOID)
    {
        Crash();
        return 0;
    }
    static void OnTick(uint8_t*)
    {
        if (s_crashMain)
            Crash();
    }
    static void OnPresent(IDirect3DDevice9*)
    {
        if (s_crashRender)
            Crash();
    }

    typedef BOOL(WINAPI* MiniDumpWriteDump_t)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION,
                                              PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);

    static inline FunctionHook<Vegas2::Crashes::CrashFilter_t> s_filter;
    static inline FunctionHook<Vegas2::Crashes::ErrorDevice::HandleError_t> s_handleError;
    static inline const wchar_t* s_message;
    static inline bool s_hooked, s_failed, s_onTick;
    static inline LPTOP_LEVEL_EXCEPTION_FILTER s_previous;
    static inline volatile bool s_crashMain, s_crashRender;

    static inline MiniDumpWriteDump_t s_write;
    static inline HANDLE s_request, s_done;
    static inline volatile LONG s_busy;
    static inline volatile LONG s_dumps;
    static inline char s_folder[MAX_PATH];
    // The crash being written.
    static inline EXCEPTION_POINTERS* s_exception;
    static inline const char* s_from;
    static inline DWORD s_thread;
    static inline char s_summary[1024];
};
