// Win32 referee for the SPEC v1.2 engine and SDK.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0a00
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <userenv.h>
#include <cpuid.h>
#include <x86intrin.h>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <system_error>
#include <thread>

#include "../workspace/warlock.hpp"

namespace fs = std::filesystem;
using namespace warlock;
using Clock = std::chrono::steady_clock;

namespace {

std::runtime_error win_error(const char* operation, DWORD code = GetLastError()) {
    return std::runtime_error(std::string(operation) + " failed (Win32 " + std::to_string(code) + ")");
}

class Handle {
    HANDLE handle_ = nullptr;
public:
    Handle() = default;
    explicit Handle(HANDLE h) : handle_(h) {}
    ~Handle() { reset(); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    HANDLE get() const { return handle_; }
    explicit operator bool() const { return handle_ && handle_ != INVALID_HANDLE_VALUE; }
    void reset(HANDLE h = nullptr) {
        if (*this) CloseHandle(handle_);
        handle_ = h;
    }
};

std::wstring env_var(const wchar_t* name) {
    const DWORD size = GetEnvironmentVariableW(name, nullptr, 0);
    if (!size) return {};
    std::wstring value(size, L'\0');
    const DWORD written = GetEnvironmentVariableW(name, value.data(), size);
    if (!written || written >= size) return {};
    value.resize(written);
    return value;
}

std::vector<wchar_t> limited_environment() {
    std::vector<std::wstring> entries;
    for (const wchar_t* key : {L"SystemRoot", L"SystemDrive", L"WINDIR", L"USERPROFILE",
                              L"LOCALAPPDATA", L"APPDATA", L"TEMP", L"TMP"}) {
        const auto value = env_var(key);
        if (!value.empty()) entries.push_back(std::wstring(key) + L"=" + value);
    }
    const auto windows = env_var(L"SystemRoot");
    entries.push_back(L"PATH=" + windows + L"\\System32;" + windows);
    std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
        return _wcsicmp(a.c_str(), b.c_str()) < 0;
    });
    std::vector<wchar_t> block;
    for (const auto& entry : entries) {
        block.insert(block.end(), entry.begin(), entry.end());
        block.push_back(0);
    }
    block.push_back(0);
    return block;
}

class Container {
    std::wstring name_;
    fs::path dir_;
    bool created_directory_ = false;
public:
    PSID sid = nullptr;
    Container() = default;
    Container(const Container&) = delete;
    Container& operator=(const Container&) = delete;
    ~Container() {
        if (created_directory_) {
            DeleteFileW((dir_ / L"bot.exe").c_str());
            RemoveDirectoryW(dir_.c_str());
        }
        if (sid) {
            DeleteAppContainerProfile(name_.c_str());
            FreeSid(sid);
        }
    }

    fs::path create(const fs::path& exe, int seat) {
        const auto suffix = std::to_wstring(GetCurrentProcessId()) + L"_" +
                            std::to_wstring(GetTickCount64()) + L"_" + std::to_wstring(seat);
        name_ = L"WarlockArena_" + suffix;
        const HRESULT hr = CreateAppContainerProfile(name_.c_str(), name_.c_str(), L"Warlock Arena Bot",
                                                     nullptr, 0, &sid);
        if (FAILED(hr)) throw win_error("CreateAppContainerProfile", static_cast<DWORD>(hr));

        const auto local = env_var(L"LOCALAPPDATA");
        if (local.empty()) throw std::runtime_error("LOCALAPPDATA unavailable for AppContainer");
        const fs::path package = fs::path(local) / L"Packages" / name_;
        protect_storage(package, false);
        const auto data = package / L"AC";
        if (fs::is_directory(data)) protect_storage(data, true);

        dir_ = fs::temp_directory_path() / name_;
        Handle token;
        HANDLE process_token = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &process_token)) throw win_error("OpenProcessToken");
        token.reset(process_token);
        DWORD size = 0;
        GetTokenInformation(token.get(), TokenUser, nullptr, 0, &size);
        std::vector<BYTE> user(size);
        if (!GetTokenInformation(token.get(), TokenUser, user.data(), size, &size))
            throw win_error("GetTokenInformation(TokenUser)");
        const auto owner = sid_string(reinterpret_cast<TOKEN_USER*>(user.data())->User.Sid);
        const auto app = sid_string(sid);
        const auto acl = L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;" + owner + L")(A;OICI;GRGX;;;" + app + L")";
        PSECURITY_DESCRIPTOR desc = nullptr;
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(acl.c_str(), SDDL_REVISION_1, &desc, nullptr))
            throw win_error("ConvertStringSecurityDescriptorToSecurityDescriptor");
        SECURITY_ATTRIBUTES security{sizeof(security), desc, FALSE};
        const BOOL made = CreateDirectoryW(dir_.c_str(), &security);
        const DWORD error = GetLastError();
        LocalFree(desc);
        if (!made) throw win_error("CreateDirectoryW(AppContainer stage)", error);
        created_directory_ = true;
        const auto copy = dir_ / L"bot.exe";
        if (!CopyFileW(exe.c_str(), copy.c_str(), TRUE)) throw win_error("CopyFileW(Bot)");
        if (!SetFileSecurityW(copy.c_str(), DACL_SECURITY_INFORMATION, executable_acl(owner, app).get()))
            throw win_error("SetFileSecurityW(Bot)");
        return copy;
    }

