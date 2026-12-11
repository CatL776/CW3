#version 430

uniform mat4 uInverseViewProjection;
out vec3 vDirection;

void main()
{
	const vec2 vertices[3] = vec2[3](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));
	vec2 position = vertices[gl_VertexID];

	//Place a full-screen triangle at the maximum depth, then reconstruct the world-space viewing direction via inverse projection
	vDirection = (uInverseViewProjection * vec4(position, 1.0, 1.0)).xyz;
	gl_Position = vec4(position, 1.0, 1.0);
}
