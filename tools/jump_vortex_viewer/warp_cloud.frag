// The energy cloud's texture, unlit, at the given opacity. Drawn additively
// (ONE, ONE) like the rest of the effect, so the colour is the texture's
// colour times its own alpha times the opacity, applied once.
#version 330 core

in vec2 v_uv;

uniform sampler2D u_texture;
uniform float u_opacity;        // 0..maximum opacity
uniform int u_wireframe;        // 1: flat colour, for the wireframe pass

out vec4 frag_color;

void main() {
    if (u_wireframe == 1) {
        frag_color = vec4(0.15, 0.75, 0.35, 1.0);
        return;
    }
    vec4 picture = texture(u_texture, v_uv);
    frag_color = vec4(picture.rgb * picture.a * u_opacity, 1.0);
}
