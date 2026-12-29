// SPDX-License-Identifier: GPL-2.0-or-later
#include "comp/render/diffusion_gl_warp.hpp"

#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

extern "C" {
#include <wlr/render/egl.h>
#include <wlr/render/gles2.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/types/wlr_buffer.h>
}

#include <algorithm>
#include <array>
#include <cstdint>

namespace tinexus::comp {

namespace {

constexpr const char* kDiffusionVertSrc = R"GLSL(
attribute vec2 a_pos;
uniform vec2 u_canvas_size;
varying vec2 v_canvas_pos;
void main() {
    v_canvas_pos = a_pos;
    vec2 ndc = (a_pos / max(u_canvas_size, vec2(1.0))) * 2.0 - 1.0;
    gl_Position = vec4(ndc, 0.0, 1.0);
}
)GLSL";

constexpr const char* kDiffusionFragBody = R"GLSL(
varying vec2 v_canvas_pos;
uniform vec2 u_canvas_origin;
uniform vec4 u_win_rect;
uniform vec4 u_pad;
uniform vec2 u_logo;
uniform float u_neck_half_w;
uniform float u_shape;
uniform float u_padded_top;
uniform float u_padded_bottom;
uniform float u_win_bottom_final;
uniform float u_denom;
uniform float u_left_exp;
uniform float u_right_exp;
uniform float u_anchor_below;
uniform float u_aa_px;

float smooth01(float v) {
    float c = clamp(v, 0.0, 1.0);
    return c * c * (3.0 - 2.0 * c);
}

void main() {
    vec2 p = v_canvas_pos + u_canvas_origin;
    float h_span = max(0.0001, u_padded_bottom - u_padded_top);
    float v = (p.y - u_padded_top) / h_span;
    if (v < -0.05 || v > 1.05) {
        discard;
    }

    float dist = (u_anchor_below > 0.5) ? (p.y - u_win_bottom_final) : (u_win_bottom_final - p.y);
    float k = clamp(smooth01(dist / max(1.0, u_denom)) * u_shape, 0.0, 1.0);
    float k_l = (k > 0.0) ? pow(k, u_left_exp) : 0.0;
    float k_r = (k > 0.0) ? pow(k, u_right_exp) : 0.0;
    float win_l = mix(u_win_rect.x, u_logo.x - u_neck_half_w, k_l);
    float win_r = mix(u_win_rect.x + u_win_rect.z, u_logo.x + u_neck_half_w, k_r);
    float cur_w = max(0.0, win_r - win_l);
    float sx = cur_w / max(1.0, u_win_rect.z);
    float p_l = win_l - u_pad.x * sx;
    float p_r = win_r + u_pad.z * sx;
    float w_span = max(0.5, p_r - p_l);
    float u = (p.x - p_l) / w_span;

    float d_x = min(p.x - p_l, p_r - p.x);
    float d_y = min(p.y - u_padded_top, u_padded_bottom - p.y);
    float edge_aa = clamp(min(d_x, d_y) / max(0.5, u_aa_px) + 0.5, 0.0, 1.0);
    if (edge_aa <= 0.001) {
        discard;
    }

    vec2 uv = clamp(vec2(u, v), vec2(0.0), vec2(1.0));
    vec4 col = texture2D(u_tex, uv);
    gl_FragColor = col * edge_aa;
}
)GLSL";

struct ScopedEglCtx {
    EGLDisplay prev_dpy{EGL_NO_DISPLAY};
    EGLSurface prev_draw{EGL_NO_SURFACE};
    EGLSurface prev_read{EGL_NO_SURFACE};
    EGLContext prev_ctx{EGL_NO_CONTEXT};
    EGLDisplay target_dpy{EGL_NO_DISPLAY};
    bool switched{false};
    bool valid{false};