private:
    struct FreeLocal { void operator()(void* ptr) const { if (ptr) LocalFree(ptr); } };
    static std::wstring sid_string(PSID sid) {
        wchar_t* raw = nullptr;
        if (!ConvertSidToStringSidW(sid, &raw)) throw win_error("ConvertSidToStringSid");
        const std::unique_ptr<wchar_t, FreeLocal> text(raw);
        return text.get();
    }
    static std::unique_ptr<void, FreeLocal> executable_acl(const std::wstring& owner, const std::wstring& app) {
        const auto acl = L"D:P(A;;FA;;;SY)(A;;FA;;;" + owner + L")(A;;GRGX;;;" + app + L")";
        PSECURITY_DESCRIPTOR desc = nullptr;
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(acl.c_str(), SDDL_REVISION_1, &desc, nullptr))
            throw win_error("ConvertStringSecurityDescriptorToSecurityDescriptor");
        return std::unique_ptr<void, FreeLocal>(desc);
    }
    void protect_storage(const fs::path& path, bool remove_local_grant) {
        PACL initial = nullptr, changed = nullptr;
        PSECURITY_DESCRIPTOR descriptor = nullptr;
        const DWORD read = GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                                                nullptr, nullptr, &initial, nullptr, &descriptor);
        const std::unique_ptr<void, FreeLocal> original(descriptor);
        if (read != ERROR_SUCCESS) throw win_error("GetNamedSecurityInfoW(AppContainer data)", read);
        EXPLICIT_ACCESSW rule{};
        rule.grfAccessPermissions = FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_EA | FILE_WRITE_ATTRIBUTES |
                                    FILE_DELETE_CHILD | DELETE | WRITE_DAC | WRITE_OWNER;
        rule.grfAccessMode = remove_local_grant ? REVOKE_ACCESS : DENY_ACCESS;
        rule.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
        rule.Trustee.TrusteeForm = TRUSTEE_IS_SID;
        rule.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
        rule.Trustee.ptstrName = static_cast<LPWSTR>(sid);
        const DWORD edited = SetEntriesInAclW(1, &rule, initial, &changed);
        const std::unique_ptr<void, FreeLocal> update(changed);
        if (edited != ERROR_SUCCESS) throw win_error("SetEntriesInAclW(AppContainer data)", edited);
        const DWORD applied = SetNamedSecurityInfoW(const_cast<wchar_t*>(path.c_str()), SE_FILE_OBJECT,
                                                    DACL_SECURITY_INFORMATION, nullptr, nullptr, changed, nullptr);
        if (applied != ERROR_SUCCESS) throw win_error("SetNamedSecurityInfoW(AppContainer data)", applied);
    }
};

class Attributes {
    std::vector<BYTE> storage_;
public:
    LPPROC_THREAD_ATTRIBUTE_LIST list = nullptr;
    explicit Attributes(DWORD count) {
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, count, 0, &size);
        storage_.resize(size);
        list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage_.data());
        if (!InitializeProcThreadAttributeList(list, count, 0, &size))
            throw win_error("InitializeProcThreadAttributeList");
    }
    ~Attributes() { DeleteProcThreadAttributeList(list); }
    void add(DWORD_PTR key, void* value, SIZE_T size) {
        if (!UpdateProcThreadAttribute(list, 0, key, value, size, nullptr, nullptr))
            throw win_error("UpdateProcThreadAttribute");
    }
};

