// Embind wrapper over the public core API (web-engine.md section 2). Nothing else lives here.
#include <emscripten/bind.h>
#include <emscripten/val.h>

#include <wavtransfer/wavtransfer.hpp>

#include <cstdint>
#include <span>
#include <vector>

using emscripten::val;

namespace {

std::vector<std::uint8_t> toBytes(const val& u8) {
    return emscripten::convertJSArrayToNumberVector<std::uint8_t>(u8);
}

wt::TxConfig makeCfg(int mode, int repeats) {
    wt::TxConfig cfg;
    cfg.mode = mode == 1 ? wt::Mode::Robust : wt::Mode::Fast;
    cfg.repeats = repeats;
    return cfg;
}

val encodeJs(const val& bytes, int mode, int repeats) {
    const std::vector<std::uint8_t> msg = toBytes(bytes);
    const std::vector<float> samples = wt::encode(msg, makeCfg(mode, repeats));
    // Copy out of the WASM heap so the result survives memory growth.
    val out = val::global("Float32Array").new_(samples.size());
    out.call<void>("set", val(emscripten::typed_memory_view(samples.size(), samples.data())));
    return out;
}

double estimateJs(int nBytes, int mode, int repeats) {
    return wt::estimateDurationSeconds(static_cast<std::size_t>(nBytes), makeCfg(mode, repeats));
}

const char* kindName(wt::RxEvent::Kind k) {
    switch (k) {
    case wt::RxEvent::Kind::SyncFound:
        return "sync";
    case wt::RxEvent::Kind::FrameOk:
        return "frame-ok";
    case wt::RxEvent::Kind::FrameBad:
        return "frame-bad";
    case wt::RxEvent::Kind::MessageComplete:
        return "complete";
    }
    return "unknown";
}

class ReceiverJs {
public:
    void push(const val& f32) {
        const std::vector<float> s = emscripten::convertJSArrayToNumberVector<float>(f32);
        rx_.push(s);
    }
    val drain() {
        val arr = val::array();
        for (const wt::RxEvent& e : rx_.drain()) {
            val o = val::object();
            o.set("kind", val(kindName(e.kind)));
            o.set("seq", e.seq);
            o.set("total", e.total);
            if (e.kind == wt::RxEvent::Kind::MessageComplete) {
                val m = val::global("Uint8Array").new_(e.message.size());
                m.call<void>("set",
                             val(emscripten::typed_memory_view(e.message.size(), e.message.data())));
                o.set("message", m);
            }
            arr.call<void>("push", o);
        }
        return arr;
    }
    void reset() { rx_.reset(); }

private:
    wt::Receiver rx_;
};

} // namespace

EMSCRIPTEN_BINDINGS(wavtransfer) {
    emscripten::function("encode", &encodeJs);
    emscripten::function("estimateDuration", &estimateJs);
    emscripten::constant("maxMessageBytes", static_cast<int>(wt::kMaxMessageBytes));
    emscripten::class_<ReceiverJs>("Receiver")
        .constructor<>()
        .function("push", &ReceiverJs::push)
        .function("drain", &ReceiverJs::drain)
        .function("reset", &ReceiverJs::reset);
}
