// Copyright 2026 EmuCoreD
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <glad/glad.h>

#define LIBRA_RUNTIME_OPENGL
#include "video_core/shader_preset.h"

#include "common/logging/log.h"
#include "video_core/renderer_opengl/gl_shader_chain.h"

#ifdef ANDROID
#include <EGL/egl.h>
#endif

namespace OpenGL {

namespace {

namespace Preset = VideoCore::ShaderPreset;

struct Functions {
    PFN_libra_gl_filter_chain_create create;
    PFN_libra_gl_filter_chain_frame frame;
    PFN_libra_gl_filter_chain_free free;

    explicit operator bool() const {
        return create && frame && free;
    }
};

const Functions& Library() {
    static const Functions functions{
        Preset::Find<PFN_libra_gl_filter_chain_create>("libra_gl_filter_chain_create"),
        Preset::Find<PFN_libra_gl_filter_chain_frame>("libra_gl_filter_chain_frame"),
        Preset::Find<PFN_libra_gl_filter_chain_free>("libra_gl_filter_chain_free"),
    };
    return functions;
}

const void* FindGlFunction(const char* name) {
#ifdef ANDROID
    return reinterpret_cast<const void*>(eglGetProcAddress(name));
#else
    return nullptr;
#endif
}

/// The renderer remembers what it has bound and skips repeated calls, so everything that
/// librashader binds is put back as it was.
class StateGuard {
public:
    StateGuard() {
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vertex_array);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &array_buffer);
        glGetIntegerv(GL_UNIFORM_BUFFER_BINDING, &uniform_buffer);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_framebuffer);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw_framebuffer);
        glGetIntegerv(GL_VIEWPORT, viewport.data());
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpack_alignment);
        glGetIntegerv(GL_UNPACK_ROW_LENGTH, &unpack_row_length);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &active_texture);
        glGetBooleanv(GL_COLOR_WRITEMASK, color_mask.data());
        for (std::size_t i = 0; i < CAPABILITIES.size(); i++) {
            enabled[i] = glIsEnabled(CAPABILITIES[i]);
        }
        for (std::size_t i = 0; i < units.size(); i++) {
            glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + i));
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &units[i].texture);
            glGetIntegerv(GL_SAMPLER_BINDING, &units[i].sampler);
        }
        for (std::size_t i = 0; i < uniforms.size(); i++) {
            const auto index = static_cast<GLuint>(i);
            glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, index, &uniforms[i].buffer);
            glGetInteger64i_v(GL_UNIFORM_BUFFER_START, index, &uniforms[i].start);
            glGetInteger64i_v(GL_UNIFORM_BUFFER_SIZE, index, &uniforms[i].size);
        }
    }

    ~StateGuard() {
        for (std::size_t i = 0; i < uniforms.size(); i++) {
            const auto index = static_cast<GLuint>(i);
            const auto& [buffer, start, size] = uniforms[i];
            if (buffer != 0 && size != 0) {
                glBindBufferRange(GL_UNIFORM_BUFFER, index, buffer, start, size);
            } else {
                glBindBufferBase(GL_UNIFORM_BUFFER, index, buffer);
            }
        }
        for (std::size_t i = 0; i < units.size(); i++) {
            glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + i));
            glBindTexture(GL_TEXTURE_2D, units[i].texture);
            glBindSampler(static_cast<GLuint>(i), units[i].sampler);
        }
        for (std::size_t i = 0; i < CAPABILITIES.size(); i++) {
            if (enabled[i]) {
                glEnable(CAPABILITIES[i]);
            } else {
                glDisable(CAPABILITIES[i]);
            }
        }
        glColorMask(color_mask[0], color_mask[1], color_mask[2], color_mask[3]);
        glActiveTexture(active_texture);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, unpack_row_length);
        glPixelStorei(GL_UNPACK_ALIGNMENT, unpack_alignment);
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw_framebuffer);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, read_framebuffer);
        glBindBuffer(GL_UNIFORM_BUFFER, uniform_buffer);
        glBindVertexArray(vertex_array);
        glBindBuffer(GL_ARRAY_BUFFER, array_buffer);
        glUseProgram(program);
    }

    StateGuard(const StateGuard&) = delete;
    StateGuard& operator=(const StateGuard&) = delete;