double cycles_per_ms() {
    unsigned a = 0, b = 0, c = 0, d = 0;
    if (__get_cpuid_max(0, nullptr) >= 0x15 && __get_cpuid(0x15, &a, &b, &c, &d) && a && b && c)
        return (double(c) * b / a) / 1000;
    const auto start = Clock::now();
    const auto first = __rdtsc();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    const auto last = __rdtsc();
    return double(last - first) / std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

void pipe(Handle& read, Handle& write, bool inherit_read) {
    HANDLE r, w;
    SECURITY_ATTRIBUTES attr{sizeof(attr), nullptr, TRUE};
    if (!CreatePipe(&r, &w, &attr, 65536)) throw win_error("CreatePipe");
    read.reset(r); write.reset(w);
    if (!SetHandleInformation(inherit_read ? w : r, HANDLE_FLAG_INHERIT, 0))
        throw win_error("SetHandleInformation");
}

class BotProcess {
    struct Line {
        std::string text;
        std::uint64_t cycles;
        Clock::time_point received;
    };
    static constexpr std::size_t max_line_ = 4096;
    Container container_;
    Handle job_, process_, input_, output_;
    std::thread writer_, reader_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<std::string> outgoing_;
    std::deque<Line> incoming_;
    bool closing_ = false, io_failed_ = false;
    unsigned expected_ = 0;
    std::uint64_t last_cycles_ = 0;
    double frequency_;
    Clock::time_point deadline_{};

public:
    int timeouts = 0, bad_lines = 0;
    double max_cpu_ms = 0, total_cpu_ms = 0, first_cpu_ms = 0;
    std::string fault;

    explicit BotProcess(double frequency) : frequency_(frequency) {}
    ~BotProcess() { stop(); }
    bool running() const { return bool(process_) && fault.empty(); }

    void start(fs::path exe, int seat, bool sandbox) {
        exe = fs::absolute(exe);
        if (!fs::is_regular_file(exe)) throw std::runtime_error("Bot exe not found: " + exe.u8string());
        if (sandbox) exe = container_.create(exe, seat);
        job_.reset(CreateJobObjectW(nullptr, nullptr));
        if (!job_) throw win_error("CreateJobObject");
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE |
            JOB_OBJECT_LIMIT_ACTIVE_PROCESS | JOB_OBJECT_LIMIT_PROCESS_MEMORY;
        limits.BasicLimitInformation.ActiveProcessLimit = 1;
        limits.ProcessMemoryLimit = 512ull * 1024 * 1024;
        if (!SetInformationJobObject(job_.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
            throw win_error("SetInformationJobObject(limits)");
        JOBOBJECT_BASIC_UI_RESTRICTIONS ui{};
        ui.UIRestrictionsClass = JOB_OBJECT_UILIMIT_HANDLES | JOB_OBJECT_UILIMIT_READCLIPBOARD |
                                 JOB_OBJECT_UILIMIT_WRITECLIPBOARD | JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS |
                                 JOB_OBJECT_UILIMIT_DESKTOP | JOB_OBJECT_UILIMIT_EXITWINDOWS |
                                 JOB_OBJECT_UILIMIT_GLOBALATOMS | JOB_OBJECT_UILIMIT_DISPLAYSETTINGS;
        if (!SetInformationJobObject(job_.get(), JobObjectBasicUIRestrictions, &ui, sizeof(ui)))
            throw win_error("SetInformationJobObject(UI)");

        Handle child_in, child_out;
        pipe(child_in, input_, true);
        pipe(output_, child_out, false);
        SECURITY_ATTRIBUTES attrs{sizeof(attrs), nullptr, TRUE};
        const Handle child_err(CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                           &attrs, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (!child_err) throw win_error("open NUL");
        HANDLE inherit[] = {child_in.get(), child_out.get(), child_err.get()};
        Attributes extended(sandbox ? 2 : 1);
        extended.add(PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit, sizeof(inherit));
        SECURITY_CAPABILITIES capabilities{};
        capabilities.AppContainerSid = container_.sid;
        if (sandbox) extended.add(PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, &capabilities, sizeof(capabilities));

        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput = child_in.get();
        startup.StartupInfo.hStdOutput = child_out.get();
        startup.StartupInfo.hStdError = child_err.get();
        startup.lpAttributeList = extended.list;
        PROCESS_INFORMATION pi{};
        auto command = L"\"" + exe.wstring() + L"\"";
        auto env = sandbox ? limited_environment() : std::vector<wchar_t>{};
        if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, TRUE,
                            CREATE_SUSPENDED | CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT |
                            (sandbox ? CREATE_UNICODE_ENVIRONMENT : 0),
                            sandbox ? env.data() : nullptr, exe.parent_path().c_str(), &startup.StartupInfo, &pi))
            throw win_error(sandbox ? "CreateProcessW(AppContainer)" : "CreateProcessW");
        process_.reset(pi.hProcess);
        const Handle thread(pi.hThread);
        if (!AssignProcessToJobObject(job_.get(), process_.get())) {
            const DWORD code = GetLastError();
            TerminateProcess(process_.get(), 1);
            throw win_error("AssignProcessToJobObject", code);
        }
        child_in.reset(); child_out.reset();
        reader_ = std::thread([this] { read_loop(); });
        writer_ = std::thread([this] { write_loop(); });
        if (ResumeThread(thread.get()) == DWORD(-1)) throw win_error("ResumeThread");
    }

    void send(std::string text, bool reply, std::chrono::milliseconds wait = std::chrono::milliseconds(600)) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!fault.empty() || closing_) return;
        if (reply) {
            ++expected_;
            deadline_ = Clock::now() + wait;
        }
        text.push_back('\n');
        outgoing_.push_back(std::move(text));
        changed_.notify_all();
    }

    // The BUILD reply is included in step zero; the clock baseline remains at process start.
    bool receive(std::string& text, bool build, bool first) {
        if (!running()) return false;
        std::unique_lock<std::mutex> lock(mutex_);
        changed_.wait_until(lock, deadline_, [&] { return !incoming_.empty() || io_failed_; });
        if (io_failed_ || incoming_.empty() || incoming_.front().received > deadline_) {
            fault = io_failed_ ? "closed pipe or invalid protocol stream" : "wall-clock watchdog";
            lock.unlock();
            stop();
            return false;
        }
        const auto line = std::move(incoming_.front());
        incoming_.pop_front();
        if (line.cycles < last_cycles_) throw std::runtime_error("nonmonotonic player CPU counter");
        const double used = double(line.cycles - last_cycles_) / frequency_;
        if (!build) {
            last_cycles_ = line.cycles;
            total_cpu_ms += used;
            if (first) first_cpu_ms = used;
            else max_cpu_ms = std::max(max_cpu_ms, used);
        }
        if (used > (build || first ? 1000.0 : 10.0)) {
            ++timeouts;
            return false;
        }
        text = line.text;
        return true;
    }

    void stop() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            closing_ = true;
            changed_.notify_all();
        }
        if (job_) TerminateJobObject(job_.get(), 1);
        if (process_) WaitForSingleObject(process_.get(), 1000);
        if (writer_.joinable()) writer_.join();
        if (reader_.joinable()) reader_.join();
        input_.reset(); output_.reset(); process_.reset(); job_.reset();
    }

