// Debug builds: a named pipe that takes commands from a local client (tools/hr.py) and runs them
// on the game thread, so an agent can drive and check the game without anyone at the keyboard.
//
// The client writes one command per line, "name arg arg ...", and gets back one line per
// command: a JSON object, {"ok":true, ...} or {"ok":false,"error":"..."}. Arguments are split
// on spaces; Request::rest is the raw text after the name, for commands that take free text.
//
// Commands are queued by the pipe thread and run by Pump(), which the game thread calls once per
// frame. A command can also finish later, e.g. on the render thread, by keeping its Request and
// replying then. Post() queues other work for the game thread the same way.
//
// Nothing here knows about the game: features register their commands with Register().
#pragma once
#include "Log.h"
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace CommandPipe
{
inline constexpr const char* PipeName = "\\\\.\\pipe\\HouseRules";
inline constexpr DWORD ReplyTimeoutMs = 60000;

inline std::string JsonString(const std::string& s)
{
    std::string out = "\"";
    for (unsigned char c : s)
    {
        if (c == '"' || c == '\\')
        {
            out += '\\';
            out += (char)c;
        }
        else if (c == '\n')
            out += "\\n";
        else if (c == '\r')
            out += "\\r";
        else if (c == '\t')
            out += "\\t";
        else if (c < 0x20)
        {
            char buf[8];
            sprintf_s(buf, "\\u%04x", c);
            out += buf;
        }
        else
            out += (char)c;
    }
    return out + "\"";
}

// The members of a JSON object, built up one key at a time.
class Json
{
public:
    Json& Str(const char* key, const std::string& v) { return Raw(key, JsonString(v)); }
    Json& Bool(const char* key, bool v) { return Raw(key, v ? "true" : "false"); }
    Json& Int(const char* key, long long v) { return Raw(key, std::to_string(v)); }

    Json& Num(const char* key, double v)
    {
        char buf[32];
        sprintf_s(buf, "%.6g", v);
        return Raw(key, buf);
    }

    // An array of numbers, e.g. a position.
    Json& Nums(const char* key, const double* v, int n)
    {
        std::string a = "[";
        for (int i = 0; i < n; i++)
        {
            char buf[32];
            sprintf_s(buf, "%s%.6g", i ? "," : "", v[i]);
            a += buf;
        }
        return Raw(key, a + "]");
    }

    // An array of strings.
    Json& Strs(const char* key, const std::vector<std::string>& v)
    {
        std::string a = "[";
        for (size_t i = 0; i < v.size(); i++)
            a += (i ? "," : "") + JsonString(v[i]);
        return Raw(key, a + "]");
    }

    // A value that is already JSON, e.g. a nested object: Raw("state", "{" + j.Members() + "}").
    Json& Raw(const char* key, const std::string& json)
    {
        if (!m_members.empty())
            m_members += ',';
        m_members += JsonString(key) + ":" + json;
        return *this;
    }

    const std::string& Members() const { return m_members; }
    std::string Object() const { return "{" + m_members + "}"; }

private:
    std::string m_members;
};

class Request
{
public:
    std::string name;
    std::vector<std::string> args;
    std::string rest;

    Request() : m_done(CreateEventA(nullptr, TRUE, FALSE, nullptr)) {}
    ~Request() { CloseHandle(m_done); }
    Request(const Request&) = delete;
    Request& operator=(const Request&) = delete;

    void Reply(const Json& j = Json())
    {
        Finish("{\"ok\":true" + (j.Members().empty() ? "" : "," + j.Members()) + "}");
    }

    void Fail(const char* fmt, ...)
    {
        char msg[1024];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf_s(msg, _TRUNCATE, fmt, ap);
        va_end(ap);
        Finish("{\"ok\":false,\"error\":" + JsonString(msg) + "}");
    }

    bool Replied()
    {
        std::lock_guard<std::mutex> lock(m_lock);
        return m_replied;
    }

    // The pipe thread: waits for the reply, or gives up after timeoutMs.
    std::string Wait(DWORD timeoutMs)
    {
        if (WaitForSingleObject(m_done, timeoutMs) != WAIT_OBJECT_0)
            Fail("%s: no reply after %u s (is the game loading or paused?)", name.c_str(), timeoutMs / 1000);
        std::lock_guard<std::mutex> lock(m_lock);
        return m_reply;
    }

private:
    void Finish(std::string reply)
    {
        std::lock_guard<std::mutex> lock(m_lock);
        if (m_replied)
            return;
        m_reply = std::move(reply);
        m_replied = true;
        SetEvent(m_done);
    }

    std::mutex  m_lock;
    std::string m_reply;
    bool        m_replied = false;
    HANDLE      m_done;
};

using RequestPtr = std::shared_ptr<Request>;
using Handler = std::function<void(const RequestPtr&)>;

namespace Detail
{
struct Command
{
    std::string usage;
    Handler handler;
};

inline std::mutex g_lock;  // guards everything below
inline std::map<std::string, Command> g_commands;
inline std::deque<RequestPtr> g_requests;
inline std::deque<std::function<void()>> g_tasks;

inline HANDLE g_thread;
inline volatile bool g_stop;

// A crash inside a command (e.g. game code called on a stale object) fails the command instead
// of the game. No objects with destructors here, so SEH is allowed.
inline bool Invoke(const Handler* handler, const RequestPtr* request)
{
    __try
    {
        (*handler)(*request);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

inline bool InvokeTask(const std::function<void()>* task)
{
    __try
    {
        (*task)();
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

inline RequestPtr Parse(const std::string& line)
{
    auto r = std::make_shared<Request>();
    size_t i = 0;
    while (i < line.size())
    {
        while (i < line.size() && line[i] == ' ')
            i++;
        size_t start = i;
        while (i < line.size() && line[i] != ' ')
            i++;
        if (i == start)
            break;
        if (r->name.empty())
        {
            r->name = line.substr(start, i - start);
            size_t rest = line.find_first_not_of(' ', i);
            r->rest = rest == std::string::npos ? "" : line.substr(rest);
        }
        else
            r->args.push_back(line.substr(start, i - start));
    }
    return r;
}

inline bool WriteLine(HANDLE pipe, const std::string& s)
{
    std::string line = s + "\n";
    DWORD written;
    return WriteFile(pipe, line.data(), (DWORD)line.size(), &written, nullptr) && written == line.size();
}

// One connected client: read lines, queue each command and write its reply, until it hangs up.
inline void Session(HANDLE pipe)
{
    std::string buffer;
    char chunk[4096];
    DWORD n;
    while (!g_stop && ReadFile(pipe, chunk, sizeof(chunk), &n, nullptr) && n)
    {
        buffer.append(chunk, n);
        size_t eol;
        while ((eol = buffer.find('\n')) != std::string::npos)
        {
            std::string line = buffer.substr(0, eol);
            buffer.erase(0, eol + 1);
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            RequestPtr r = Parse(line);
            if (r->name.empty())
                continue;
            {
                std::lock_guard<std::mutex> lock(g_lock);
                g_requests.push_back(r);
            }
            if (!WriteLine(pipe, r->Wait(ReplyTimeoutMs)))
                return;
        }
    }
}

inline DWORD WINAPI Serve(LPVOID)
{
    while (!g_stop)
    {
        HANDLE pipe = CreateNamedPipeA(PipeName, PIPE_ACCESS_DUPLEX,
                                       PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                                       1, 1 << 16, 1 << 16, 0, nullptr);
        if (pipe == INVALID_HANDLE_VALUE)
        {
            Warn("command pipe: CreateNamedPipe failed (%lu)", GetLastError());
            Sleep(1000);
            continue;
        }
        if (ConnectNamedPipe(pipe, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED)
            Session(pipe);
        DisconnectNamedPipe(pipe);
        CloseHandle(pipe);
    }
    return 0;
}
}  // namespace Detail

// Adds a command. usage is shown by "help", e.g. "teleport X Y Z [PITCH YAW]".
inline void Register(const char* name, const char* usage, Handler handler)
{
    std::lock_guard<std::mutex> lock(Detail::g_lock);
    Detail::g_commands[name] = { usage, std::move(handler) };
}

// Every command's usage line, in name order.
inline std::vector<std::string> Usage()
{
    std::lock_guard<std::mutex> lock(Detail::g_lock);
    std::vector<std::string> out;
    for (auto& c : Detail::g_commands)
        out.push_back(c.second.usage);
    return out;
}

// Runs task on the game thread at the next Pump().
inline void Post(std::function<void()> task)
{
    std::lock_guard<std::mutex> lock(Detail::g_lock);
    Detail::g_tasks.push_back(std::move(task));
}

// Game thread, once per frame: runs posted tasks and queued commands.
inline void Pump()
{
    using namespace Detail;
    for (;;)
    {
        std::function<void()> task;
        RequestPtr request;
        Handler handler;
        {
            std::lock_guard<std::mutex> lock(g_lock);
            if (!g_tasks.empty())
            {
                task = std::move(g_tasks.front());
                g_tasks.pop_front();
            }
            else if (!g_requests.empty())
            {
                request = g_requests.front();
                g_requests.pop_front();
                auto it = g_commands.find(request->name);
                if (it != g_commands.end())
                    handler = it->second.handler;
            }
            else
                return;
        }
        if (task)
        {
            if (!InvokeTask(&task))
                Warn("command pipe: a game-thread task crashed and was skipped");
        }
        else if (!handler)
            request->Fail("unknown command \"%s\", try \"help\"", request->name.c_str());
        else if (!Invoke(&handler, &request))
            request->Fail("%s crashed in game code and was abandoned", request->name.c_str());
    }
}

inline bool Start()
{
    Detail::g_stop = false;
    Detail::g_thread = CreateThread(nullptr, 0, Detail::Serve, nullptr, 0, nullptr);
    if (!Detail::g_thread)
    {
        Warn("command pipe: failed to start its thread (%lu)", GetLastError());
        return false;
    }
    Log("command pipe: listening on %s", PipeName);
    return true;
}

// Stops listening; commands still queued fail.
inline void Stop()
{
    using namespace Detail;
    if (!g_thread)
        return;
    g_stop = true;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        for (auto& r : g_requests)
            r->Fail("the command listener was stopped");
        g_requests.clear();
        g_tasks.clear();
    }
    CancelSynchronousIo(g_thread);  // wakes ConnectNamedPipe / ReadFile
    HANDLE wake = CreateFileA(PipeName, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (wake != INVALID_HANDLE_VALUE)
        CloseHandle(wake);
    if (WaitForSingleObject(g_thread, 2000) != WAIT_OBJECT_0)
        Warn("command pipe: listener thread did not stop");
    CloseHandle(g_thread);
    g_thread = nullptr;
}
}  // namespace CommandPipe
