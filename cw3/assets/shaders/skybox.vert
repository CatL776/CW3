#version 430

uniform mat4 uInverseViewProjection;
out vec3 vDirection;

void main()
{
	const vec2 vertices[3] = vec2[3](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));
	vec2 position = vertices[gl_VertexID];
	// 2.1：全屏三角形放在最远深度，从逆投影恢复世界观察方向。
	vDirection = (uInverseViewProjection * vec4(position, 1.0, 1.0)).xyz;
	gl_Position = vec4(position, 1.0, 1.0);
}
