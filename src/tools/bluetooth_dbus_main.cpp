#include <dlfcn.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

struct sd_bus;
struct sd_bus_message;
struct sd_bus_slot;

struct sd_bus_error {
    const char *name;
    const char *message;
    int need_free;
};

using sd_bus_open_system_fn = int (*)(sd_bus **);
using sd_bus_unref_fn       = sd_bus *(*)(sd_bus *);
using sd_bus_call_method_fn = int (*)(sd_bus *, const char *, const char *, const char *, const char *, sd_bus_error *,
                                      sd_bus_message **, const char *, ...);
using sd_bus_message_at_end_fn          = int (*)(sd_bus_message *, int);
using sd_bus_message_enter_container_fn = int (*)(sd_bus_message *, char, const char *);
using sd_bus_message_exit_container_fn  = int (*)(sd_bus_message *);
using sd_bus_message_peek_type_fn       = int (*)(sd_bus_message *, char *, const char **);
using sd_bus_message_read_fn            = int (*)(sd_bus_message *, const char *, ...);
using sd_bus_message_read_basic_fn      = int (*)(sd_bus_message *, char, void *);
using sd_bus_message_skip_fn            = int (*)(sd_bus_message *, const char *);
using sd_bus_message_unref_fn           = sd_bus_message *(*)(sd_bus_message *);
using sd_bus_error_free_fn              = sd_bus_error *(*)(sd_bus_error *);
using MessageHandler = int (*)(sd_bus_message *, void *, sd_bus_error *);

struct SdBusApi {
    void *handle = nullptr;
    sd_bus_open_system_fn open_system = nullptr;
    sd_bus_unref_fn unref = nullptr;
    sd_bus_call_method_fn call_method = nullptr;
    sd_bus_message_at_end_fn at_end = nullptr;
    sd_bus_message_enter_container_fn enter_container = nullptr;
    sd_bus_message_exit_container_fn exit_container = nullptr;
    sd_bus_message_peek_type_fn peek_type = nullptr;
    sd_bus_message_read_fn read = nullptr;
    sd_bus_message_read_basic_fn read_basic = nullptr;
    sd_bus_message_skip_fn skip = nullptr;
    sd_bus_message_unref_fn message_unref = nullptr;
    sd_bus_error_free_fn error_free = nullptr;
    int (*add_object)(sd_bus *, sd_bus_slot **, const char *, MessageHandler, void *) = nullptr;
    int (*call_async)(sd_bus *, sd_bus_slot **, const char *, const char *, const char *, const char *,
                      MessageHandler, void *, const char *, ...) = nullptr;
    int (*process)(sd_bus *, sd_bus_message **) = nullptr;
    int (*wait)(sd_bus *, std::uint64_t) = nullptr;
    int (*set_timeout)(sd_bus *, std::uint64_t) = nullptr;
    int (*is_call)(sd_bus_message *, const char *, const char *) = nullptr;
    const sd_bus_error *(*get_error)(sd_bus_message *) = nullptr;
    int (*reply)(sd_bus_message *, const char *, ...) = nullptr;
    int (*reject)(sd_bus_message *, const char *, const char *, ...) = nullptr;

    ~SdBusApi()
    {
        if (handle) dlclose(handle);
    }

    template <typename Function>
    bool load(Function &function, const char *name)
    {
        function = reinterpret_cast<Function>(dlsym(handle, name));
        return function != nullptr;
    }

    bool open()
    {
        handle = dlopen("libsystemd.so.0", RTLD_NOW | RTLD_LOCAL);
        if (!handle) return false;
        return load(open_system, "sd_bus_open_system") && load(unref, "sd_bus_unref") &&
               load(call_method, "sd_bus_call_method") && load(at_end, "sd_bus_message_at_end") &&
               load(enter_container, "sd_bus_message_enter_container") &&
               load(exit_container, "sd_bus_message_exit_container") && load(peek_type, "sd_bus_message_peek_type") &&
               load(read, "sd_bus_message_read") && load(read_basic, "sd_bus_message_read_basic") &&
               load(skip, "sd_bus_message_skip") && load(message_unref, "sd_bus_message_unref") &&
               load(error_free, "sd_bus_error_free");
    }

    bool load_async()
    {
        return load(call_async, "sd_bus_call_method_async") && load(process, "sd_bus_process") &&
               load(set_timeout, "sd_bus_set_method_call_timeout") && load(get_error, "sd_bus_message_get_error");
    }