private:
    void failed() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!closing_) io_failed_ = true;
        changed_.notify_all();
    }
    void read_loop() {
        std::string partial;
        char buf[4096];
        DWORD len = 0;
        while (ReadFile(output_.get(), buf, sizeof(buf), &len, nullptr) && len > 0) {
            for (DWORD i = 0; i < len; ++i) {
                if (buf[i] == '\n') {
                    ULONG64 used = 0;
                    if (!QueryProcessCycleTime(process_.get(), &used)) { failed(); return; }
                    const auto now = Clock::now();
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (!expected_ || closing_) { io_failed_ = true; changed_.notify_all(); return; }
                    --expected_;
                    incoming_.push_back({std::move(partial), used, now});
                    partial.clear();
                    changed_.notify_all();
                } else if (partial.size() < max_line_) partial.push_back(buf[i]);
                else { failed(); return; }
            }
        }
        failed();
    }
    void write_loop() {
        for (;;) {
            std::unique_lock<std::mutex> lock(mutex_);
            changed_.wait(lock, [&] { return closing_ || !outgoing_.empty(); });
            if (closing_) return;
            auto line = std::move(outgoing_.front());
            outgoing_.pop_front();
            lock.unlock();
            DWORD written = 0;
            if (!WriteFile(input_.get(), line.data(), DWORD(line.size()), &written, nullptr) ||
                written != line.size()) { failed(); return; }
        }
    }
};

