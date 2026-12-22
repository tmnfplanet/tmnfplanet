#include "scripting/script_engine.h"

#include "core/logger.h"
#include "scripting/bindings.h"

#include <scriptarray/scriptarray.h>
#include <scriptdictionary/scriptdictionary.h>
#include <scriptmath/scriptmath.h>
#include <scriptstdstring/scriptstdstring.h>

#include <sstream>

namespace op {

ScriptEngine& ScriptEngine::Instance() {
    static ScriptEngine instance;
    return instance;
}

void ScriptEngine::MessageCallback(const asSMessageInfo* msg, void* param) {
    auto* self = static_cast<ScriptEngine*>(param);
    std::ostringstream oss;
    oss << msg->section << " (" << msg->row << ", " << msg->col << "): " << msg->message;
    std::string formatted = oss.str();

    if (msg->type == asMSGTYPE_ERROR) {
        Logger::Instance().Error(self->activeLogSource_, formatted);
        if (!self->lastBuildErrors_.empty()) self->lastBuildErrors_ += "\n";
        self->lastBuildErrors_ += formatted;
    } else if (msg->type == asMSGTYPE_WARNING) {
        Logger::Instance().Warn(self->activeLogSource_, formatted);
    } else {
        Logger::Instance().Info(self->activeLogSource_, formatted);
    }
}

bool ScriptEngine::Init() {
    if (engine_) {
        return true;
    }

    engine_ = asCreateScriptEngine();
    if (!engine_) {
        Logger::Instance().Error("ScriptEngine", "asCreateScriptEngine failed.");
        return false;
    }

    engine_->SetMessageCallback(asFUNCTION(&ScriptEngine::MessageCallback), this, asCALL_CDECL);
    engine_->SetEngineProperty(asEP_ALLOW_UNSAFE_REFERENCES, true);

    // Register standard AngelScript add-ons
    RegisterStdString(engine_);
    RegisterScriptArray(engine_, true);
    RegisterStdStringUtils(engine_);
    RegisterScriptMath(engine_);
    RegisterScriptDictionary(engine_);

    // Register TMNFPlanet APIs
    script::RegisterCoreBindings(engine_);
    script::RegisterUIBindings(engine_);
    script::RegisterGameBindings(engine_);
    script::RegisterNetBindings(engine_);

    Logger::Instance().Info("ScriptEngine", std::string("AngelScript ") + asGetLibraryVersion() + " initialized.");
    return true;
}

void ScriptEngine::Shutdown() {
    if (engine_) {
        engine_->ShutDownAndRelease();
        engine_ = nullptr;
    }
}

asIScriptContext* ScriptEngine::AcquireContext() {
    if (!engine_) {
        return nullptr;
    }
    return engine_->RequestContext();
}

void ScriptEngine::ReleaseContext(asIScriptContext* ctx) {
    if (engine_ && ctx) {
        engine_->ReturnContext(ctx);
    }
}

bool ScriptEngine::ExecuteSnippet(const std::string& code, std::string& outError) {
    if (!engine_) {
        outError = "ScriptEngine is not initialized.";
        return false;
    }

    ClearLastBuildErrors();
    SetActiveLogSource("Console");

    std::string modName = "__console_" + std::to_string(++snippetCounter_);
    asIScriptModule* mod = engine_->GetModule(modName.c_str(), asGM_ALWAYS_CREATE);
    if (!mod) {
        outError = "Failed to create temporary module.";
        return false;
    }

    std::string wrapped = "void __RunSnippet() {\n" + code + "\n}\n";
    int r = mod->AddScriptSection("console", wrapped.c_str(), wrapped.size());
    if (r < 0) {
        outError = "AddScriptSection failed.";
        engine_->DiscardModule(modName.c_str());
        return false;
    }

    r = mod->Build();
    if (r < 0) {
        outError = lastBuildErrors_.empty() ? "Compilation failed." : lastBuildErrors_;
        engine_->DiscardModule(modName.c_str());
        return false;
    }

    asIScriptFunction* fn = mod->GetFunctionByDecl("void __RunSnippet()");
    if (!fn) {
        outError = "Failed to find snippet entrypoint.";
        engine_->DiscardModule(modName.c_str());
        return false;
    }

    asIScriptContext* ctx = AcquireContext();
    ctx->Prepare(fn);
    r = ctx->Execute();
    bool ok = (r == asEXECUTION_FINISHED);
    if (!ok) {
        if (r == asEXECUTION_EXCEPTION) {
            outError = std::string("Exception: ") + ctx->GetExceptionString();
        } else {
            outError = "Execution did not finish cleanly.";
        }
    }

    ReleaseContext(ctx);
    engine_->DiscardModule(modName.c_str());
    return ok;
}

} // namespace op