    bool load_agent()
    {
        return load_async() && load(add_object, "sd_bus_add_object") && load(wait, "sd_bus_wait") &&
               load(is_call, "sd_bus_message_is_method_call") && load(reply, "sd_bus_reply_method_return") &&
               load(reject, "sd_bus_reply_method_errorf");
    }
};

struct Device {
    std::string path;
    std::string address;
    std::string name;
    std::string alias;
    bool paired = false;
    bool connected = false;
    bool hid = false;
    bool services_resolved = false;

    bool ready() const { return connected && (!hid || services_resolved); }
};

bool valid_address(const std::string &address)
{
    if (address.size() != 17U) return false;
    for (std::size_t index = 0; index < address.size(); ++index) {
        if ((index + 1U) % 3U == 0U) {
            if (address[index] != ':') return false;
        } else if (!std::isxdigit(static_cast<unsigned char>(address[index]))) {
            return false;
        }
    }
    return true;
}

bool same_address(const std::string &left, const std::string &right)
{
    if (left.size() != right.size()) return false;
    for (std::size_t index = 0; index < left.size(); ++index) {
        if (std::tolower(static_cast<unsigned char>(left[index])) !=
            std::tolower(static_cast<unsigned char>(right[index])))
            return false;
    }
    return true;
}

bool usable_name(const std::string &name, const std::string &address)
{
    auto looks_like_address = [](const std::string &value) {
        if (value.size() == 12U) {
            return std::all_of(value.begin(), value.end(), [](char character) {
                return std::isxdigit(static_cast<unsigned char>(character)) != 0;
            });
        }
        if (value.size() != 17U) return false;
        for (std::size_t index = 0; index < value.size(); ++index) {
            if ((index + 1U) % 3U == 0U) {
                if (value[index] != ':' && value[index] != '-') return false;
            } else if (!std::isxdigit(static_cast<unsigned char>(value[index]))) {
                return false;
            }
        }
        return true;
    };
    if (name.empty() || same_address(name, address) || looks_like_address(name)) return false;
    std::string normalized;
    normalized.reserve(name.size());
    for (const char character : name)
        normalized.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
    return normalized != "unknown" && normalized != "unknown device" && normalized != "(unknown)" &&
           normalized != "n/a" && normalized != "--";
}

bool at_end(const SdBusApi &api, sd_bus_message *message)
{
    const int result = api.at_end(message, 0);
    return result > 0;
}

bool read_string(const SdBusApi &api, sd_bus_message *message, const char *type, const char **value)
{
    return api.read(message, type, value) >= 0;
}

bool skip_variant_value(const SdBusApi &api, sd_bus_message *message)
{
    char type = 0;
    const char *contents = nullptr;
    if (api.peek_type(message, &type, &contents) <= 0) return false;
    if (type == 's') {
        const char *ignored = nullptr;
        return api.read_basic(message, 's', &ignored) >= 0;
    }
    return api.skip(message, nullptr) >= 0;
}

bool read_properties(const SdBusApi &api, sd_bus_message *message, Device &device)
{
    if (api.enter_container(message, 'a', "{sv}") <= 0) return false;
    while (!at_end(api, message)) {
        if (api.enter_container(message, 'e', "sv") <= 0) return false;
        const char *property = nullptr;
        if (!read_string(api, message, "s", &property)) return false;
        char variant_type = 0;
        const char *variant_contents = nullptr;
        if (api.peek_type(message, &variant_type, &variant_contents) <= 0 || variant_type != 'v' ||
            !variant_contents || api.enter_container(message, 'v', variant_contents) <= 0) {
            return false;
        }

        char type = 0;
        const char *contents = nullptr;
        if (api.peek_type(message, &type, &contents) <= 0) {
            return false;
        }
        const char *value = nullptr;
        if ((std::strcmp(property, "Address") == 0 || std::strcmp(property, "Name") == 0 ||
             std::strcmp(property, "Alias") == 0) && type == 's') {
            if (!read_string(api, message, "s", &value)) {
                return false;
            }
            if (std::strcmp(property, "Address") == 0)
                device.address = value ? value : "";
            else if (std::strcmp(property, "Alias") == 0 && value && value[0])
                device.alias = value;
            else if (std::strcmp(property, "Name") == 0 && value && value[0])
                device.name = value;
        } else if (std::strcmp(property, "UUIDs") == 0 && type == 'a') {
            if (api.enter_container(message, 'a', "s") <= 0) return false;
            while (!at_end(api, message)) {
                if (api.read_basic(message, 's', &value) <= 0) return false;
                if (std::string_view(value) == "00001812-0000-1000-8000-00805f9b34fb") device.hid = true;
            }
            if (api.exit_container(message) < 0) return false;
        } else if (std::strcmp(property, "ServicesResolved") == 0 && type == 'b') {
            int resolved = 0;
            if (api.read_basic(message, 'b', &resolved) < 0) return false;
            device.services_resolved = resolved != 0;
        } else if (std::strcmp(property, "Paired") == 0 && type == 'b') {
            int paired = 0;
            if (api.read_basic(message, 'b', &paired) < 0) return false;
            device.paired = paired != 0;
        } else if (std::strcmp(property, "Connected") == 0 && type == 'b') {
            int connected = 0;
            if (api.read_basic(message, 'b', &connected) < 0) return false;
            device.connected = connected != 0;
        } else if (!skip_variant_value(api, message)) {
            return false;
        }
        if (api.exit_container(message) < 0 || api.exit_container(message) < 0) {
            return false;
        }
    }
    return api.exit_container(message) >= 0;
}