Build parse_build(const std::string& line, int& invalid) {
    std::istringstream in(line);
    std::string tag, extra;
    int count = -1;
    if (!(in >> tag >> count) || tag != "BUILD" || count < 0 || count > 3) {
        ++invalid; return {};
    }
    Build build(count);
    for (auto& s : build) in >> s;
    if (!in || in >> extra || !valid_build(build)) { ++invalid; return {}; }
    return build;
}

Action parse_action(const std::string& line, int tick, int& invalid) {
    std::istringstream in(line);
    wire::configure(in);
    std::string tag, extra;
    int answered = -1, message = -1;
    Action a;
    if (!(in >> tag >> answered >> a.move.x >> a.move.y >> a.skill >> a.target.x >> a.target.y >> message) ||
        tag != "ACT" || answered != tick || !finite(a.move) || !finite(a.target) || message < 0 || message > 65535 ||
        a.skill < -1 || a.skill >= SKILL_COUNT || in >> extra) {
        ++invalid; return {};
    }
    a.msg = static_cast<std::uint16_t>(message);
    return a;
}
std::string json(const std::string& value) {
    std::string out = "\"";
    static constexpr char hex[] = "0123456789abcdef";
    for (unsigned char c : value) {
        if (c == '"' || c == '\\') { out += '\\'; out += char(c); }
        else if (c < 32) { out += "\\u00"; out += hex[c >> 4]; out += hex[c & 15]; }
        else out += char(c);
    }
    return out + '"';
}
std::ostream& vec(std::ostream& out, Vec p) { return out << '[' << p.x << ',' << p.y << ']'; }

template<class T, class F>
void json_list(std::ostream& out, const std::vector<T>& list, F write) {
    out << '[';
    bool first = true;
    for (const auto& item : list) {
        if (!first) out << ',';
        first = false;
        write(out, item);
    }
    out << ']';
}
void ints(std::ostream& out, const std::vector<int>& list) {
    json_list(out, list, [](auto& os, int n) { os << n; });
}
void builds_json(std::ostream& out, const GameInfo& gi) { json_list(out, gi.builds, ints); }