    ScopedEglCtx(EGLDisplay dpy, EGLContext ctx) noexcept {
        if (dpy == EGL_NO_DISPLAY || ctx == EGL_NO_CONTEXT) return;
        prev_dpy = eglGetCurrentDisplay();
        prev_ctx = eglGetCurrentContext();
        prev_draw = eglGetCurrentSurface(EGL_DRAW);
        prev_read = eglGetCurrentSurface(EGL_READ);
        target_dpy = dpy;
        if (prev_dpy == dpy && prev_ctx == ctx) {
            valid = true;
            return;
        }
        if (eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) {
            switched = true;
            valid = true;
        }
    }

    ~ScopedEglCtx() noexcept {
        if (!switched) return;
        if (prev_dpy != EGL_NO_DISPLAY && prev_ctx != EGL_NO_CONTEXT) {
            eglMakeCurrent(prev_dpy, prev_draw, prev_read, prev_ctx);
        } else {
            eglMakeCurrent(target_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        }
    }
};

struct ScopedGlState {
    GLint prog{0};
    GLint fbo{0};
    GLint viewport[4]{0, 0, 0, 0};
    GLint active_tex{GL_TEXTURE0};
    GLint tex_2d{0};
    GLint array_buf{0};
    GLint blend_src_rgb{GL_ONE};
    GLint blend_dst_rgb{GL_ZERO};
    GLint blend_src_a{GL_ONE};
    GLint blend_dst_a{GL_ZERO};
    GLint attrib0_enabled{0};
    GLboolean blend_enabled{GL_FALSE};
    GLboolean scissor_enabled{GL_FALSE};
    GLboolean cull_enabled{GL_FALSE};
    GLboolean depth_enabled{GL_FALSE};
    GLboolean color_mask[4]{GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};

    ScopedGlState() noexcept {
        glGetIntegerv(GL_CURRENT_PROGRAM, &prog);
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
        glGetIntegerv(GL_VIEWPORT, viewport);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &active_tex);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex_2d);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &array_buf);
        glGetIntegerv(GL_BLEND_SRC_RGB, &blend_src_rgb);
        glGetIntegerv(GL_BLEND_DST_RGB, &blend_dst_rgb);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &blend_src_a);
        glGetIntegerv(GL_BLEND_DST_ALPHA, &blend_dst_a);
        glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &attrib0_enabled);
        blend_enabled = glIsEnabled(GL_BLEND);
        scissor_enabled = glIsEnabled(GL_SCISSOR_TEST);
        cull_enabled = glIsEnabled(GL_CULL_FACE);
        depth_enabled = glIsEnabled(GL_DEPTH_TEST);
        glGetBooleanv(GL_COLOR_WRITEMASK, color_mask);
    }

    ~ScopedGlState() noexcept {
        if (attrib0_enabled) glEnableVertexAttribArray(0);
        else glDisableVertexAttribArray(0);
        glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(array_buf));
        glActiveTexture(static_cast<GLenum>(active_tex));
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(tex_2d));
        glUseProgram(static_cast<GLuint>(prog));
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(fbo));
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        if (blend_enabled) glEnable(GL_BLEND);
        else glDisable(GL_BLEND);
        glBlendFuncSeparate(static_cast<GLenum>(blend_src_rgb),
                            static_cast<GLenum>(blend_dst_rgb),
                            static_cast<GLenum>(blend_src_a),
                            static_cast<GLenum>(blend_dst_a));
        if (scissor_enabled) glEnable(GL_SCISSOR_TEST);
        else glDisable(GL_SCISSOR_TEST);
        if (cull_enabled) glEnable(GL_CULL_FACE);
        else glDisable(GL_CULL_FACE);
        if (depth_enabled) glEnable(GL_DEPTH_TEST);
        else glDisable(GL_DEPTH_TEST);
        glColorMask(color_mask[0], color_mask[1], color_mask[2], color_mask[3]);
    }
};

GLuint compile_shader(GLenum type, const char* src) noexcept {
    const GLuint s = glCreateShader(type);
    if (s == 0) return 0;
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = GL_FALSE;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        glDeleteShader(s);
        return 0;
    }
    return s;
}

