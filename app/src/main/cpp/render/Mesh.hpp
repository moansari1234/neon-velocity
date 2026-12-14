#pragma once

#include "render/MeshData.hpp"

#include <GLES3/gl3.h>

#include <cstdint>

namespace neon {

/// Move-only RAII OpenGL ES 3.0 VAO/VBO/EBO wrapper.
class Mesh {
public:
    Mesh() noexcept = default;
    ~Mesh();

    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;

    Mesh(Mesh&& other) noexcept;
    Mesh& operator=(Mesh&& other) noexcept;

    /// Uploads CPU MeshData onto the GPU. Safe to call after context recreation.
    bool upload(const MeshData& data) noexcept;

    /// Releases GPU buffers.
    void destroy() noexcept;

    /// Binds VAO and issues glDrawElements(GL_TRIANGLES, ...).
    void draw() const noexcept;

    bool isValid() const noexcept { return vao_ != 0 && indexCount_ > 0; }
    uint32_t indexCount() const noexcept { return indexCount_; }

private:
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    GLuint ebo_ = 0;
    uint32_t indexCount_ = 0;
};

}  // namespace neon