void replay_header(std::ostream& out, const GameInfo& gi, std::uint64_t seed,
                   const std::vector<std::string>& labels) {
    out << "{\"type\":\"HEADER\",\"format\":\"WARLOCK-REPLAY 1\",\"spec\":\"1.2\",\"hz\":20,\"delay\":4"
        << ",\"mode\":" << gi.mode << ",\"seed\":" << seed << ",\"initial_radius\":" << gi.initial_ring
        << ",\"map\":" << json(gi.map.name) << ",\"bound\":" << gi.map.bound
        << ",\"ice_from\":" << gi.map.ice_from << ",\"bridge\":[" << gi.map.bridge_length << ','
        << gi.map.bridge_width << ',' << gi.map.bridge_until << "],\"walls\":";
    const auto circles = [](auto& o, const Circle& c) {
        o << "{\"pos\":"; vec(o, c.pos) << ",\"radius\":" << c.radius << '}';
    };
    json_list(out, gi.map.walls, circles);
    out << ",\"islands\":"; json_list(out, gi.map.islands, circles);
    out << ",\"ices\":"; json_list(out, gi.map.ices, circles);
    out << ",\"spawns\":"; json_list(out, gi.spawns, [](auto& o, Vec p) { vec(o, p); });
    out << ",\"seats\":"; json_list(out, labels, [](auto& o, const std::string& s) { o << json(s); });
    out << ",\"teams\":"; ints(out, gi.teams);
    out << ",\"builds\":"; builds_json(out, gi);
    out << "}\n";
}
void replay_frame(std::ostream& out, const Observation& frame, const Map& map, int shrink_rate) {
    out << "{\"type\":\"FRAME\",\"tick\":" << frame.tick << ",\"radius\":" << frame.radius
        << ",\"shrink_rate\":" << shrink_rate << ",\"bridge_active\":" << frame.bridge_active << ",\"players\":";
    json_list(out, frame.players, [&](auto& o, const PlayerView& p) {
        o << "{\"seat\":" << p.seat << ",\"team\":" << p.team << ",\"alive\":" << p.alive
          << ",\"hp\":" << p.hp << ",\"pos\":";
        vec(o, p.pos) << ",\"velocity\":"; vec(o, p.velocity) << ",\"knockback\":";
        vec(o, p.knockback) << ",\"cast\":" << p.cast << ",\"cast_end\":" << p.cast_end << ",\"aim\":";
        vec(o, p.aim) << ",\"target\":"; vec(o, p.target) << ",\"gcd_end\":" << p.gcd_end
          << ",\"shield_end\":" << p.shield_end << ",\"slow_end\":" << p.slow_end
          << ",\"armor_end\":" << p.armor_end << ",\"rush_end\":" << p.rush_end
          << ",\"lava\":" << !map.safe(p.pos, frame.radius, frame.tick) << '}';
    });
    out << ",\"projectiles\":";
    json_list(out, frame.projectiles, [](auto& o, const ProjectileView& p) {
        o << "{\"id\":" << p.id << ",\"owner\":" << p.owner << ",\"skill\":" << p.skill
          << ",\"pos\":";
        vec(o, p.pos) << ",\"velocity\":"; vec(o, p.velocity) << ",\"radius\":" << p.radius
          << ",\"power\":" << p.power << ",\"reflected\":" << p.reflected << '}';
    });
    out << ",\"mines\":";
    json_list(out, frame.mines, [](auto& o, const MineView& m) {
        o << "{\"id\":" << m.id << ",\"owner\":" << m.owner << ",\"pos\":";
        vec(o, m.pos) << ",\"arm_tick\":" << m.arm_tick << ",\"expire_tick\":" << m.expire_tick
                     << ",\"detonate_at\":" << m.detonate_at << '}';
    });
    out << ",\"fields\":";
    json_list(out, frame.fields, [](auto& o, const FieldView& f) {
        o << "{\"id\":" << f.id << ",\"owner\":" << f.owner << ",\"pos\":";
        vec(o, f.pos) << ",\"radius\":" << f.radius << ",\"end_tick\":" << f.end_tick << ",\"end_at\":" << f.end_at << '}';
    });
    out << ",\"warnings\":";
    json_list(out, frame.warnings, [](auto& o, const WarningView& w) {
        o << "{\"id\":" << w.id << ",\"owner\":" << w.owner << ",\"skill\":" << w.skill << ",\"pos\":";
        vec(o, w.pos) << ",\"direction\":"; vec(o, w.direction) << ",\"radius\":" << w.radius
          << ",\"range\":" << w.range << ",\"fire_tick\":" << w.fire_tick << '}';
    });
    out << ",\"runes\":";
    json_list(out, frame.runes, [](auto& o, const RuneView& r) {
        o << "{\"id\":" << r.id << ",\"kind\":" << r.kind << ",\"pos\":";
        vec(o, r.pos) << ",\"radius\":" << r.radius << '}';
    });
    out << "}\n";
}
void replay_event(std::ostream& out, const Event& event) {
    out << "{\"type\":" << json(event.type) << ",\"tick\":" << event.tick << ",\"phase\":" << event.phase
        << ",\"actor\":" << event.actor << ",\"target\":" << event.target << ",\"skill\":" << event.skill
        << ",\"id\":" << event.id << ",\"other\":" << event.other << ",\"pos\":";
    vec(out, event.pos) << ",\"direction\":"; vec(out, event.direction)
        << ",\"value\":" << event.value << ",\"detail\":" << json(event.detail) << "}\n";
}

struct Options {
    fs::path map, replay = L"replay.txt", stats = L"stats.json";
    int mode = -1;
    std::uint64_t seed = 1;
    bool sandbox = true;
    std::vector<fs::path> bots;
};