GLuint build_program(const char* frag_prefix) noexcept {
    const GLuint vs = compile_shader(GL_VERTEX_SHADER, kDiffusionVertSrc);
    if (vs == 0) return 0;
    const std::array<const char*, 2> frag_parts{frag_prefix, kDiffusionFragBody};
    const GLuint fs = glCreateShader(GL_FRAGMENT_SHADER);
    if (fs == 0) {
        glDeleteShader(vs);
        return 0;
    }
    glShaderSource(fs, 2, frag_parts.data(), nullptr);
    glCompileShader(fs);
    GLint ok = GL_FALSE;
    glGetShaderiv(fs, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        glDeleteShader(fs);
        glDeleteShader(vs);
        return 0;
    }
    const GLuint prog = glCreateProgram();
    if (prog == 0) {
        glDeleteShader(fs);
        glDeleteShader(vs);
        return 0;
    }
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glBindAttribLocation(prog, 0, "a_pos");
    glLinkProgram(prog);
    glDeleteShader(fs);
    glDeleteShader(vs);
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

void set_uniform_values(GLuint prog, const DiffusionMeshParams& p, double scale) noexcept {
    glUniform1i(glGetUniformLocation(prog, "u_tex"), 0);
    glUniform2f(glGetUniformLocation(prog, "u_canvas_size"),
                static_cast<GLfloat>(p.canvas_w), static_cast<GLfloat>(p.canvas_h));
    glUniform2f(glGetUniformLocation(prog, "u_canvas_origin"),
                static_cast<GLfloat>(p.canvas_x), static_cast<GLfloat>(p.canvas_y));
    glUniform4f(glGetUniformLocation(prog, "u_win_rect"),
                static_cast<GLfloat>(p.win_x), static_cast<GLfloat>(p.win_y),
                static_cast<GLfloat>(p.win_w), static_cast<GLfloat>(p.win_h));
    glUniform4f(glGetUniformLocation(prog, "u_pad"),
                static_cast<GLfloat>(p.pad_l), static_cast<GLfloat>(p.pad_t),
                static_cast<GLfloat>(p.pad_r), static_cast<GLfloat>(p.pad_b));
    glUniform2f(glGetUniformLocation(prog, "u_logo"),
                static_cast<GLfloat>(p.logo_x), static_cast<GLfloat>(p.logo_y));
    glUniform1f(glGetUniformLocation(prog, "u_neck_half_w"), static_cast<GLfloat>(p.neck_half_w));
    glUniform1f(glGetUniformLocation(prog, "u_shape"), static_cast<GLfloat>(p.shape));
    glUniform1f(glGetUniformLocation(prog, "u_padded_top"), static_cast<GLfloat>(p.padded_top));
    glUniform1f(glGetUniformLocation(prog, "u_padded_bottom"), static_cast<GLfloat>(p.padded_bottom));
    glUniform1f(glGetUniformLocation(prog, "u_win_bottom_final"), static_cast<GLfloat>(p.win_bottom_final));
    glUniform1f(glGetUniformLocation(prog, "u_denom"), static_cast<GLfloat>(p.denom));
    glUniform1f(glGetUniformLocation(prog, "u_left_exp"), static_cast<GLfloat>(p.left_exp));
    glUniform1f(glGetUniformLocation(prog, "u_right_exp"), static_cast<GLfloat>(p.right_exp));
    glUniform1f(glGetUniformLocation(prog, "u_anchor_below"), p.anchor_below ? 1.0f : 0.0f);
    const float aa_logical = static_cast<float>(1.0 / std::max(0.5, scale));
    glUniform1f(glGetUniformLocation(prog, "u_aa_px"), aa_logical);
}

} // namespace

DiffusionGlWarpRenderer::~DiffusionGlWarpRenderer() {
    shutdown();
}

