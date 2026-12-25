#version 330 core
out vec2 TexCoords;

void main()
{
    const vec2 corners[4] = vec2[](
        vec2(0.0, 0.0), vec2(1.0, 0.0),
        vec2(0.0, 1.0), vec2(1.0, 1.0)
    );
    TexCoords = corners[gl_VertexID];
    gl_Position = vec4(2.0 * TexCoords - 1.0, 0.0, 1.0);
}
