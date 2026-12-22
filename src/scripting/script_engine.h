#pragma once

#include <angelscript.h>
#include <string>

namespace op {

class ScriptEngine {
public:
    static ScriptEngine& Instance();

    bool Init();
    void Shutdown();

    asIScriptEngine* GetEngine() const { return engine_; }
    asIScriptContext* AcquireContext();
    void ReleaseContext(asIScriptContext* ctx);

    void SetActiveLogSource(const std::string& source) { activeLogSource_ = source; }
    const std::string& GetActiveLogSource() const { return activeLogSource_; }

    void ClearLastBuildErrors() { lastBuildErrors_.clear(); }
    const std::string& GetLastBuildErrors() const { return lastBuildErrors_; }

    bool ExecuteSnippet(const std::string& code, std::string& outError);

private:
    ScriptEngine() = default;
    static void MessageCallback(const asSMessageInfo* msg, void* param);

    asIScriptEngine* engine_ = nullptr;
    std::string activeLogSource_ = "AngelScript";
    std::string lastBuildErrors_;
    int snippetCounter_ = 0;
};

} // namespace op