bool DiffusionGlWarpRenderer::init(struct wlr_renderer* renderer) noexcept {
    if (!renderer || !wlr_renderer_is_gles2(renderer)) return false;
    if (m_ready && m_renderer == renderer) return true;
    shutdown();

    struct wlr_egl* wlr_egl = wlr_gles2_renderer_get_egl(renderer);
    if (!wlr_egl) return false;
    EGLDisplay dpy = wlr_egl_get_display(wlr_egl);
    EGLContext ctx = wlr_egl_get_context(wlr_egl);
    if (dpy == EGL_NO_DISPLAY || ctx == EGL_NO_CONTEXT) return false;

    ScopedEglCtx egl_guard(dpy, ctx);
    if (!egl_guard.valid) return false;

    constexpr const char* kPrefix2D =
        "precision highp float;\nuniform sampler2D u_tex;\n";
    constexpr const char* kPrefixOes =
        "#extension GL_OES_EGL_image_external : require\n"
        "precision highp float;\nuniform samplerExternalOES u_tex;\n";

    m_prog_2d = build_program(kPrefix2D);
    if (m_prog_2d == 0) return false;

    m_has_oes = wlr_gles2_renderer_check_ext(renderer, "GL_OES_EGL_image_external");
    if (m_has_oes) {
        m_prog_oes = build_program(kPrefixOes);
        if (m_prog_oes == 0) m_has_oes = false;
    }

    m_renderer = renderer;
    m_egl_display = dpy;
    m_egl_context = ctx;
    m_ready = true;
    return true;
}

void DiffusionGlWarpRenderer::shutdown() noexcept {
    if (m_prog_2d != 0 || m_prog_oes != 0) {
        EGLDisplay dpy = static_cast<EGLDisplay>(m_egl_display);
        EGLContext ctx = static_cast<EGLContext>(m_egl_context);
        if (dpy != EGL_NO_DISPLAY && ctx != EGL_NO_CONTEXT) {
            ScopedEglCtx egl_guard(dpy, ctx);
            if (egl_guard.valid) {
                if (m_prog_2d != 0) glDeleteProgram(m_prog_2d);
                if (m_prog_oes != 0) glDeleteProgram(m_prog_oes);
            }
        }
    }
    m_prog_2d = 0;
    m_prog_oes = 0;
    m_has_oes = false;
    m_renderer = nullptr;
    m_egl_display = nullptr;
    m_egl_context = nullptr;
    m_ready = false;
}

bool DiffusionGlWarpRenderer::render(struct wlr_renderer* renderer,
                                 struct wlr_texture* snapshot_tex,
                                 struct wlr_buffer* dst_buffer,
                                 const DiffusionMeshParams& params,
                                 double scale) noexcept {
    if (!m_ready || renderer != m_renderer || !snapshot_tex || !dst_buffer ||
        !wlr_texture_is_gles2(snapshot_tex) || !params.visible || params.vertices.size() < 4) {
        return false;
    }

    struct wlr_gles2_texture_attribs attribs{};
    wlr_gles2_texture_get_attribs(snapshot_tex, &attribs);
    if (attribs.tex == 0) return false;
    const bool is_oes = (attribs.target == GL_TEXTURE_EXTERNAL_OES);
    if (is_oes && (!m_has_oes || m_prog_oes == 0)) return false;
    const GLuint prog = is_oes ? m_prog_oes : m_prog_2d;

    EGLDisplay dpy = static_cast<EGLDisplay>(m_egl_display);
    EGLContext ctx = static_cast<EGLContext>(m_egl_context);
    ScopedEglCtx egl_guard(dpy, ctx);
    if (!egl_guard.valid) return false;
    ScopedGlState gl_guard;

    while (glGetError() != GL_NO_ERROR) {}

    const GLuint fbo = wlr_gles2_renderer_get_buffer_fbo(renderer, dst_buffer);
    if (fbo == 0) return false;

    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, dst_buffer->width, dst_buffer->height);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glDisable(GL_BLEND);
    glUseProgram(prog);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(attribs.target, attribs.tex);
    glTexParameteri(attribs.target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(attribs.target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(attribs.target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(attribs.target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    set_uniform_values(prog, params, scale);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE,
                          static_cast<GLsizei>(sizeof(DiffusionMeshVertex)),
                          params.vertices.data());
    glDrawArrays(GL_TRIANGLE_STRIP, 0, static_cast<GLsizei>(params.vertices.size()));
    glFlush();

    return glGetError() == GL_NO_ERROR;
}

} // namespace tinexus::comp
