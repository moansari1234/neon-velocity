#include "render/Shader.hpp"

#include <android/asset_manager.h>
#include <android/log.h>
#include <glm/gtc/type_ptr.hpp>

namespace neon {

namespace {
constexpr const char* kLogTag = "NeonShader";
}  // namespace

Shader::~Shader() {
    destroy();
}

Shader::Shader(Shader&& other) noexcept
    : program_(other.program_)
    , locModel_(other.locModel_)
    , locBodyColor_(other.locBodyColor_)
    , locTrimColor_(other.locTrimColor_)
    , locDrawMode_(other.locDrawMode_) {
    other.program_ = 0;
    other.locModel_ = -1;
    other.locBodyColor_ = -1;
    other.locTrimColor_ = -1;
    other.locDrawMode_ = -1;
}

Shader& Shader::operator=(Shader&& other) noexcept {
    if (this != &other) {
        destroy();
        program_ = other.program_;
        locModel_ = other.locModel_;
        locBodyColor_ = other.locBodyColor_;
        locTrimColor_ = other.locTrimColor_;
        locDrawMode_ = other.locDrawMode_;
        other.program_ = 0;
        other.locModel_ = -1;
        other.locBodyColor_ = -1;
        other.locTrimColor_ = -1;
        other.locDrawMode_ = -1;
    }
    return *this;
}

bool Shader::readAssetText(AAssetManager* assetManager,
                           const char* path,
                           std::string& outText) {
    if (!assetManager || !path) {
        return false;
    }
    AAsset* asset = AAssetManager_open(assetManager, path, AASSET_MODE_BUFFER);
    if (!asset) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "Failed to open shader asset: %s", path);
        return false;
    }
    const off_t length = AAsset_getLength(asset);
    if (length <= 0) {
        AAsset_close(asset);
        return false;
    }
    outText.resize(static_cast<std::size_t>(length));
    const int readBytes = AAsset_read(asset, outText.data(), static_cast<size_t>(length));
    AAsset_close(asset);
    if (readBytes != length) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "Incomplete read for asset: %s", path);
        return false;
    }
    return true;
}

GLuint Shader::compileStage(GLenum type, const char* source, const char* label) {
    GLuint shader = glCreateShader(type);
    if (shader == 0) {
        return 0;
    }
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    GLint logLen = 0;
    glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &logLen);
    if (compiled != GL_TRUE) {
        std::string infoLog(static_cast<std::size_t>(std::max(1, logLen)), '\0');
        glGetShaderInfoLog(shader, logLen, nullptr, infoLog.data());
        __android_log_print(ANDROID_LOG_ERROR, kLogTag,
                            "Shader compile error (%s): %s", label, infoLog.c_str());
        glDeleteShader(shader);
        return 0;
    }
    if (logLen > 1) {
        std::string warnLog(static_cast<std::size_t>(logLen), '\0');
        glGetShaderInfoLog(shader, logLen, nullptr, warnLog.data());
        if (!warnLog.empty() && warnLog[0] != '\0') {
            __android_log_print(ANDROID_LOG_WARN, kLogTag,
                                "Shader compile warning (%s): %s", label, warnLog.c_str());
        }
    }
    return shader;
}

bool Shader::loadFromAssets(AAssetManager* assetManager,
                            const char* vertAssetPath,
                            const char* fragAssetPath) {
    std::string vertSrc;
    std::string fragSrc;
    if (!readAssetText(assetManager, vertAssetPath, vertSrc) ||
        !readAssetText(assetManager, fragAssetPath, fragSrc)) {
        return false;
    }
    return loadFromSource(vertSrc.c_str(), fragSrc.c_str());
}

bool Shader::loadFromSource(const char* vertSource, const char* fragSource) {
    destroy();

    GLuint vs = compileStage(GL_VERTEX_SHADER, vertSource, "vertex");
    if (vs == 0) {
        return false;
    }
    GLuint fs = compileStage(GL_FRAGMENT_SHADER, fragSource, "fragment");
    if (fs == 0) {
        glDeleteShader(vs);
        return false;
    }

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);

    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint linked = GL_FALSE;
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE) {
        GLint logLen = 0;
        glGetProgramiv(prog, GL_INFO_LOG_LENGTH, &logLen);
        std::string infoLog(static_cast<std::size_t>(std::max(1, logLen)), '\0');
        glGetProgramInfoLog(prog, logLen, nullptr, infoLog.data());
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "Shader link error: %s", infoLog.c_str());
        glDeleteProgram(prog);
        return false;
    }

    program_ = prog;
    cacheUniformLocations();
    bindSceneUniformBlock(0);
    return true;
}

void Shader::destroy() noexcept {
    if (program_ != 0) {
        glDeleteProgram(program_);
        program_ = 0;
    }
    locModel_ = -1;
    locBodyColor_ = -1;
    locTrimColor_ = -1;
    locDrawMode_ = -1;
}

void Shader::bind() const noexcept {
    glUseProgram(program_);
}

void Shader::bindSceneUniformBlock(GLuint bindingPoint) const noexcept {
    if (program_ == 0) {
        return;
    }
    const GLuint blockIdx = glGetUniformBlockIndex(program_, "SceneUniforms");
    if (blockIdx != GL_INVALID_INDEX) {
        glUniformBlockBinding(program_, blockIdx, bindingPoint);
    }
    const GLuint specIdx = glGetUniformBlockIndex(program_, "SpectrumUniforms");
    if (specIdx != GL_INVALID_INDEX) {
        glUniformBlockBinding(program_, specIdx, bindingPoint + 1u);
    }
}

void Shader::cacheUniformLocations() noexcept {
    if (program_ == 0) {
        return;
    }
    locModel_ = glGetUniformLocation(program_, "uModel");
    locBodyColor_ = glGetUniformLocation(program_, "uBodyColor");
    locTrimColor_ = glGetUniformLocation(program_, "uTrimColor");
    locDrawMode_ = glGetUniformLocation(program_, "uDrawMode");
}

void Shader::setModelMatrix(const glm::mat4& model) const noexcept {
    if (locModel_ >= 0) {
        glUniformMatrix4fv(locModel_, 1, GL_FALSE, glm::value_ptr(model));
    }
}

void Shader::setBodyColor(const glm::vec4& color) const noexcept {
    if (locBodyColor_ >= 0) {
        glUniform4fv(locBodyColor_, 1, glm::value_ptr(color));
    }
}

void Shader::setTrimColor(const glm::vec4& color) const noexcept {
    if (locTrimColor_ >= 0) {
        glUniform4fv(locTrimColor_, 1, glm::value_ptr(color));
    }
}

void Shader::setDrawMode(float drawMode) const noexcept {
    if (locDrawMode_ >= 0) {
        glUniform1f(locDrawMode_, drawMode);
    }
}

GLint Shader::uniformLocation(const char* name) const noexcept {
    if (program_ == 0 || !name) {
        return -1;
    }
    return glGetUniformLocation(program_, name);
}

GLuint Shader::release() noexcept {
    const GLuint id = program_;
    program_ = 0;
    locModel_ = -1;
    locBodyColor_ = -1;
    locTrimColor_ = -1;
    locDrawMode_ = -1;
    return id;
}

}  // namespace neon