void usage() {
    std::cout << "arena --mode 0|1 --map MAP --seed SEED --replay FILE.txt --stats FILE.json\n"
                 "      [--sandbox appcontainer|none] -- BOT1.exe BOT2.exe [BOT3.exe ...]\n"
                 "Defaults: caldera, seed 1, replay.txt, stats.json, appcontainer.\n";
}
Options options(int argc, wchar_t** argv) {
    Options o;
    o.map = fs::absolute(argv[0]).parent_path() / L"maps" / L"caldera.txt";
    for (int i = 1; i < argc; ++i) {
        const std::wstring key = argv[i];
        if (key == L"--") {
            while (++i < argc) o.bots.emplace_back(argv[i]);
            break;
        }
        if (i + 1 == argc) throw std::runtime_error("missing option value");
        const std::wstring val = argv[++i];
        if (key == L"--mode") {
            if (val != L"0" && val != L"1") throw std::runtime_error("only mode 0 and 1 are playable");
            o.mode = val == L"0" ? 0 : 1;
        } else if (key == L"--seed") {
            if (val.empty() || val.find_first_not_of(L"0123456789") != std::wstring::npos)
                throw std::runtime_error("seed must be an unsigned 64-bit integer");
            o.seed = std::stoull(val);
        } else if (key == L"--map") o.map = val;
        else if (key == L"--replay") o.replay = val;
        else if (key == L"--stats") o.stats = val;
        else if (key == L"--sandbox") {
            if (val != L"appcontainer" && val != L"none") throw std::runtime_error("invalid sandbox");
            o.sandbox = val == L"appcontainer";
        } else throw std::runtime_error("unknown option");
    }
    if (o.mode == -1) o.mode = o.bots.size() == 2 ? 0 : 1;
    if (o.bots.size() < 2 || o.bots.size() > MAX_PLAYERS || (o.mode == 0 && o.bots.size() != 2))
        throw std::runtime_error("mode 0 needs 2 Bots, mode 1 needs 2 to 8 Bots");
    const auto replay = fs::weakly_canonical(o.replay), stats = fs::weakly_canonical(o.stats);
    if (replay == stats || replay == fs::weakly_canonical(o.map) || stats == fs::weakly_canonical(o.map))
        throw std::runtime_error("map, replay, and stats paths must differ");
    for (const auto& bot : o.bots) {
        const auto exe = fs::weakly_canonical(bot);
        if (exe == replay || exe == stats) throw std::runtime_error("output path overlaps Bot executable");
    }
    return o;
}

