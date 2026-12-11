#version 430

layout(location = 0) in vec3 iPosition;
layout(location = 1) in vec3 iNormal;
layout(location = 2) in vec2 iTexCoord;

uniform mat4 uWorldToClip;
uniform mat4 uWorld;
uniform mat3 uNormalMatrix;
out vec2 vTexCoord;
out vec3 vWorldPosition;
out vec3 vWorldNormal;

void main()
{
	vTexCoord = iTexCoord;
	vWorldPosition = (uWorld * vec4(iPosition, 1.0)).xyz;
	vWorldNormal = normalize(uNormalMatrix * iNormal);
	gl_Position = uWorldToClip * vec4(iPosition, 1.0);
}
