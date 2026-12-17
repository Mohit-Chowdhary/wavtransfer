#include "audio.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <miniaudio.h>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <wavtransfer/wavtransfer.hpp>

namespace wtx {
namespace {

constexpr auto kPoll = std::chrono::milliseconds(20);
constexpr auto kDrain = std::chrono::milliseconds(300); // let the device's own buffer play out
constexpr auto kTakeWait = std::chrono::milliseconds(100);

// Owns a miniaudio context (needed to enumerate devices; must outlive any device opened through it).
class Context {
public:
    Context() { check(ma_context_init(nullptr, 0, nullptr, &ctx_), "cannot start the audio system"); }
    ~Context() { ma_context_uninit(&ctx_); }
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;
    ma_context* get() { return &ctx_; }

    std::span<ma_device_info> devices(bool capture) {
        ma_device_info* out = nullptr;
        ma_uint32 nOut = 0;
        ma_device_info* in = nullptr;
        ma_uint32 nIn = 0;
        check(ma_context_get_devices(&ctx_, &out, &nOut, &in, &nIn), "cannot list audio devices");
        return capture ? std::span<ma_device_info>(in, nIn) : std::span<ma_device_info>(out, nOut);
    }

    // nullptr = system default.
    const ma_device_id* find(bool capture, const std::string& part) {
        if (part.empty()) {
            return nullptr;
        }
        for (const ma_device_info& d : devices(capture)) {
            if (lower(d.name).find(lower(part)) != std::string::npos) {
                return &d.id;
            }
        }
        std::string msg =
            std::string("no ") + (capture ? "input" : "output") + " device matches '" + part + "'; have:";
        for (const ma_device_info& d : devices(capture)) {
            msg += std::string("\n  ") + d.name;
        }
        throw std::runtime_error(msg);
    }

private:
    static std::string lower(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    }
    static void check(ma_result r, const char* what) {
        if (r != MA_SUCCESS) {
            throw std::runtime_error(std::string(what) + ": " + ma_result_description(r));
        }
    }
    ma_context ctx_{};
};

ma_device_config deviceConfig(ma_device_type type, ma_device_data_proc proc, void* user,
                              const ma_device_id* id, bool exclusive = false) {
    ma_device_config cfg = ma_device_config_init(type);
    cfg.sampleRate = static_cast<ma_uint32>(wt::kSampleRate);
    cfg.dataCallback = proc;
    cfg.pUserData = user;
    if (type == ma_device_type_playback) {
        cfg.playback.pDeviceID = id;
        cfg.playback.format = ma_format_f32;
        cfg.playback.channels = 1;
    } else {
        cfg.capture.pDeviceID = id;
        cfg.capture.shareMode = exclusive ? ma_share_mode_exclusive : ma_share_mode_shared;
        cfg.capture.format = ma_format_f32;
        cfg.capture.channels = 1;
    }
    return cfg;
}

void check(ma_result r, const char* what) {
    if (r != MA_SUCCESS) {
        throw std::runtime_error(std::string(what) + ": " + ma_result_description(r));
    }
}

struct Playback {
    std::span<const float> samples;
    std::atomic<std::size_t> pos{0};
};

void playbackProc(ma_device* device, void* out, const void* /*in*/, ma_uint32 frames) {
    auto& p = *static_cast<Playback*>(device->pUserData);
    auto* dst = static_cast<float*>(out);
    const std::size_t start = p.pos.load();
    const std::size_t n =
        start < p.samples.size() ? std::min<std::size_t>(frames, p.samples.size() - start) : 0;
    if (n > 0) {
        std::memcpy(dst, p.samples.data() + start, n * sizeof(float));
    }
    std::memset(dst + n, 0, (frames - n) * sizeof(float));
    p.pos.store(start + n);
}

} // namespace

std::vector<std::string> deviceNames(bool capture) {
    Context ctx;
    std::vector<std::string> names;
    for (const ma_device_info& d : ctx.devices(capture)) {
        names.push_back(std::string(d.name) + (d.isDefault ? " *" : ""));
    }
    return names;
}

void playBlocking(std::span<const float> samples, const std::atomic<bool>& stop, const std::string& name) {
    Context ctx;
    Playback state{samples};
    ma_device device;
    ma_device_config cfg = deviceConfig(ma_device_type_playback, playbackProc, &state, ctx.find(false, name));
    check(ma_device_init(ctx.get(), &cfg, &device), "cannot open the speaker");
    const ma_result started = ma_device_start(&device);
    if (started != MA_SUCCESS) {
        ma_device_uninit(&device);
        check(started, "cannot start the speaker");
    }
    while (!stop.load() && state.pos.load() < samples.size()) {
        std::this_thread::sleep_for(kPoll);
    }
    if (!stop.load()) {
        std::this_thread::sleep_for(kDrain);
    }
    ma_device_uninit(&device);
}

struct Capture::Impl {
    Context ctx;
    ma_device device{};
    bool exclusive = false;
    std::mutex mutex;
    std::condition_variable ready;
    std::vector<float> pending;

    static void proc(ma_device* device, void* /*out*/, const void* in, ma_uint32 frames) {
        auto& self = *static_cast<Impl*>(device->pUserData);
        const auto* src = static_cast<const float*>(in);
        {
            const std::lock_guard lock(self.mutex);
            self.pending.insert(self.pending.end(), src, src + frames);
        }
        self.ready.notify_one();
    }
};

Capture::Capture(const std::string& name) : impl_(std::make_unique<Impl>()) {
    const ma_device_id* id = impl_->ctx.find(true, name);
    ma_device_config cfg = deviceConfig(ma_device_type_capture, Impl::proc, impl_.get(), id, true);
    impl_->exclusive = ma_device_init(impl_->ctx.get(), &cfg, &impl_->device) == MA_SUCCESS;
    if (!impl_->exclusive) { // device busy or exclusive mode not allowed: shared mode, with system effects
        cfg = deviceConfig(ma_device_type_capture, Impl::proc, impl_.get(), id, false);
        check(ma_device_init(impl_->ctx.get(), &cfg, &impl_->device), "cannot open the microphone");
    }
    const ma_result started = ma_device_start(&impl_->device);
    if (started != MA_SUCCESS) {
        ma_device_uninit(&impl_->device);
        check(started, "cannot start the microphone");
    }
}

Capture::~Capture() {
    ma_device_uninit(&impl_->device); // stops the callback before Impl is destroyed
}

bool Capture::exclusive() const {
    return impl_->exclusive;
}

std::vector<float> Capture::take() {
    std::unique_lock lock(impl_->mutex);
    impl_->ready.wait_for(lock, kTakeWait, [this] { return !impl_->pending.empty(); });
    std::vector<float> out;
    out.swap(impl_->pending);
    return out;
}

} // namespace wtx