class MatchOutput {
    fs::path path_, temporary_;
public:
    std::ofstream out;
    explicit MatchOutput(const fs::path& path) : path_(path), temporary_(path) {
        if (path.has_parent_path()) fs::create_directories(path.parent_path());
        temporary_ += L".tmp." + std::to_wstring(GetCurrentProcessId());
        out.open(temporary_, std::ios::binary);
        if (!out) throw std::runtime_error("cannot open output: " + temporary_.u8string());
        out.exceptions(std::ios::badbit | std::ios::failbit);
        out.imbue(std::locale::classic());
        out << std::setprecision(12) << std::boolalpha;
    }
    ~MatchOutput() {
        out.exceptions(std::ios::goodbit);
        if (out.is_open()) out.close();
        if (!temporary_.empty()) DeleteFileW(temporary_.c_str());
    }
    void publish() {
        out.close();
        if (!MoveFileExW(temporary_.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw win_error("MoveFileExW(match output)");
        temporary_.clear();
    }
};

int run(const Options& o) {
    std::ifstream map_stream(o.map);
    if (!map_stream) throw std::runtime_error("cannot read map: " + o.map.u8string());
    map_stream.imbue(std::locale::classic());
    const int count = int(o.bots.size());
    Arena arena(read_map(map_stream), o.mode, count, o.seed);
    std::vector<std::unique_ptr<BotProcess>> bots;
    std::vector<std::string> labels;
    const double frequency = cycles_per_ms();
    if (!std::isfinite(frequency) || frequency <= 0) throw std::runtime_error("could not calibrate CPU timer");
    for (int i = 0; i < count; ++i) {
        labels.push_back(o.bots[i].stem().u8string());
        auto bot = std::make_unique<BotProcess>(frequency);
        bot->start(o.bots[i], i, o.sandbox);
        bots.push_back(std::move(bot));
    }

    for (int i = 0; i < count; ++i) {
        auto gi = arena.info();
        gi.seat = i;
        bots[i]->send(wire::init_line(gi), true, std::chrono::seconds(4));
    }
    std::vector<Build> builds(count);
    std::string line;
    for (int i = 0; i < count; ++i)
        if (bots[i]->receive(line, true, true)) builds[i] = parse_build(line, bots[i]->bad_lines);
    arena.set_builds(builds);
    const std::string all_builds = wire::builds_line(arena.info());
    for (auto& bot : bots) if (bot->running()) bot->send(all_builds, false);

    MatchOutput replay_file(o.replay);
    auto& replay = replay_file.out;
    replay_header(replay, arena.info(), o.seed, labels);
    std::map<std::string, unsigned> event_counts;
    std::vector<std::size_t> projectile_counts;
    while (!arena.finished()) {
        arena.begin_tick();
        const auto frame = arena.frame();
        projectile_counts.push_back(frame.projectiles.size());
        replay_frame(replay, frame, arena.info().map, arena.shrink_rate());
        for (int i = 0; i < count; ++i) if (frame.players[i].alive && bots[i]->running())
            bots[i]->send(wire::obs_line(arena.observe(i)), true,
                          arena.tick() == 0 ? std::chrono::milliseconds(4000) : std::chrono::milliseconds(600));
        std::vector<Action> actions(count);
        for (int i = 0; i < count; ++i) if (frame.players[i].alive && bots[i]->running())
            if (bots[i]->receive(line, false, arena.tick() == 0))
                actions[i] = parse_action(line, arena.tick(), bots[i]->bad_lines);
        arena.step(actions);
        for (const auto& event : arena.events()) {
            ++event_counts[event.type];
            if (std::string(event.type) != "END") replay_event(replay, event);
        }
        if (arena.finished()) {
            replay_frame(replay, arena.frame(), arena.info().map, arena.shrink_rate());
            for (const auto& event : arena.events()) if (std::string(event.type) == "END") replay_event(replay, event);
        } else for (int i = 0; i < count; ++i) {
            if (frame.players[i].alive && arena.results()[i].death_tick >= 0) bots[i]->stop();
        }
    }
    for (auto& bot : bots) bot->stop();

    MatchOutput stats_file(o.stats);
    auto& stats = stats_file.out;
    const auto final = arena.frame();
    stats << "{\"spec\":\"1.2\",\"mode\":" << o.mode << ",\"seed\":" << o.seed
          << ",\"map\":" << json(arena.info().map.name) << ",\"sandbox\":" << o.sandbox
          << ",\"ticks\":" << arena.tick() << ",\"initial_radius\":" << arena.info().initial_ring
          << ",\"builds\":";
    builds_json(stats, arena.info());
    stats << ",\"event_counts\":{";
    bool first = true;
    for (const auto& [event, n] : event_counts) {
        if (!first) stats << ',';
        first = false;
        stats << json(event) << ':' << n;
    }
    std::sort(projectile_counts.begin(), projectile_counts.end());
    const auto p95 = projectile_counts[(95 * projectile_counts.size() + 99) / 100 - 1];
    stats << "},\"projectiles\":{\"peak\":" << projectile_counts.back()
          << ",\"p95\":" << p95 << "},\"players\":[";
    for (int i = 0; i < count; ++i) {
        if (i) stats << ',';
        const auto& r = arena.results()[i];
        const auto& bot = *bots[i];
        stats << "{\"seat\":" << i << ",\"name\":" << json(labels[i]) << ",\"team\":" << final.players[i].team
              << ",\"rank\":" << r.rank << ",\"hp\":" << final.players[i].hp << ",\"spell_kills\":" << r.spell_kills
              << ",\"lava_kills\":" << r.lava_kills << ",\"death_tick\":" << r.death_tick
              << ",\"death_phase\":" << r.death_phase << ",\"healed\":" << r.healed << ",\"damage\":" << r.dealt
              << ",\"lava_damage\":" << r.lava_damage << ",\"timeouts\":" << bot.timeouts << ",\"bad_lines\":"
              << bot.bad_lines << ",\"first_cpu_ms\":" << bot.first_cpu_ms << ",\"max_step_cpu_ms\":" << bot.max_cpu_ms
              << ",\"total_cpu_ms\":" << bot.total_cpu_ms << ",\"fault\":" << json(bot.fault) << '}';
        std::cout << "seat " << i << "  rank " << r.rank << "  HP " << final.players[i].hp
                  << "  spell/lava kills " << r.spell_kills << '/' << r.lava_kills << '\n';
    }
    stats << "]}\n";
    replay_file.publish();
    stats_file.publish();
    std::cout << arena.info().map.name << "  " << arena.tick() << " ticks\n";
    return 0;
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        if (argc == 1 || (argc == 2 && std::wstring(argv[1]) == L"--help")) { usage(); return 0; }
        return run(options(argc, argv));
    } catch (const std::exception& error) {
        std::cerr << "arena: " << error.what() << '\n';
        return 1;
    }
}