bool read_interfaces(const SdBusApi &api, sd_bus_message *message, const char *path, std::vector<Device> &devices)
{
    if (api.enter_container(message, 'a', "{sa{sv}}") <= 0) return false;
    while (!at_end(api, message)) {
        if (api.enter_container(message, 'e', "sa{sv}") <= 0) return false;
        const char *interface_name = nullptr;
        if (!read_string(api, message, "s", &interface_name)) return false;
        if (interface_name && std::strcmp(interface_name, "org.bluez.Device1") == 0) {
            Device device;
            device.path = path;
            if (!read_properties(api, message, device)) return false;
            if (valid_address(device.address)) {
                if (usable_name(device.alias, device.address))
                    device.name = device.alias;
                if (!usable_name(device.name, device.address)) device.name.clear();
                devices.push_back(std::move(device));
            }
        } else if (api.skip(message, nullptr) < 0) return false;
        if (api.exit_container(message) < 0) return false;
    }
    return api.exit_container(message) >= 0;
}

bool enumerate_devices(const SdBusApi &api, std::vector<Device> &devices)
{
    sd_bus *bus = nullptr;
    const int open_result = api.open_system(&bus);
    if (open_result < 0 || !bus) return false;
    sd_bus_error error{nullptr, nullptr, 0};
    sd_bus_message *reply = nullptr;
    const int call_result = api.call_method(bus, "org.bluez", "/", "org.freedesktop.DBus.ObjectManager",
                                            "GetManagedObjects", &error, &reply, "");
    if (call_result < 0 || !reply) {
        if (error.name || error.message) api.error_free(&error);
        api.unref(bus);
        return false;
    }

    bool success = api.enter_container(reply, 'a', "{oa{sa{sv}}}") > 0;
    while (success && !at_end(api, reply)) {
        if (api.enter_container(reply, 'e', "oa{sa{sv}}") <= 0) {
            success = false;
            break;
        }
        const char *object_path = nullptr;
        if (!read_string(api, reply, "o", &object_path) || !read_interfaces(api, reply, object_path, devices) ||
            api.exit_container(reply) < 0) {
            success = false;
            break;
        }
    }
    if (success && api.exit_container(reply) < 0) success = false;
    api.message_unref(reply);
    if (error.name || error.message) api.error_free(&error);
    api.unref(bus);
    if (!success) return false;

    std::sort(devices.begin(), devices.end(), [](const Device &left, const Device &right) {
        return left.address < right.address;
    });
    devices.erase(std::unique(devices.begin(), devices.end(), [](const Device &left, const Device &right) {
                       return same_address(left.address, right.address);
                   }),
                  devices.end());
    // The Settings list has a bounded capacity. Never fill it with anonymous
    // advertisements before emitting the bonded and named devices.
    std::stable_sort(devices.begin(), devices.end(), [](const Device &a, const Device &b) {
        if (a.paired != b.paired) return a.paired;
        return !a.name.empty() && b.name.empty();
    });
    return true;
}

void print_devices(const std::vector<Device> &devices)
{
    for (const auto &device : devices) {
        std::printf("Device %s", device.address.c_str());
        if (!device.name.empty()) std::putchar(' ');
        for (const char character : device.name) {
            if (character == '\n' || character == '\r' || character == '\t')
                std::putchar(' ');
            else
                std::putchar(character);
        }
        std::printf("\tPaired: %s", device.paired ? "yes" : "no");
        std::printf("\tConnected: %s%s\n", device.ready() ? "yes" : "no", device.hid ? "\tLE-HID: yes" : "");
    }
}

