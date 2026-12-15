#pragma once

#include <GLES3/gl3.h>
#include <glm/glm.hpp>

#include <string>

struct AAssetManager;

namespace neon {

/// OpenGL ES 3.0 shader program compiler, UBO binder, and uniform helper.
/// Pre-caches common uniform locations at link time so per-frame updates allocate zero heap memory.
class Shader {
public:
    Shader() noexcept = default;
    ~Shader();

    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;

    Shader(Shader&& other) noexcept;
    Shader& operator=(Shader&& other) noexcept;

    /// Loads vertex and fragment GLSL from Android assets (`shaders/...`) and links program.
    bool loadFromAssets(AAssetManager* assetManager,
                        const char* vertAssetPath,
                        const char* fragAssetPath);

    /// Compiles and links directly from GLSL source strings.
    bool loadFromSource(const char* vertSource, const char* fragSource);

    void destroy() noexcept;
    void bind() const noexcept;

    /// Binds `SceneUniforms` (binding 0) and `SpectrumUniforms` (binding 1) if present.
    void bindSceneUniformBlock(GLuint bindingPoint = 0) const noexcept;

    void setModelMatrix(const glm::mat4& model) const noexcept;
    void setBodyColor(const glm::vec4& color) const noexcept;
    void setTrimColor(const glm::vec4& color) const noexcept;
    void setDrawMode(float drawMode) const noexcept;

    GLint uniformLocation(const char* name) const noexcept;
    bool isValid() const noexcept { return program_ != 0; }
    GLuint id() const noexcept { return program_; }
    GLuint release() noexcept;

private:
    static GLuint compileStage(GLenum type, const char* source, const char* label);
    static bool readAssetText(AAssetManager* assetManager,
                              const char* path,
                              std::string& outText);
    void cacheUniformLocations() noexcept;

    GLuint program_ = 0;
    GLint locModel_ = -1;
    GLint locBodyColor_ = -1;
    GLint locTrimColor_ = -1;
    GLint locDrawMode_ = -1;
};

}  // namespace neon
