#version 330

layout (location = 0) in vec3 Position;

out vec2 TexCoord;
out vec2 ViewRay;
uniform float gAspectRatio;
uniform float gTanHalfFOV;

void main() 
{
	gl_Position = vec4(Position, 1.0);
	TexCoord = (Position.xy + vec2(1.0)) / 2.0; // transform [-1,1] to [0,1] 
	ViewRay = Position.xy * vec2(gAspectRatio, 1.0) * gTanHalfFOV;
}