// A trusted HID peripheral can reconnect through BlueZ while Connect is still
// pending or even after an aborted attempt. Query only the selected object,
// on the same bus as our temporary LE discovery session.
struct HidReconnect {
    const SdBusApi &api;
    const Device &target;
    bool pending = false;
    bool cancelling = false;
    bool rejected = false;

    static int complete(sd_bus_message *message, void *user, sd_bus_error *)
    {
        auto &request = *static_cast<HidReconnect *>(user);
        request.pending = false;
        if (const auto *error = request.api.get_error(message)) {
            const std::string_view name(error->name ? error->name : "");
            const std::string_view detail(error->message ? error->message : "");
            const bool transient = name == "org.bluez.Error.ConnectionAttemptFailed" ||
                (name == "org.bluez.Error.Failed" && (detail == "le-connection-abort-by-local" ||
                                                     detail == "le-connection-timeout"));
            request.rejected = !request.cancelling && !transient && name != "org.bluez.Error.InProgress" &&
                               name != "org.bluez.Error.AlreadyConnected";
        }
        return 1;
    }

    bool read_target(sd_bus *bus, Device &device) const
    {
        sd_bus_message *reply = nullptr;
        if (api.call_method(bus, "org.bluez", target.path.c_str(), "org.freedesktop.DBus.Properties", "GetAll",
                            nullptr, &reply, "s", "org.bluez.Device1") < 0) return false;
        const bool ok = read_properties(api, reply, device) && same_address(device.address, target.address);
        api.message_unref(reply);
        return ok;
    }

    bool run(sd_bus *bus, Device &result)
    {
        using namespace std::chrono_literals;
        using Clock = std::chrono::steady_clock;
        if (!target.paired || !target.hid || api.set_timeout(bus, 3000000) < 0) return false;
        const auto adapter = target.path.substr(0, target.path.rfind('/'));
        const auto start = Clock::now();
        bool scanning = !target.connected &&
            api.call_method(bus, "org.bluez", adapter.c_str(), "org.bluez.Adapter1", "SetDiscoveryFilter",
                            nullptr, nullptr, "a{sv}", 2, "Transport", "s", "le",
                            "Pattern", "s", target.address.c_str()) >= 0 &&
            api.call_method(bus, "org.bluez", adapter.c_str(), "org.bluez.Adapter1", "StartDiscovery",
                            nullptr, nullptr, "") >= 0;
        auto next_attempt = start;
        auto ready_since = Clock::time_point{};
        auto last_connected = start;
        unsigned attempts = 0;
        for (;;) {
            int rc;
            while ((rc = api.process(bus, nullptr)) > 0) {}
            Device current;
            if (rc < 0 || !read_target(bus, current)) return false;
            const auto now = Clock::now();
            // UUIDs can briefly disappear during service discovery. Keep the
            // HID readiness requirement from the original device snapshot.
            current.hid = true;
            if (!current.paired || (rejected && !current.connected)) return false;
            if (current.connected) last_connected = now;
            if (current.ready()) {
                if (ready_since == Clock::time_point{}) ready_since = now;
                if (now - ready_since >= 600ms) {
                    result = current;
                    return true;
                }
            } else {
                ready_since = {};
            }
            if (now - start >= 24s) {
                result = current;
                result.connected = false;
                return true;
            }
            if (scanning && (now - start >= 3s || current.ready())) {
                // Stop only the discovery session started on this connection.
                api.call_method(bus, "org.bluez", adapter.c_str(), "org.bluez.Adapter1", "StopDiscovery",
                                nullptr, nullptr, "");
                scanning = false;
                next_attempt = Clock::now() + 400ms;
            } else if (pending && !cancelling && attempts == 1 && now >= next_attempt && now - last_connected >= 6s) {
                // BlueZ may take 40 s to abort a stalled LE request. Cancel
                // only our outstanding Connect while the target is offline.
                // Wait for its reply before issuing a single fresh attempt.
                cancelling = true;
                api.call_method(bus, "org.bluez", target.path.c_str(), "org.bluez.Device1", "Disconnect",
                                nullptr, nullptr, "");
                next_attempt = Clock::now() + 500ms;
            } else if (!scanning && !current.connected && !pending && attempts < 2 && now >= next_attempt) {
                // Never overlap a pending request. The outer deadline bounds
                // this helper even when the controller takes longer to reply.
                if (api.set_timeout(bus, 26000000) < 0 ||
                    api.call_async(bus, nullptr, "org.bluez", target.path.c_str(), "org.bluez.Device1",
                                   "Connect", complete, this, "") < 0) return false;
                pending = true;
                cancelling = false;
                ++attempts;
                next_attempt = now + 6s;
                if (api.set_timeout(bus, 3000000) < 0) return false;
            }
            std::this_thread::sleep_for(200ms);
        }
    }
};

