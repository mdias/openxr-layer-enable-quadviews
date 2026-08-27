#include "state.h"

#include <mutex>
#include <unordered_map>

namespace quadviews {
namespace {

std::mutex g_mutex;
std::unordered_map<XrInstance, InstanceData> g_instances;
std::unordered_map<XrSession, SessionData> g_sessions;

}  // namespace

void PutInstance(XrInstance instance, const InstanceData &data) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_instances[instance] = data;
}

bool GetInstance(XrInstance instance, InstanceData *out) {
    std::lock_guard<std::mutex> lock(g_mutex);
    auto it = g_instances.find(instance);
    if (it == g_instances.end()) {
        return false;
    }
    *out = it->second;
    return true;
}

void EraseInstance(XrInstance instance) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_instances.erase(instance);
}

void PutSession(XrSession session, const SessionData &data) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_sessions[session] = data;
}

bool GetSession(XrSession session, SessionData *out) {
    std::lock_guard<std::mutex> lock(g_mutex);
    auto it = g_sessions.find(session);
    if (it == g_sessions.end()) {
        return false;
    }
    *out = it->second;
    return true;
}

void EraseSession(XrSession session) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_sessions.erase(session);
}

void MarkSessionOverridden(XrSession session) {
    std::lock_guard<std::mutex> lock(g_mutex);
    auto it = g_sessions.find(session);
    if (it != g_sessions.end()) {
        it->second.overrodeViewConfig = true;
    }
}

}  // namespace quadviews