private:
    static constexpr std::array<GLenum, 5> CAPABILITIES = {
        GL_BLEND, GL_CULL_FACE, GL_DEPTH_TEST, GL_SCISSOR_TEST, GL_STENCIL_TEST,
    };

    struct Unit {
        GLint texture;
        GLint sampler;
    };
    struct Uniforms {
        GLint buffer;
        GLint64 start;
        GLint64 size;
    };

    GLint program{};
    GLint vertex_array{};
    GLint array_buffer{};
    GLint uniform_buffer{};
    GLint read_framebuffer{};
    GLint draw_framebuffer{};
    GLint unpack_alignment{};
    GLint unpack_row_length{};
    GLint active_texture{};
    std::array<GLint, 4> viewport{};
    std::array<GLboolean, 4> color_mask{};
    std::array<GLboolean, CAPABILITIES.size()> enabled{};
    std::array<Unit, 16> units{};
    std::array<Uniforms, 4> uniforms{};
};

struct Image {
    ~Image() {
        Release();
    }

    void Release() {
        glDeleteFramebuffers(1, &framebuffer);
        glDeleteTextures(1, &texture);
        framebuffer = 0;
        texture = 0;
    }

    /// Changes bindings, so it is only used under a StateGuard.
    bool Resize(u32 new_width, u32 new_height) {
        if (texture && width == new_width && height == new_height) {
            return true;
        }
        Release();
        width = new_width;
        height = new_height;
        glGenTextures(1, &texture);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, width, height);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }

    GLuint texture{};
    GLuint framebuffer{};
    u32 width{};
    u32 height{};
};

} // Anonymous namespace

struct ShaderChain::Slot {
    ~Slot() {
        if (chain) {
            Preset::Succeeded(Library().free(&chain), "Freeing the shader preset");
        }
    }

    libra_gl_filter_chain_t chain{};
    Image source;
    Image output;
    std::size_t frame_count{};
};

ShaderChain::ShaderChain() = default;

ShaderChain::~ShaderChain() = default;

bool ShaderChain::Update() {
    if (generation != Preset::Generation()) {
        for (auto& slot : slots) {
            slot.reset();
        }
        const auto selection = Preset::Current();
        generation = selection.generation;
        enabled = !selection.path.empty() && Library();
        failed = false;
    }
    return enabled && !failed;
}

u32 ShaderChain::PrepareSource(std::size_t index, u32 width, u32 height, u32 out_width,
                               u32 out_height) {
    if (failed || width == 0 || height == 0 || out_width == 0 || out_height == 0) {
        return 0;
    }
    auto& slot = slots[index];
    if (slot && slot->source.width == width && slot->source.height == height &&
        slot->output.width == out_width && slot->output.height == out_height) {
        return slot->source.framebuffer;
    }

    const StateGuard guard;
    if (!slot) {
        slot = std::make_unique<Slot>();
        auto preset = Preset::Load(Preset::Current().path);
        const filter_chain_gl_opt_t options{
            .version = LIBRASHADER_CURRENT_VERSION,
            .glsl_version = 0,
            .use_dsa = false,
            .force_no_mipmaps = false,
            .disable_cache = false,
        };
        if (!preset ||
            !Preset::Succeeded(Library().create(&preset, &FindGlFunction, &options, &slot->chain),
                               "Building the shader preset")) {
            slot->chain = nullptr;
            failed = true;
            return 0;
        }
    }
    if (!slot->source.Resize(width, height) || !slot->output.Resize(out_width, out_height)) {
        LOG_ERROR(Render_OpenGL, "No memory for the images of the shader preset");
        failed = true;
        return 0;
    }
    return slot->source.framebuffer;
}

void ShaderChain::Apply(std::size_t index, u32 target, u32 target_height,
                        const Common::Rectangle<u32>& rect) {
    const StateGuard guard;
    Slot& slot = *slots[index];
    const libra_image_gl_t input{slot.source.texture, GL_RGBA8, slot.source.width,
                                 slot.source.height};
    const libra_image_gl_t output{slot.output.texture, GL_RGBA8, slot.output.width,
                                  slot.output.height};
    const libra_viewport_t viewport{0.0f, 0.0f, slot.output.width, slot.output.height};
    if (!Preset::Succeeded(Library().frame(&slot.chain, slot.frame_count++, input, output,
                                           &viewport, nullptr, nullptr),
                           "Running the shader preset")) {
        // The plain picture is already in place.
        failed = true;
        return;
    }

    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, slot.output.framebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target);
    const auto left = static_cast<GLint>(rect.left);
    const auto bottom = static_cast<GLint>(target_height) - static_cast<GLint>(rect.bottom);
    const auto width = static_cast<GLint>(slot.output.width);
    const auto height = static_cast<GLint>(slot.output.height);
    glBlitFramebuffer(0, 0, width, height, left, bottom, left + width, bottom + height,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);
}

} // namespace OpenGL