// Pair on the same bus connection as the agent. The agent is never requested
// as the global default and lives only until this operation returns.
struct PairRequest {
    const SdBusApi &api;
    const Device &target;
    bool done = false;
    bool success = false;

    static int agent(sd_bus_message *message, void *user, sd_bus_error *)
    {
        auto &request = *static_cast<PairRequest *>(user);
        const auto &bus = request.api;
        constexpr auto iface = "org.bluez.Agent1";
        if (bus.is_call(message, iface, nullptr) <= 0) return 0;
        if (bus.is_call(message, iface, "Release") > 0 || bus.is_call(message, iface, "Cancel") > 0)
            return bus.reply(message, "");

        // Only the device explicitly selected by the user may use Just Works.
        // Never auto-confirm a displayed number or invent a PIN.
        const char *path = nullptr;
        if ((bus.is_call(message, iface, "RequestAuthorization") > 0 ||
             bus.is_call(message, iface, "AuthorizeService") > 0) &&
            bus.read(message, "o", &path) > 0 && request.target.path == path)
            return bus.reply(message, "");
        return bus.reject(message, "org.bluez.Error.Rejected", "User confirmation required");
    }

    static int complete(sd_bus_message *message, void *user, sd_bus_error *)
    {
        auto &request = *static_cast<PairRequest *>(user);
        request.done = true;
        const auto *error = request.api.get_error(message);
        request.success = !error || std::strcmp(error->name, "org.bluez.Error.AlreadyExists") == 0;
        if (!request.success) std::fprintf(stderr, "%s\n", error->name);
        return 1;
    }

    bool run(sd_bus *bus)
    {
        constexpr auto path = "/cc/lilygo/ui/Settings/Agent";
        if (api.add_object(bus, nullptr, path, agent, this) < 0 ||
            api.call_method(bus, "org.bluez", "/org/bluez", "org.bluez.AgentManager1", "RegisterAgent",
                            nullptr, nullptr, "os", path, "NoInputNoOutput") < 0) {
            std::fprintf(stderr, "Agent registration failed\n");
            return false;
        }
        if (api.set_timeout(bus, 35000000) < 0 ||
            api.call_async(bus, nullptr, "org.bluez", target.path.c_str(), "org.bluez.Device1", "Pair",
                           complete, this, "") < 0)
            return false;
        while (!done) {
            const int rc = api.process(bus, nullptr);
            if (rc < 0 || (rc == 0 && api.wait(bus, UINT64_MAX) < 0)) return false;
        }
        return success;
    }
};

}  // namespace

int main(int argc, char **argv)
{
    const bool pairing = argc == 3 && std::strcmp(argv[1], "--pair") == 0;
    const bool info = argc == 3 && std::strcmp(argv[1], "--info") == 0;
    const bool reconnect = argc == 3 && std::strcmp(argv[1], "--reconnect") == 0;
    if (argc != 1 && ((!pairing && !info && !reconnect) || !valid_address(argv[2]))) return 1;
    SdBusApi api;
    if (!api.open()) return 2;
    std::vector<Device> devices;
    if (!enumerate_devices(api, devices)) return 3;
    if (pairing || info || reconnect) {
        const auto target = std::find_if(devices.begin(), devices.end(), [&](const Device &device) {
            return same_address(device.address, argv[2]);
        });
        if (target == devices.end()) {
            std::fprintf(stderr, "Device not available\n");
            return 4;
        }
        if (info || reconnect) {
            Device state = *target;
            if (reconnect) {
                sd_bus *bus = nullptr;
                if (!api.load_async() || api.open_system(&bus) < 0) return 2;
                HidReconnect request{api, *target};
                const bool ok = request.run(bus, state);
                api.unref(bus);
                if (!ok) return 5;
            }
            std::printf("Device %s\n\tPaired: %s\n\tConnected: %s\n", state.address.c_str(),
                        state.paired ? "yes" : "no", state.ready() ? "yes" : "no");
            return 0;
        }
        if (target->paired) return 0;
        sd_bus *bus = nullptr;
        if (!api.load_agent() || api.open_system(&bus) < 0) return 2;
        PairRequest request{api, *target};
        const bool ok = request.run(bus);
        api.unref(bus);
        return ok ? 0 : 5;
    }
    print_devices(devices);
    return 0;
}
