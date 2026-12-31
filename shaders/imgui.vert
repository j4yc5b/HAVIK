#version 450
#extension GL_ARB_separate_shader_objects : enable

layout(location = 0) in vec2 in_position;
layout(location = 1) in vec2 in_uv;
layout(location = 2) in vec4 in_color;

layout(location = 0) out vec2 out_uv;
layout(location = 1) out vec4 out_color;

out gl_PerVertex {
    vec4 gl_Position;
};

void main() {
    // The backend converts ImGui display coordinates to clip space on the CPU.
    gl_Position = vec4(in_position, 0.0, 1.0);
    out_uv = in_uv;
    out_color = in_color;
}
